#include "SDL_log.h"
#include "core/log.h"
#include "core/global.h"

#ifdef _WIN32
#define NOGDI
#include <windows.h>
#endif

#include "core/mouse.h"
#include "ui/virtual_keyboard.h"
#include "core/gamepad.h"
#include "gfx/bitmap.h"
#include "ui/control_icons.h"
#include "parsers/libp.h"
#include "core/state.h"
#include "core/save_file.h"
#include "scenes/scene.h"
#include "debug/debug_overlay.h"
#include "debug/debug_ui.h"
#include "debug/main_debug.h"
#include "core/embedded_loader.h"
#include "scenes/config_screen.h"
#include "race/race_sim.h"
#include "core/utils.h"
#include "core/recorder.h"
#include "dialogs/dialog.h"
#include "core/video.h"
#include <filesystem>
#include <fstream>
#include <cstring>
#include <cstdio>
#include "dialogs/dos_ui.h"

extern "C" {
    #include "embedded_resources.h"
}

namespace fs = std::filesystem;

#define BITPLANE_DEPTH 4

#ifndef RODLEGACY_VERSION
#define RODLEGACY_VERSION "dev"
#endif

#define APP_TITLE "RodLegacy " RODLEGACY_VERSION

#define SPEED (300)

#if defined(__MORPHOS__)
extern "C" {
char *__stdiowin = "NIL:";
char *__stderrwin = "NIL:";
}
static void MorphosQuietLog(void*, int, SDL_LogPriority, const char*) {}
#endif

SDL_Window *win = nullptr;
SDL_Renderer *renderer = nullptr;
Gamepad gamepad;
Uint64 startTime = SDL_GetTicks64();

Mouse mouse;

static void ShutdownSdl() {
    mouse.unloadAllPointers();
    if (AudioManager* am = state.GetAssets().GetAudioManager()) am->Shutdown();
    // DestroyRenderer frees textures. Avoid double-free.
    sdl2::AbandonTextures();
    if (renderer) {
        SDL_DestroyRenderer(renderer);
        renderer = nullptr;
    }
    if (win) {
        SDL_DestroyWindow(win);
        win = nullptr;
    }
    SDL_Quit();
}
bool isFullScreen = false;
int screenshotCounter = 1;
bool screenshotPending = false;
Uint64 lastScreenshotTime = 0;
const Uint64 SCREENSHOT_COOLDOWN_MS = 500; // 500ms cooldown

float scaleX = 1.0f;
float scaleY = 1.0f;

bool IsSteamDeck() {
    const char* steamDeck = getenv("STEAM_DECK");
    if (steamDeck && strcmp(steamDeck, "1") == 0) {
        return true;
    }

    const char* hardware = getenv("HARDWARE");
    if (hardware && strcmp(hardware, "steamdeck") == 0) {
        return true;
    }

    const char* platform = getenv("PLATFORM");
    if (platform && strcmp(platform, "steamdeck") == 0) {
        return true;
    }

    const char* deviceModel = getenv("DEVICE_MODEL");
    if (deviceModel && strstr(deviceModel, "steamdeck") != nullptr) {
        return true;
    }

    const char* userAgent = getenv("HTTP_USER_AGENT");
    if (userAgent && strstr(userAgent, "SteamDeck") != nullptr) {
        return true;
    }

    if (fs::exists("/sys/devices/virtual/dmi/id/product_name")) {
        std::ifstream productFile("/sys/devices/virtual/dmi/id/product_name");
        std::string productName;
        if (std::getline(productFile, productName)) {
            if (productName.find("Steam Deck") != std::string::npos) {
                return true;
            }
        }
    }

    // Needs the joystick subsystem, so this runs after SDL_Init.
    if (SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {
        for (int i = 0; i < SDL_NumJoysticks(); ++i) {
            const char* joystickName = SDL_JoystickNameForIndex(i);
            if (joystickName && strstr(joystickName, "Steam Deck") != nullptr) {
                return true;
            }
        }
    }

    return false;
}

void ToggleFullScreen(SDL_Window* window, bool currentState) {
    (void)window;
    video::SetFullscreen(!currentState);
    video::Save();
}

// With 4:3 on the frame is drawn at 320x200 offscreen, blown up by whole pixels, then filtered the last bit to
// 320x240, the "sharp bilinear" way, so rows stay even at any scale. Logical size follows the setting.
class AspectFrame {
public:
    void Begin() {
        const int h = video::ScreenHeight();
        int lw = 0, lh = 0;
        SDL_RenderGetLogicalSize(renderer, &lw, &lh);
        if (lh != h) SDL_RenderSetLogicalSize(renderer, GAME_WIDTH, h);
        if (h == GAME_HEIGHT) return;
        if (!frame) {
            frame.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
                                          GAME_WIDTH, GAME_HEIGHT));
        }
        if (!frame) return;
        SDL_SetRenderTarget(renderer, frame.get());
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        drawing = true;
    }

    void End() {
        if (!drawing) return;
        drawing = false;
        SDL_SetRenderTarget(renderer, nullptr);
        float sx = 1.0f, sy = 1.0f;
        SDL_RenderGetScale(renderer, &sx, &sy);
        const int kx = std::max(1, static_cast<int>(sx));
        const int ky = std::max(1, static_cast<int>(sy * video::ScreenHeight() / GAME_HEIGHT));
        if (!sharp || kx != sharpKx || ky != sharpKy) {
            sharp.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
                                          GAME_WIDTH * kx, GAME_HEIGHT * ky));
            if (!sharp) return;
            SDL_SetTextureScaleMode(sharp.get(), SDL_ScaleModeLinear);
            sharpKx = kx;
            sharpKy = ky;
        }
        SDL_SetRenderTarget(renderer, sharp.get());
        SDL_RenderCopy(renderer, frame.get(), nullptr, nullptr);
        SDL_SetRenderTarget(renderer, nullptr);
        const SDL_Rect dst = {0, 0, GAME_WIDTH, video::ScreenHeight()};
        SDL_RenderCopy(renderer, sharp.get(), nullptr, &dst);
    }

private:
    sdl2::TexturePtr frame;
    sdl2::TexturePtr sharp;
    int sharpKx = 0;
    int sharpKy = 0;
    bool drawing = false;
};

void TakeScreenshot() {
    Uint64 currentTime = SDL_GetTicks64();

    if (currentTime - lastScreenshotTime < SCREENSHOT_COOLDOWN_MS) {
        return;
    }

    lastScreenshotTime = currentTime;

    // With 4:3 on this reads the 320x200 frame.
    int windowWidth, windowHeight;
    recorder::CaptureSize(renderer, &windowWidth, &windowHeight);

    sdl2::SurfacePtr surface(SDL_CreateRGBSurface(0, windowWidth, windowHeight, 32,
                                               0x00FF0000,
                                               0x0000FF00,
                                               0x000000FF,
                                               0xFF000000));

    if (!surface) {
        LOG_INFO("Failed to create surface for screenshot: %s", SDL_GetError());
        return;
    }

    if (SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_ARGB8888,
                            surface->pixels, surface->pitch) != 0) {
        LOG_INFO("Failed to read pixels for screenshot: %s", SDL_GetError());
        return;
    }

    while (fs::exists("screenshot_" + std::to_string(screenshotCounter) + ".png")) {
        screenshotCounter++;
    }

    std::string filename = "screenshot_" + std::to_string(screenshotCounter++) + ".png";

    if (IMG_SavePNG(surface.get(), filename.c_str()) != 0) {
        LOG_INFO("Failed to save screenshot: %s", SDL_GetError());
    } else {
        LOG_INFO("Screenshot saved: %s", filename.c_str());
        recorder::ShowNotice("Saved " + filename);
    }
}

// Global pause, owned by the loop: P on the keyboard, Start on the pad.
bool paused = false;
Uint64 pausedTicks = 0;   // total time spent paused
Uint64 pauseStarted = 0;  // when the current pause began

Uint64 GameTicks() {
    if (paused) return pauseStarted - pausedTicks;
    return SDL_GetTicks64() - pausedTicks;
}

bool IsPauseEvent(const SDL_Event& event) {
    if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
        // P belongs to a text field while one is active.
        return event.key.keysym.sym == SDLK_p &&
               (paused || SDL_IsTextInputActive() == SDL_FALSE);
    }
    if (event.type == SDL_CONTROLLERBUTTONDOWN || event.type == SDL_CONTROLLERBUTTONUP) {
        return event.cbutton.button == SDL_CONTROLLER_BUTTON_START;
    }
    return false;
}

void SetPaused(bool value) {
    if (value == paused) return;
    paused = value;
    if (paused) {
        pauseStarted = SDL_GetTicks64();
    } else {
        pausedTicks += SDL_GetTicks64() - pauseStarted;
    }
    if (AudioManager* am = state.GetAssets().GetAudioManager()) {
        if (paused) {
            am->PauseAll();
        } else {
            am->ResumeAll();
        }
    }
    LOG_INFO("Pause: %s", paused ? "ON" : "OFF");
}

SDL_Surface* BuildPauseSurface(SFont_Font* font) {
    const char* kTitle = "PAUSED";
    const char* kHintHead = "Press P or ";
    const char* kHintTail = " to unpause";

    // A white cap with black lettering so it reads against the dim.
    SDL_Surface* icon = icons::Strip({{icons::Sheet::Controller, 14}},
                                     SDL_Color{0xFF, 0xFF, 0xFF, 0xFF},
                                     SDL_Color{0x00, 0x00, 0x00, 0xFF});

    const int lineH = SFont_TextHeight(font);
    const int iconW = icon ? icon->w : 0;
    const int iconH = icon ? icon->h : 0;
    const int hintH = std::max(lineH, iconH);
    const int hintW = SFont_TextWidth(font, kHintHead) + iconW +
                      SFont_TextWidth(font, kHintTail);
    const int gap = 6;

    // Same masks as Label.
    SDL_Surface* s = SDL_CreateRGBSurface(0, GAME_WIDTH, lineH + gap + hintH, 32,
                                          0x00FF0000, 0x0000FF00, 0x000000FF,
                                          0xFF000000);
    if (!s) {
        if (icon) SDL_FreeSurface(icon);
        return nullptr;
    }
    SDL_FillRect(s, nullptr, SDL_MapRGBA(s->format, 0, 0, 0, 0));

    SFont_Write(s, font, (GAME_WIDTH - SFont_TextWidth(font, kTitle)) / 2, 0, kTitle);

    const int textY = lineH + gap + (hintH - lineH) / 2;
    int x = (GAME_WIDTH - hintW) / 2;
    SFont_Write(s, font, x, textY, kHintHead);
    x += SFont_TextWidth(font, kHintHead);
    if (icon) {
        SDL_Rect dst = {x, lineH + gap + (hintH - iconH) / 2, iconW, iconH};
        // Verbatim with alpha: blending onto a transparent surface loses the rounded corners.
        SDL_SetSurfaceBlendMode(icon, SDL_BLENDMODE_NONE);
        SDL_BlitSurface(icon, nullptr, s, &dst);
        SDL_FreeSurface(icon);
        x += iconW;
    }
    SFont_Write(s, font, x, textY, kHintTail);
    SDL_SetSurfaceBlendMode(s, SDL_BLENDMODE_NONE);  // LoadSurface copies by blit
    return s;
}

// "Really quit?", for an Escape nothing else used. Built once: its texture must not outlive the renderer.
Dialog* QuitConfirmDialog(bool* open, bool* quit) {
    static Dialog* dialog = nullptr;
    if (!dialog) {
        const SDL_Rect box = {80, 77, 160, 46};
        DialogConfig cfg;
        cfg.bounds = box;
        cfg.backgroundColor = {0x90, 0x90, 0x90, 0xFF};
        cfg.dosScheme = dosui::kMessage;
        cfg.borderColor = {0xFF, 0xFF, 0xFF, 0xFF};
        cfg.contentAreas = std::vector<SDL_Rect>{box};
        cfg.font = state.GetAssets().GetMainFont();
        cfg.texts = {DialogTextConfig{SDL_Rect{box.x, box.y + 6, box.w, 10}, "Really quit?", {0xFF, 0xFF, 0xFF, 0xFF}, true}};
        ButtonConfig quitButton = {SDL_Rect{box.x + 8, box.y + 24, 66, 16}, "Quit", nullptr, true, 0};
        ButtonConfig forgetButton = {SDL_Rect{box.x + 86, box.y + 24, 66, 16}, "Forget it", nullptr, false, 1};
        forgetButton.cancelChoice = true;
        cfg.buttons = {quitButton, forgetButton};
        cfg.onButtonPressed = [open, quit](int index) {
            *open = false;
            if (index == 0) *quit = true;
        };
        cfg.onDismiss = [open] { *open = false; };
        dialog = new Dialog(cfg);
    }
    return dialog;
}

void DrawPauseOverlay() {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 160);
    const SDL_Rect full = {0, 0, GAME_WIDTH, GAME_HEIGHT};
    SDL_RenderFillRect(renderer, &full);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    // Built on first pause and never freed: its texture must not outlive the renderer.
    static Bitmap* overlay = nullptr;
    if (!overlay) {
        SFont_Font* font = state.GetAssets().GetMainFont();
        if (!font) return;
        SDL_Surface* s = BuildPauseSurface(font);
        if (!s) return;
        overlay = new Bitmap();
        overlay->LoadSurface(s);
        overlay->SetPosition(0, (GAME_HEIGHT - s->h) / 2);
        overlay->SetVisible(true);
        SDL_FreeSurface(s);
    }
    overlay->Draw();
}


#ifdef _WIN32
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    // CRT globals, filled in under both the console and windows subsystems.
    int argc = __argc;
    char** argv = __argv;
#else

int main(int argc, char* argv[]) {
#endif

    bool debugMode = false;
    bool muteAudio = false;
    bool forceConfig = false;
    bool selfTestSave = false;
    SrGame game = SrGame::SR1;
    bool gameGiven = false;
    bool dosArg = false;
    int scaleArg = 0;
    int fullscreenArg = -1;
    for (int i = 1; i < argc; i++) {
#ifdef RODLEGACY_DEBUG
        if (strcmp(argv[i], "--debug") == 0) {
            debugMode = true;
        } else
#endif
        if (strcmp(argv[i], "--original-size") == 0) {
            scaleArg = 1;
        } else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
            scaleArg = std::max(1, atoi(argv[++i]));
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            fullscreenArg = 1;
        } else if (strcmp(argv[i], "--windowed") == 0) {
            fullscreenArg = 0;
        } else if (strcmp(argv[i], "--mute") == 0) {
            muteAudio = true;
        } else if (strcmp(argv[i], "-config") == 0) {
            forceConfig = true;
        } else if (strcmp(argv[i], "--selftest-save") == 0) {
            selfTestSave = true;
        } else if (strcmp(argv[i], "--sr1") == 0) {
            game = SrGame::SR1;
            gameGiven = true;
        } else if (strcmp(argv[i], "--dos") == 0) {
            dosArg = true;
        } else if (strcmp(argv[i], "--sr2") == 0) {
            game = SrGame::SR2;
            gameGiven = true;
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("RodLegacy %s\n", RODLEGACY_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: %s [options]\n", argv[0]);
            printf("Options:\n");
#ifdef RODLEGACY_DEBUG
            printf("  --debug          Enable debug mode\n");
#endif
            printf("  --scale N        Window scale, 320x200 times N (default 4, or the largest that fits)\n");
            printf("  --original-size  Same as --scale 1\n");
            printf("  --fullscreen     Start fullscreen\n");
            printf("  --windowed       Start in a window\n");
            printf("  --mute           Mute all audio\n");
            printf("  --selftest-save  Save/load round-trip check, then exit (0 = pass)\n");
            printf("  --sr1            Start Street Rod without asking\n");
            printf("  --sr2            Start Street Rod 2 without asking\n");
            printf("  --dos            With --sr1 / --sr2: the DOS version\n");
            printf("  -config          Show setup screen\n");
            printf("  --version        Print version and exit\n");
            printf("  --help, -h       Show this help message\n");
            return 0;
        }
    }
#if defined(__MORPHOS__)
    freopen("NIL:", "w", stdout);
    freopen("NIL:", "w", stderr);
    if (!debugMode) SDL_LogSetOutputFunction(MorphosQuietLog, nullptr);
#endif
    SDL_LogSetPriority(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_WARN);
    if (debugMode) {
        SDL_LogSetPriority(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_VERBOSE);
    }
    LOG_INFO("Debug mode: %s", debugMode ? "ENABLED" : "DISABLED");

    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_AUDIO |
                 SDL_INIT_GAMECONTROLLER) != 0) {
        LOG_INFO("error initializing SDL: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    // The command line beats config.txt; neither is saved until the Video dialog or F11 changes something.
    const int savedScale = video::SavedScale();
    video::SetScale(scaleArg > 0 ? scaleArg : savedScale > 0 ? savedScale : video::kDefaultScale);
    const int windowWidth = GAME_WIDTH * video::Scale();
    const int windowHeight = GAME_HEIGHT * video::Scale();
    const bool startFullscreen = fullscreenArg >= 0 ? fullscreenArg == 1 : video::SavedFullscreen();

    LOG_INFO("Creating window: %dx%d (%dx)", windowWidth, windowHeight, video::Scale());

    // Resizable only with --debug, for dragging debug panels.
    const Uint32 windowFlags = debugMode ? SDL_WINDOW_RESIZABLE : 0;
    win = SDL_CreateWindow(APP_TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                           windowWidth, windowHeight, windowFlags);
    if (!win) {
        LOG_INFO("error creating window: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    // Renderer hints must be set before the renderer is created.
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");  // Nearest neighbor scaling
    if (video::Scale() == 1) {
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");  // Pixel-perfect at 1x
        LOG_INFO("Using software renderer for original size mode");
    }

    renderer = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) {
        LOG_INFO("error creating renderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    // Debug UI. Only built with -Ddebug_ui=true; without that option DebugUi is a
    // stub whose Active() is constant false, so everything below folds away.
    DebugUi debugUi;

#ifndef _WIN32
    sdl2::SurfacePtr icon(LoadSurfaceFromMemory(embedded_icon_png, embedded_icon_png_len));
    if (!icon) {
        LOG_INFO("Could not load embedded icon");
    } else {
        SDL_SetWindowIcon(win, icon.get());
    }
#endif

    // Whole multiples only, also in fullscreen, where the picture is letterboxed.
    SDL_RenderSetIntegerScale(renderer, SDL_TRUE);
    if (startFullscreen) video::SetFullscreen(true);

    // Audio device is owned by AudioOutput (opened later). Mix_OpenAudio would
    // grab exclusive AHI on MorphOS and block every later OpenAudioDevice.

    gamepad.OpenFirst();

    // SDL enables text input by default on desktop; start off and let text fields turn it on.
    SDL_StopTextInput();

    if (IsSteamDeck()) {
        LOG_INFO("Steam Deck detected - optimizing for handheld experience");
        mouse.SetGamepadActive(true);
    } else {
        LOG_INFO("Running on desktop/laptop system");
    }


    fs::path gamePath;
    bool needsConfig = forceConfig;
    if (!needsConfig) {
        try {
            gamePath = AssetManager::FindGameDirectory();
        } catch (const AssetLoadError&) {
            needsConfig = true;
        }
    }

    if (needsConfig) {
        gamePath = RunConfigScreen(renderer);
        if (gamePath.empty()) {
            ShutdownSdl();
            return 0;
        }
        AssetManager::SaveGamePath(gamePath);
        LOG_INFO("Game data: %s (config screen)", gamePath.string().c_str());
    }

    const bool hasSr1 = AssetManager::GameAvailable(gamePath, SrGame::SR1);
    const bool hasSr2 = AssetManager::GameAvailable(gamePath, SrGame::SR2);
    std::vector<GameChoice> choices;
    for (SrGame g : {SrGame::SR1, SrGame::SR2}) {
        if (AssetManager::GameAvailable(gamePath, g)) choices.push_back({g, false});
        if (AssetManager::DosAvailable(gamePath, g)) choices.push_back({g, true});
    }
    GameChoice picked = {game, dosArg};
    if (!gameGiven && !selfTestSave && choices.size() > 1) {
        if (!RunGamePicker(renderer, choices, &picked)) {
            ShutdownSdl();
            return 0;
        }
    } else if (picked.game == SrGame::SR1 && !hasSr1 && hasSr2) {
        picked.game = SrGame::SR2;
    }
    game = picked.game;
    const bool dos = picked.dos && AssetManager::DosAvailable(gamePath, game);

    // After the setup screen and game picker, which draw on the renderer themselves.
    if (debugMode) {
        debugUi.Init(win, renderer, GAME_WIDTH, GAME_HEIGHT);
    }

    try {
        SDL_ShowCursor(SDL_DISABLE);
        state.Init(debugMode, gamePath, muteAudio, game, dos);
        const bool activeDos = state.GetAssets().IsDos();
        LOG_INFO("Playing %s, %s version", SrGameGetFiles(game).displayName, activeDos ? "DOS" : "Amiga");
        video::LoadAspect(activeDos);
        mouse.loadPointers(state.GetAssets().GetMousePointers());
        mouse.SetPointerType(SrLibAmigaSpriteAssetMousePointerHand);
        state.MoveToScene(state.GetAssets().GetSkipIntroRef() || selfTestSave
                              ? SCENE_NAME_ENTRY : SCENE_INTRO);
        if (selfTestSave) return RunSaveRoundTripSelfTest() ? 0 : 1;
    } catch (const std::exception& e) {
        LOG_INFO("Failed to initialize game state: %s", e.what());
        ShutdownSdl();
        return 1;
    }

    if (debugUi.Active()) {
        // The dockspace decides where the game is drawn; mouse coordinates come from the viewport rect instead.
        LOG_INFO("Debug UI active - logical scaling left off, dockspace owns layout");
    } else {
        SDL_RenderSetLogicalSize(renderer, GAME_WIDTH, video::ScreenHeight());
        LOG_INFO("Using upscaled window - logical size set to %dx%d", GAME_WIDTH, video::ScreenHeight());
    }
    AspectFrame aspectFrame;


    SDL_Rect dest;

    SDL_QueryTexture(state.GetCurrentScene()->GetTexture(), NULL, NULL, &dest.w, &dest.h);
    dest.x = 0;
    dest.y = 0;

    bool close_requested = false;
    bool quitConfirmOpen = false;

    Uint64 prevTicks = SDL_GetTicks64();

    while (!close_requested) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            // Quit must always get through.
            if (debugUi.ProcessEvent(event) && event.type != SDL_QUIT) {
                continue;
            }
            if (debugUi.Active()) {
                RemapMouseToGameViewport(event, debugUi.GameViewportRect());
            } else if (video::ScreenHeight() != GAME_HEIGHT) {
                RemapMouseToGameViewport(event, {0, 0, GAME_WIDTH, video::ScreenHeight()});
            }
            gamepad.HandleEvent(event);

            // While paused only quitting gets through.
            if (IsPauseEvent(event)) {
                if ((event.type == SDL_KEYDOWN && event.key.repeat == 0) ||
                    event.type == SDL_CONTROLLERBUTTONDOWN) {
                    SetPaused(!paused);
                }
                continue;
            }
            if (paused && event.type != SDL_QUIT) {
                continue;
            }

            // While the quit question is up it has the input; the pointer still moves.
            if (quitConfirmOpen && event.type != SDL_QUIT) {
                QuitConfirmDialog(&quitConfirmOpen, &close_requested)->HandleEvent(&event);
                if (event.type == SDL_MOUSEMOTION) mouse.Update(&event, state.GetCurrentScene());
                continue;
            }

            bool consumed = state.GetCurrentScene()->PushEvent(&event);
            switch (event.type) {
                case SDL_QUIT:
                    close_requested = true;
                    LOG_INFO("Quitting");
                    break;
                case SDL_KEYDOWN:
                case SDL_KEYUP:
                    if (!consumed) {
                        switch (event.key.keysym.sym) {
#ifdef RODLEGACY_DEBUG
                            case SDLK_F1:
                                if (event.type == SDL_KEYDOWN) {
                                    debugMode = !debugMode;
                                    LOG_INFO("Debug mode toggled: %s", debugMode ? "ENABLED" : "DISABLED");
                                    if (state.GetCurrentScene()) {
                                        state.GetCurrentScene()->Init(debugMode);
                                    }
                                }
                                break;
#endif
                            case SDLK_F5:
                                if (event.type == SDL_KEYUP) {
                                    screenshotPending = true;
                                }
                                break;
                            case SDLK_F6:
                                if (event.type == SDL_KEYDOWN && event.key.repeat == 0) {
                                    recorder::Toggle(renderer);
                                }
                                break;
                            case SDLK_f:
                                if (event.type == SDL_KEYUP && (event.key.keysym.mod & KMOD_CTRL) != 0) {
                                    ToggleFullScreen(win, isFullScreen);
                                }
                                break;
                            case SDLK_F11:
                                if (event.type == SDL_KEYDOWN && event.key.repeat == 0) {
                                    ToggleFullScreen(win, isFullScreen);
                                }
                                break;
                            case SDLK_ESCAPE:
                                if (event.type == SDL_KEYDOWN && event.key.repeat == 0) {
                                    quitConfirmOpen = true;
                                    QuitConfirmDialog(&quitConfirmOpen, &close_requested)->Show();
                                }
                                break;
                            default:
                                break;
                        }
                    }
                    break;
                case SDL_MOUSEMOTION:
                case SDL_MOUSEBUTTONUP:
                case SDL_CONTROLLERAXISMOTION:
                case SDL_CONTROLLERBUTTONDOWN:
                case SDL_CONTROLLERBUTTONUP:
                    mouse.Update(&event, state.GetCurrentScene());
                    break;
                default:
                    break;
            }
        }

        Uint64 now = SDL_GetTicks64();
        Uint64 delta = now - prevTicks;
        prevTicks = now;

        // Once per frame, before anything reads it.
        gamepad.Update();
        if (!paused && !quitConfirmOpen) {
            mouse.UpdateGamepad(state.GetCurrentScene(), delta);
        }

        // Scenes leave the draw colour set, which would tint the clear.
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);

        Scene *scene = state.GetCurrentScene();

        // The quit question holds the game like a pause.
        const bool frozen = paused || quitConfirmOpen;
        state.SetElapsedTime(frozen ? 0 : delta);

        if (!frozen) {
            scene->Update(delta);
            // Don't count game time if window doesn't have focus
            if (SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS) state.TickRealTime(std::min<Uint64>(delta, 250));

            if (AudioManager* am = state.GetAssets().GetAudioManager()) {
                am->UpdateMusic();
            }
        }

        // With the debug UI up the game renders into an offscreen texture.
        if (debugUi.Active()) {
            SDL_SetRenderTarget(renderer, debugUi.GameTexture());
            SDL_RenderClear(renderer);
        } else {
            aspectFrame.Begin();
        }

        scene->Draw();

        if (paused) {
            DrawPauseOverlay();
        }
        if (quitConfirmOpen) {
            QuitConfirmDialog(&quitConfirmOpen, &close_requested)->Draw();
        }

        if (mouse.IsGamepadActive() && virtualKeyboard.Visible()) virtualKeyboard.Draw();
        else mouse.Draw();

        if (debugUi.Active()) {
            SDL_SetRenderTarget(renderer, nullptr);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderClear(renderer);
            debugUi.Draw(BuildDebugPanels(delta));
        }

        // Taken here, before the notice is drawn, so an earlier "Saved" line stays out of it.
        if (screenshotPending) {
            screenshotPending = false;
            TakeScreenshot();
        }
        recorder::Frame(renderer);   // after the capture it draws its notice, so that stays out of the video
        if (!debugUi.Active()) aspectFrame.End();   // after both captures, so they stay square
        SDL_RenderPresent(renderer);

        // Backup for when vsync is unavailable.
        if (delta < (1000 / GAME_FPS)) {
            SDL_Delay((1000 / GAME_FPS) - delta);
        }
    }


    recorder::Stop();

    // Raw bool* bindings have no per-change save hook.
    state.GetAssets().SaveSettings();

    debugUi.Shutdown();
    ShutdownSdl();

    return 0;
}
