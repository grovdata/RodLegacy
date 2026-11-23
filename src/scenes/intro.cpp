#include "scenes/intro.h"

#include "core/log.h"
#include "core/state.h"
#include "parsers/libp.h"

#include <algorithm>

namespace {

constexpr Uint64 kTickMs = 20;        // one PAL vblank
constexpr int kMaxTicksPerUpdate = 10;

// The original holds the plate while loading, so there is no fixed length to copy.
constexpr int kPlateHoldTicks = 150;

}

void Intro::Init(bool debugMode) {
    Scene::Init(debugMode);

    if (SrLibDosSr1()) {
        // The game palette and the credits'. Empty EXE reads yield an all-black
        // palette and a blank intro; fall back to the identity EGA mapping.
        AssetManager& assets = state.GetAssets();
        const auto gameRegs = assets.ReadDosExe(AssetManager::kDosDgroup, 0x0440, 16);
        const auto creditRegs = assets.ReadDosExe(AssetManager::kDosDgroup, 0x02D4, 16);
        const Palette identity = DosPaletteFromRegisters(
            {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
        if (gameRegs.size() < 16) {
            LOG_WARN("Intro: DOS game palette missing from SR.EXE, using identity");
        }
        if (creditRegs.size() < 16) {
            LOG_WARN("Intro: DOS credits palette missing from SR.EXE, using identity");
        }
        const Palette game = gameRegs.size() >= 16 ? DosPaletteFromRegisters(gameRegs) : identity;
        const Palette credits = creditRegs.size() >= 16 ? DosPaletteFromRegisters(creditRegs) : identity;
        dosPics[0] = assets.DecodeDosLib1(DOS_LIB1_CALIFORNIA_DREAMS_LOGO, &game);
        dosPics[1] = assets.DecodeDosLib1(DOS_LIB1_TITLE_SCREEN, &game);
        dosPics[2] = assets.DecodeDosLib1(DOS_LIB1_CALIFORNIA_DREAMS_NUMBER_PLATE, &credits);
        if (!dosPics[0] || !dosPics[1] || !dosPics[2]) {
            LOG_WARN("Intro: DOS LIB1 decode failed (logo=%d title=%d plate=%d)",
                     dosPics[0] != nullptr, dosPics[1] != nullptr, dosPics[2] != nullptr);
        }
        return;
    }
    if (SrLibDosSr2()) {
        // In the start-up identity palette.
        AssetManager& assets = state.GetAssets();
        const Palette identity = DosPaletteFromRegisters({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
        dosPics[0] = assets.DecodeDosLib1(2, &identity);
        dosPics[1] = assets.DecodeDosLib1(0, &identity);
        dosPics[2] = assets.DecodeDosLib1(3, &identity);
        dosSr2 = true;
        return;
    }

    BitmapParser bp;
    std::vector<uint8_t>& lib = state.GetAssets().GetLibStartData();
    const auto entries = bp.ReadEntries(lib);
    auto decode = [&](int i, IntroImage& img) {
        const BitmapEntry_t& e = entries.second[i];
        img.w = e.width;
        img.h = e.height;
        img.px = bp.PlanarToIndices(bp.ReadImage(lib, e, i, entries.first), e);
    };
    if (state.GetAssets().GetGame() == SrGame::SR2) {
        sr2Images.resize(entries.first);
        for (int i = 0; i < entries.first; i++) decode(i, sr2Images[i]);
        for (const auto& pal : state.GetAssets().GetGamePalettes()) {
            std::array<uint16_t, 32> p = {};
            std::copy_n(pal.begin(), std::min<size_t>(pal.size(), p.size()), p.begin());
            sr2Palettes.push_back(p);
        }
    } else {
        for (int i = 0; i < static_cast<int>(images.size()) && i < entries.first; i++) decode(i, images[i]);
    }

    frame = sdl2::TexturePtr(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                               SDL_TEXTUREACCESS_STREAMING,
                                               IntroPlayer::kWidth, IntroPlayer::kHeight));
}

void Intro::OnSceneEnter() {
    if (dosPics[0]) {
        // The music starts before the sequence.
        tickAccumMs = 0;
        leaving = false;
        musicStarted = false;
        dosStage = -1;
        NextDosStage();
        PlaySound(IntroSound::StartMusic);
        return;
    }
    if (!sr2Images.empty()) {
        player.StartSr2(sr2Images, sr2Palettes);
    } else {
        player.Start(images);
    }
    tickAccumMs = 0;
    plateTicks = 0;
    leaving = false;
    musicStarted = false;
    // The title animation starts the music: SR1 at its step 50, SR2 before its first step.
    if (AudioManager* am = state.GetAssets().GetAudioManager()) {
        am->StopMusicPlayback();
    }
}

// Each picture holds 400 ticks at 72.8 Hz, or until a key or click. SR2 holds its credits 600.
void Intro::NextDosStage() {
    dosStageMs = 0;
    if (++dosStage > 2) Leave();
}

void Intro::Update(Uint64 deltaTime) {
    Scene::Update(deltaTime);
    if (leaving) return;
    if (dosPics[0]) {
        dosStageMs += deltaTime;
        const int ticks = dosSr2 && dosStage == 2 ? 600 : 400;
        if (dosStageMs >= static_cast<Uint64>(ticks * 1000 / 73)) NextDosStage();
        return;
    }

    tickAccumMs += deltaTime;
    int ticks = 0;
    std::vector<IntroSound> sounds;
    while (tickAccumMs >= kTickMs && ticks++ < kMaxTicksPerUpdate) {
        tickAccumMs -= kTickMs;
        if (player.Done()) {
            if (++plateTicks >= kPlateHoldTicks) Leave();
        } else {
            player.Tick(sounds);
        }
    }
    if (ticks > kMaxTicksPerUpdate) tickAccumMs = 0;   // a long stall; do not race to catch up
    for (IntroSound s : sounds) PlaySound(s);
}

void Intro::PlaySound(IntroSound sound) {
    AudioManager* am = state.GetAssets().GetAudioManager();
    if (am == nullptr) return;

    auto chime = [am](int chA, int periodA, int chB) { am->PlayChime(chA, periodA, chB); };
    auto hit = [am](int param) {
        am->PlaySound(AudioSampleType::CUTSCENE_HIT, SRL0_CUTSCENE_HIT_VOLUME / 64.0f,
                      static_cast<int>(3579545u / (param + SRL0_CUTSCENE_HIT_PERIOD_BIAS)));
    };
    switch (sound) {
        case IntroSound::ChimeA: chime(0, 0x96, 3); break;
        case IntroSound::ChimeB: chime(0, 0x82, 1); break;
        case IntroSound::ChimeC: chime(1, 0xa5, 2); break;
        case IntroSound::Ignition: {
            std::uniform_int_distribution<int> spread(0, SRL0_BAY_IGNITION_PERIOD_SPREAD - 1);
            const int period = SRL0_BAY_IGNITION_PERIOD_BASE + spread(RandomEngine());
            am->PlaySound(AudioSampleType::BAY_IGNITION, SRL0_BAY_IGNITION_VOLUME / 64.0f,
                          static_cast<int>(3579545u / period));
            break;
        }
        case IntroSound::Hit100: hit(100); break;
        case IntroSound::Hit200: hit(200); break;
        case IntroSound::Hit150: hit(150); break;
        case IntroSound::Screech: {
            std::uniform_int_distribution<int> spread(0, SRL0_TIRE_SCREECH_PERIOD_SPREAD - 1);
            const int period = SRL0_TIRE_SCREECH_PERIOD_BASE + spread(RandomEngine());
            am->PlaySound(AudioSampleType::TIRE_SCREECH, SRL0_TIRE_SCREECH_VOLUME / 64.0f,
                          static_cast<int>(3579545u / period));
            break;
        }
        case IntroSound::StartMusic:
            musicStarted = true;
            am->RestartMusic();
            break;
    }
}

void Intro::DrawScene() {
    if (dosPics[0]) {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        Bitmap* pic = dosPics[std::clamp(dosStage, 0, 2)].get();
        if (pic) {
            // The logo at (40, 40); the title and the plate at the top left.
            pic->SetPosition(dosStage == 0 ? 0x28 : 0, dosStage == 0 ? 0x28 : 0);
            pic->SetVisible(true);
            pic->Draw();
        }
        return;
    }
    const Palette colors = BitmapParser().PreparePalette(
        std::vector<uint16_t>(player.Palette().begin(), player.Palette().end()), true);

    void* pixels = nullptr;
    int pitch = 0;
    if (SDL_LockTexture(frame.get(), nullptr, &pixels, &pitch) != 0) return;
    const uint8_t* src = player.Front();
    for (int y = 0; y < IntroPlayer::kHeight; y++) {
        auto* row = reinterpret_cast<SrLibColor*>(static_cast<uint8_t*>(pixels) + y * pitch);
        for (int x = 0; x < IntroPlayer::kWidth; x++) {
            row[x] = colors[src[y * IntroPlayer::kWidth + x] & 63];
        }
    }
    SDL_UnlockTexture(frame.get());
    SDL_RenderCopy(renderer, frame.get(), nullptr, nullptr);
}

void Intro::Leave() {
    if (leaving) return;
    leaving = true;
    if (!musicStarted) PlaySound(IntroSound::StartMusic);
    FadeOut();
}

void Intro::OnFadeComplete() {
    Scene::OnFadeComplete();
    if (leaving) {
        state.MoveToScene(SCENE_NAME_ENTRY);
    }
}

bool Intro::PushEvent(SDL_Event* event) {
    const bool isKey = event->type == SDL_KEYDOWN || event->type == SDL_KEYUP;
    const SDL_Keycode sym = event->key.keysym.sym;
    if (isKey && (sym == SDLK_ESCAPE || (sym >= SDLK_F1 && sym <= SDLK_F12))) {
        return false;
    }
    const bool key = event->type == SDL_KEYDOWN && event->key.repeat == 0;
    const bool pressed = key || event->type == SDL_MOUSEBUTTONDOWN ||
                         event->type == SDL_CONTROLLERBUTTONDOWN;
    // Deliberate: the original only lets you skip the title animation. DOS cuts one picture's wait.
    if (pressed) {
        if (dosPics[0]) NextDosStage();
        else Leave();
    }
    return isKey || pressed;
}
