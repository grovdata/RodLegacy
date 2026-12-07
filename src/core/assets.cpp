#include "core/log.h"
#include "core/assets.h"
#include <algorithm>
#include "core/game_text.h"

#include <exepack/unpack.hpp>

#include "gfx/bitmap.h"
#include "gfx/animated_bitmap.h"
#include "parsers/adf.h"
#include "parsers/libp.h"
#include "parsers/carcolor.h"
#include "core/embedded_loader.h"
#include "ui/main_font.h"
#include "core/zip_utils.h"
#include "race/race_sim.h"
#include <functional>
#include <set>
#include <fstream>

static size_t hashPalette(const std::vector<uint16_t>& palette) {
    size_t hash = 0;
    for (uint16_t val : palette) {
        hash ^= std::hash<uint16_t>{}(val) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
    }
    return hash;
}

extern "C" {
    #include "embedded_resources.h"
}

AssetManager::AssetManager() : carDecals(nullptr), audioManager(nullptr) {
    // Sized up front: LoadSettings runs before the packs are read.
    carSets.resize(GetCarSetDefs().size());
}

AssetManager::~AssetManager() {
    if (mainFont) {
        SDL_FreeSurface(mainFont->Surface);
        free(mainFont);
    }
    if (debugFont) {
        SDL_FreeSurface(debugFont->Surface);
        free(debugFont);
    }
    if (newspaperFont) {
        SDL_FreeSurface(newspaperFont->Surface);
        free(newspaperFont);
    }
    if (audioManager) {
        delete audioManager;
    }
}

void AssetManager::InitFonts() {
    LOG_INFO("Loading fonts from embedded resources");

    SDL_Surface* newspaperFontSurface = LoadSurfaceFromMemory(
        embedded_bee_png,
        embedded_bee_png_len
    );
    if (!newspaperFontSurface) {
        throw AssetLoadError("Failed to load embedded newspaper font");
    }
    newspaperFont = SFont_InitFont(newspaperFontSurface);
    if (!newspaperFont) {
        SDL_FreeSurface(newspaperFontSurface);
        throw AssetLoadError("Failed to initialize newspaper font");
    }

    SDL_Surface* debugFontSurface = LoadSurfaceFromMemory(
        embedded_lemon_png,
        embedded_lemon_png_len
    );
    if (!debugFontSurface) {
        throw AssetLoadError("Failed to load embedded debug font");
    }
    debugFont = SFont_InitFont(debugFontSurface);
    if (!debugFont) {
        SDL_FreeSurface(debugFontSurface);
        throw AssetLoadError("Failed to initialize debug font");
    }

    LOG_INFO("Newspaper and debug fonts loaded from embedded resources");
}

void AssetManager::LoadAmigaFontFromExe() {
    SFont_Font* amigaFont = LoadMainFontFromExe(Files(game).exe, game == SrGame::SR2);
    if (!amigaFont) {
        return;
    }

    if (mainFont) {
        SDL_FreeSurface(mainFont->Surface);
        free(mainFont);
    }
    mainFont = amigaFont;
    LOG_INFO("Main font loaded from Amiga Street_Rod executable");
}

void AssetManager::InitMousePointers() {
    // SR2 has pointers at different offset
    const bool sr2 = game == SrGame::SR2;
    constexpr size_t kSr2PointerShift = 0x2B04;
    uint16_t* srExeData_uint16 = reinterpret_cast<uint16_t*>(Files(game).exe.data() + (sr2 ? kSr2PointerShift : 0));

    for (int i = 0; i < SrLibAmigaSpriteAssetCount; i++) {
        // SR2's pump slot points at the hand sprite.
        const int infoIndex = (sr2 && i == SrLibAmigaSpriteAssetMousePointerPump)
                                  ? SrLibAmigaSpriteAssetMousePointerHand : i;
        SrLibAmigaSpriteInfo info = SPRITE_INFO_LOOKUP[infoIndex];
        std::vector<SrLibColor> buffer(info.width * info.height);
        SrLibAmigaSpriteAsset pointer = (SrLibAmigaSpriteAsset)i;
        SrLibAmigaSpriteReadMousePointer(srExeData_uint16, (SrLibAmigaSpriteAsset)infoIndex, buffer.data());
        std::unique_ptr<Bitmap> mousePointer = std::make_unique<Bitmap>();
        mousePointer->LoadBitmapFromChunky(buffer, info.width, info.height);
        mousePointer->SetDimensions(info.width, info.height);
        mousePointers[pointer] = std::move(mousePointer);
    }

    if (!SrLibDos()) return;
    // LIB1 1 in the Amiga's pointer order: SR1's wrench, hand, pump and rag 24 wide, SR2's first three 16 wide.
    const int count = SrLibDosSr2() ? 3 : 4;
    const int w = SrLibDosSr2() ? 16 : 24;
    auto sheet = DecodeDosSprite(dosLib1, dosLib1Entries, DOS_LIB1_MOUSE_POINTERS);
    for (int i = 0; sheet && i < count; i++) {
        auto ptr = std::make_unique<Bitmap>(w, 16, 32);
        SDL_Rect src = {0, 16 * i, w, 16};
        SDL_SetSurfaceBlendMode(sheet->GetSurface(), SDL_BLENDMODE_NONE);
        SDL_BlitSurface(sheet->GetSurface(), &src, ptr->GetSurface(), nullptr);
        ptr->UpdateFromSurface();
        ptr->SetDimensions(w, 16);
        mousePointers[static_cast<SrLibAmigaSpriteAsset>(i)] = std::move(ptr);
    }
    // No thumbs on DOS.
    for (SrLibAmigaSpriteAsset thumb : {SrLibAmigaSpriteAssetMousePointerThumbsUp, SrLibAmigaSpriteAssetMousePointerThumbsDown}) {
        mousePointers[thumb] = std::make_unique<Bitmap>(*mousePointers[SrLibAmigaSpriteAssetMousePointerHand]);
    }
}

static byte_vector TakeAdfBytes(AdfFileData* data) {
    if (!data) return {};
    byte_vector result(static_cast<uint8_t*>(data->data),
                       static_cast<uint8_t*>(data->data) + data->size);
    free_adf_file_data(data);
    return result;
}

// Mount the ADF once and pull every named file. Throws AssetLoadError on mount
// failure or when a required name is missing.
static std::vector<byte_vector> ExtractManyFromAdf(const byte_vector& adf,
                                                   const std::vector<const char*>& names,
                                                   bool required = true) {
    std::vector<AdfFileData*> raw(names.size(), nullptr);
    if (!extract_adf_files_from_buffer(adf.data(), adf.size(), names.data(), raw.data(), names.size())) {
        throw AssetLoadError("Failed to mount ADF image");
    }
    std::vector<byte_vector> out;
    out.reserve(names.size());
    for (size_t i = 0; i < names.size(); ++i) {
        if (!raw[i]) {
            if (required) {
                for (AdfFileData* d : raw) free_adf_file_data(d);
                throw AssetLoadError(std::string("Failed to extract ") + names[i] + " from ADF");
            }
            out.emplace_back();
            continue;
        }
        out.push_back(TakeAdfBytes(raw[i]));
        raw[i] = nullptr;
    }
    return out;
}

static byte_vector ReadWholeFile(const fs::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return {};
    const auto size = f.tellg();
    f.seekg(0);
    byte_vector out(static_cast<size_t>(size));
    f.read(reinterpret_cast<char*>(out.data()), size);
    return out;
}

AssetManager::GameAssets& AssetManager::Files(SrGame which) {
    return games[which];
}

const AssetManager::GameAssets& AssetManager::Files(SrGame which) const {
    static const GameAssets none;
    auto it = games.find(which);
    return it != games.end() ? it->second : none;
}

bool AssetManager::IsGameLoaded(SrGame which) const {
    return !Files(which).libP.empty();
}

bool AssetManager::LoadGame(SrGame which, std::string* error) {
    if (IsGameLoaded(which)) return true;

    // Both games lay their disks out the same way.
    const SrGameFiles& gf = SrGameGetFiles(which);
    const char* disk1Name = SrLibArchiveNames[gf.disk1];
    const char* disk2Name = SrLibArchiveNames[gf.disk2];
    const fs::path disk1Path = gameBasePath / disk1Name;
    const fs::path disk2Path = gameBasePath / disk2Name;
    const fs::path zipPath   = gameBasePath / gf.zipName;

    auto fail = [&](const std::string& why) {
        LOG_INFO("%s: %s", gf.displayName, why.c_str());
        if (error) *error = std::string(gf.displayName) + ": " + why;
        return false;
    };

    GameAssets ga;
    const bool loose = fs::exists(disk1Path) && fs::exists(disk2Path);
    if (loose) {
        // A bad disk surfaces as unreadable art much later, so check now.
        if (SrLibVerifyChecksum(disk1Path.string().c_str(),
                                SrLibArchiveChecksums[gf.disk1]) != SrLibStatusSuccess) {
            return fail(std::string(disk1Name) + " is corrupted (checksum mismatch)");
        }
        if (SrLibVerifyChecksum(disk2Path.string().c_str(),
                                SrLibArchiveChecksums[gf.disk2]) != SrLibStatusSuccess) {
            return fail(std::string(disk2Name) + " is corrupted (checksum mismatch)");
        }
        LOG_INFO("Loading %s from ADF files in %s", gf.displayName,
                 gameBasePath.string().c_str());
        ga.disk1Adf = ReadWholeFile(disk1Path);
        ga.disk2Adf = ReadWholeFile(disk2Path);
    } else if (fs::exists(zipPath)) {
        LOG_INFO("Loading %s from %s in %s", gf.displayName, gf.zipName,
                 gameBasePath.string().c_str());
        auto disks = ZipExtractMany(zipPath, {disk1Name, disk2Name});
        ga.disk1Adf = std::move(disks[0]);
        ga.disk2Adf = std::move(disks[1]);
    } else {
        return fail(std::string("no ") + disk1Name + " / " + disk2Name + " and no " +
                    gf.zipName + " in " + gameBasePath.string());
    }
    if (ga.disk1Adf.empty() || ga.disk2Adf.empty()) {
        return fail("could not read both disk images");
    }

    // The whole images stay resident anyway. Mount each ADF once.
    try {
        if (which == SrGame::SR2) {
            auto disk1Files = ExtractManyFromAdf(ga.disk1Adf,
                                                 {"Street_Rod", "libstart.p", "SR2_end"}, false);
            if (disk1Files[0].empty() || disk1Files[1].empty()) {
                return fail("Failed to extract Street_Rod or libstart.p from ADF");
            }
            ga.exe = std::move(disk1Files[0]);
            ga.libStart = std::move(disk1Files[1]);
            ga.srEnd = std::move(disk1Files[2]);
            if (ga.srEnd.empty()) {
                LOG_WARN("%s: Failed to extract SR2_end from ADF, no ending", gf.displayName);
            }
        } else {
            auto disk1Files = ExtractManyFromAdf(ga.disk1Adf, {"Street_Rod", "libstart.p"});
            ga.exe = std::move(disk1Files[0]);
            ga.libStart = std::move(disk1Files[1]);
        }
        auto disk2Files = ExtractManyFromAdf(ga.disk2Adf, {"lib.p", gf.dataFile});
        ga.libP = std::move(disk2Files[0]);
        ga.data = std::move(disk2Files[1]);
    } catch (const AssetLoadError& e) {
        return fail(e.what());
    }

    ga.imageEntries = bp.ReadEntries(ga.libP);
    if (which == SrGame::SR2) {
        ga.palettes = SrLibReadSr2Palettes(ga.exe);
        if (ga.palettes.empty()) {
            LOG_WARN("%s: no palette table in the executable, using Street Rod's",
                     gf.displayName);
        }
    }

    LOG_INFO("Loaded %s: %d lib.p assets", gf.displayName, ga.imageEntries.first);
    games[which] = std::move(ga);
    return true;
}

byte_vector& AssetManager::GetLibPData(SrGame which) { return Files(which).libP; }
byte_vector& AssetManager::GetSrData(SrGame which)  { return Files(which).data; }
byte_vector& AssetManager::GetLibStartData()        { return Files(game).libStart; }
byte_vector& AssetManager::GetSrExeData()           { return Files(game).exe; }
byte_vector& AssetManager::GetSrExeData(SrGame which) { return Files(which).exe; }
const byte_vector& AssetManager::GetDisk2Adf() const { return Files(game).disk2Adf; }

const std::pair<int, std::vector<BitmapEntry_t>>& AssetManager::GetImageEntries(SrGame which) {
    return Files(which).imageEntries;
}

void AssetManager::InitStockPalettes() {
    stockPalettes[StockPaletteAmigaDiner] = bp.PreparePalette(bp.GetStockPalette(StockPaletteAmigaDiner), true);
    stockPalettes[StockPaletteAmigaGasStation] = bp.PreparePalette(bp.GetStockPalette(StockPaletteAmigaGasStation), true);
    stockPalettes[StockPaletteAmigaDriving] = bp.PreparePalette(bp.GetStockPalette(StockPaletteAmigaDriving), true);
}

void AssetManager::InitAudio(bool muteAudio) {
    // SR.EXE palettes (intro etc.) need the unpacked image even with audio muted.
    auto loadSrExe = [&]() {
        if (!dosSrExeUnpacked_vec.empty()) return;
        byte_vector srExePacked;
        const fs::path srExePath = gameBasePath / "SR.EXE";
        const fs::path sr1pcZipPath = gameBasePath / "sr1pc.zip";
        if (fs::exists(srExePath)) {
            std::ifstream f(srExePath, std::ios::binary | std::ios::ate);
            if (f) {
                auto sz = f.tellg();
                f.seekg(0);
                srExePacked.resize(static_cast<size_t>(sz));
                if (!f.read(reinterpret_cast<char*>(srExePacked.data()), sz))
                    srExePacked.clear();
            }
        } else if (fs::exists(sr1pcZipPath)) {
            srExePacked = ZipExtractToMemory(sr1pcZipPath, "SR1/SR.EXE");
        }
        if (srExePacked.empty()) return;
        exepack::UnpackExeResult unpacked =
            exepack::unpack_exepack_to_exe_bytes(srExePacked.data(), srExePacked.size());
        if (!unpacked.ok()) {
            LOG_WARN("EXEPACK unpack of SR.EXE failed: %s", unpacked.error.c_str());
            return;
        }
        dosSrExeUnpacked_vec = std::move(unpacked.exe_bytes);
    };
    loadSrExe();

    if (muteAudio) {
        LOG_INFO("Audio system disabled (muted)");
        return;
    }

    LOG_INFO("Initializing audio system");

    audioManager = new AudioManager();
    audioManager->SetSr2Game(game == SrGame::SR2);

    const byte_vector& disk1 = Files(game).disk1Adf;
    if (!audioManager->Initialize(disk1.data(), disk1.size())) {
        LOG_WARN("Audio initialization failed, continuing without audio");
        delete audioManager;
        audioManager = nullptr;
    } else {
        LOG_INFO("Audio system initialized successfully");

        if (!disk1.empty()) {
            audioManager->InitAmigaMusic(disk1.data(), disk1.size(), game == SrGame::SR2);
        }

        if (!dosSrExeUnpacked_vec.empty()) {
            audioManager->InitPCSpeakerFromExeBytes(dosSrExeUnpacked_vec.data(),
                                                    dosSrExeUnpacked_vec.size());
            LOG_INFO("PC speaker music loaded from SR.EXE");
        } else {
            LOG_INFO("No SR.EXE or sr1pc.zip found, no PC speaker music");
        }

        byte_vector srExePacked;
        const fs::path srExePath = gameBasePath / "SR.EXE";
        if (fs::exists(srExePath)) {
            std::ifstream f(srExePath, std::ios::binary | std::ios::ate);
            if (f) {
                auto sz = f.tellg();
                f.seekg(0);
                srExePacked.resize(static_cast<size_t>(sz));
                if (!f.read(reinterpret_cast<char*>(srExePacked.data()), sz))
                    srExePacked.clear();
            }
        }

        // Street Rod 2's own speaker loops, from its SR.EXE: in sr2pc.zip, or loose if that SR.EXE is SR2's.
        if (game == SrGame::SR2) {
            const fs::path sr2Zip = gameBasePath / "sr2pc.zip";
            std::vector<byte_vector> candidates;
            if (fs::exists(sr2Zip)) candidates.push_back(ZipExtractToMemory(sr2Zip, "SR.EXE"));
            if (!srExePacked.empty()) candidates.push_back(srExePacked);
            for (const byte_vector& packed : candidates) {
                if (packed.empty()) continue;
                exepack::UnpackExeResult unpacked = exepack::unpack_exepack_to_exe_bytes(packed.data(), packed.size());
                const byte_vector& exe = unpacked.ok() ? unpacked.exe_bytes : packed;
                std::vector<pcspk::LoopSong> loops = pcspk::ReadLoopsSr2(exe.data(), exe.size());
                if (loops[static_cast<size_t>(pcspk::Loop::IdlePutt)].events.empty()) continue;
                audioManager->SetPcSpeakerLoops(std::move(loops));
                LOG_INFO("PC speaker loops: Street Rod 2's own");
                std::vector<std::vector<SrNote>> songs;
                if (sr2_exe_build_songs(exe.data(), exe.size(), songs)) {
                    std::vector<std::string> names;
                    for (size_t i = 0; i < songs.size(); ++i) names.push_back("Song " + std::to_string(i + 1));
                    audioManager->SetPcSpeakerSongs(std::move(songs), std::move(names));
                }
                break;
            }
        }

        // Street Rod 2's AdLib soundtrack: the MSR.SND instrument bank plus the
        // .MUS songs, loose in the game folder or inside sr2pc.zip.
        fs::path sndPath   = gameBasePath / "MSR.SND";
        fs::path sr2ZipPath = gameBasePath / "sr2pc.zip";
        if (fs::exists(sndPath) || fs::exists(sr2ZipPath)) {
            byte_vector snd = LoadDosDataFile(sndPath, sr2ZipPath, "MSR.SND",
                                              "SR2 AdLib instruments");
            if (!snd.empty() && audioManager->InitAdlibMusic(snd.data(), snd.size())) {
                // The three in-game songs, in the game's own order.
                struct AdlibSong { const char* file; const char* label; };
                static const AdlibSong kSongs[] = {
                    {"MSRBEG.MUS", "Intro"},
                    {"MSR24.MUS",  "Song 1"},
                    {"MSR2.MUS",   "Song 2"},
                };
                auto load = [&](const char* file) {
                    return LoadDosDataFile(gameBasePath / file, sr2ZipPath, file, "SR2 AdLib song");
                };
                int loaded = 0;
                for (const AdlibSong& song : kSongs) {
                    byte_vector mus = load(song.file);
                    if (!mus.empty() &&
                        audioManager->AddAdlibSong(song.label, mus.data(), mus.size())) {
                        loaded++;
                    }
                }
                byte_vector win = load("MSR21.MUS");
                if (!win.empty()) {
                    audioManager->SetAdlibVictorySong("Victory", win.data(), win.size());
                }
                LOG_INFO("AdLib music: %d songs loaded", loaded);
            }
        }

        // The C64 soundtrack: the player PRGs on STREETR1.D64, loose or inside sr1commodore.zip.
        const fs::path d64Path = gameBasePath / "STREETR1.D64";
        const fs::path c64Zip  = gameBasePath / "sr1commodore.zip";
        if (fs::exists(d64Path) || fs::exists(c64Zip)) {
            byte_vector d64 = LoadDosDataFile(d64Path, c64Zip, "STREETR1.D64", "C64 music");
            if (!d64.empty()) audioManager->InitC64Music(d64);
        }
    }
}

void AssetManager::Init(const fs::path& validatedPath, bool muteAudio, SrGame whichGame, bool dosVersion) {
    try {
        game = whichGame;
        dos = dosVersion;
        gameBasePath = validatedPath;
        dataPath = gameBasePath;
        InitFonts();
        std::string error;
        if (!LoadGame(game, &error)) throw AssetLoadError(error);
        GameText::Load(Files(game).exe, game == SrGame::SR2);
        LoadAmigaFontFromExe();
        InitStockPalettes();
        InitAudio(muteAudio);
    } catch (const AssetLoadError& e) {
        LOG_ERROR("Failed to initialize asset manager: %s", e.what());
        throw;
    }

}

SFont_Font* AssetManager::GetMainFont() {
    return mainFont;
}

SFont_Font* AssetManager::GetDebugFont() {
    return debugFont;
}

SFont_Font* AssetManager::GetNewspaperFont() {
    return newspaperFont;
}

Palette AssetManager::GetStockPalette(StockPalette palette) {
    auto it = stockPalettes.find(palette);
    if (it == stockPalettes.end()) {
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "GetStockPalette: palette %d not found", (int)palette);
        return stockPalettes.at(StockPaletteAmigaDiner);
    }
    return it->second;
}

void AssetManager::ReadAssets() {
    try {
        // The played game's art is decoded up front; another game's waits
        // until something asks for one of its sprites - see GetBitmapAsset.
        GameAssets& played = Files(game);
        for (int i = 0; i < played.imageEntries.first; i++) {
            UpdateAsset(played.libP, i, game);
        }

        InitDosArt();
        g_dosPaints = dos;
        LoadSettings();

        LoadCarDecals();

        InitMousePointers();
        InitDosAssets();
        InitCarSets();

    } catch (const std::exception& e) {
        LOG_ERROR("Failed to read assets: %s", e.what());
        throw;
    }
}

void AssetManager::UpdateAsset(byte_vector& libfile, int index, SrGame fromGame) {
    Palette empty;
    UpdateAsset(libfile, index, empty, fromGame);
}


void AssetManager::UpdateAsset(byte_vector& libfile, int index, Palette& carPalette,
                               SrGame fromGame) {
    const auto& entries = GetImageEntries(fromGame);
    if (index < 0 || index >= (int)entries.second.size()) {
        LOG_ERROR("UpdateAsset: index %d outside lib.p (%zu entries)", index, entries.second.size());
        return;
    }
    BitmapEntry_t b = entries.second[index];
    std::vector<uint8_t> data = bp.ReadImage(libfile, b, index, entries.first);
    std::vector<uint16_t> palData =
        bp.GetPalette(SrLibFileAmigaLibP, index, fromGame, Files(fromGame).palettes);
    Palette pal = bp.PreparePalette(palData, true);
    std::vector<SrLibColor> chunkyData = bp.PlanarToChunky(data, b, pal, carPalette, index, fromGame);

    Asset a;
    a.id = index;
    a.location = SrLibFileAmigaLibP;
    a.game = fromGame;
    a.type = bp.GetAssetType(SrLibFileAmigaLibP, index, fromGame);

    bool isMask = a.type == LibAssetMask;
    const bool loadOpaque = bp.LoadsOpaque(SrLibFileAmigaLibP, index, fromGame);

    if (a.type == LibAssetSpritesheet) {
        std::pair<int, int> info = bp.GetSpritesheetInfo(SrLibFileAmigaLibP, index, fromGame);
        std::unique_ptr<AnimatedBitmap> spriteSheet = std::make_unique<AnimatedBitmap>();
        spriteSheet->LoadBitmapFromChunky(chunkyData, b.width, b.height, isMask, loadOpaque);
        spriteSheet->SetDimensions(b.width, b.height);
        if (info.first > 0 && info.second > 0) {
            spriteSheet->SetGrid(info.first, info.second);
        }
        imageAssets.push_back(std::make_pair(a, std::move(spriteSheet)));
    } else {
        std::unique_ptr<Bitmap> bitmap = std::make_unique<Bitmap>();
        bitmap->LoadBitmapFromChunky(chunkyData, b.width, b.height, isMask, loadOpaque);
        bitmap->SetDimensions(b.width, b.height);
        imageAssets.push_back(std::make_pair(a, std::move(bitmap)));
    }
}


void AssetManager::UpdateAssetWithCarPalette(byte_vector& libfile, int index, StandardCarColor palette,
                                           SrGame fromGame) {
    std::vector<uint16_t> carPalette = GetStandardCarColor(palette);
    Palette newPalette = bp.PrepareCarPalette(carPalette);
    UpdateAsset(libfile, index, newPalette, fromGame);
}

std::vector<uint16_t> AssetManager::GetAssetPalette(const Asset& asset) {
    return bp.GetPalette(asset.location, asset.id, asset.game,
                         Files(asset.game).palettes);
}

// In the DOS version every picture should be DOS art; this lists the Amiga ones that get through (--debug).
static void NoteAmigaArtInDos(const Asset& asset, const char* how) {
    static std::set<std::pair<int, int>> seen;
    if (!SrLibDos() || asset.location != SrLibFileAmigaLibP) return;
    if (seen.insert({static_cast<int>(asset.game), asset.id}).second) {
        LOG_INFO("DOS mode, Amiga picture: game %d id %d (%s)", static_cast<int>(asset.game), asset.id, how);
    }
}

Bitmap* AssetManager::GetBitmapAsset(const Asset& asset) {
    // Street Rod 2 also shows some of Street Rod's lib.p screens (the roster, the hall of fame).
    if (((SrLibDosSr1() && asset.game == SrGame::SR1) || SrLibDosSr2()) && asset.location == SrLibFileAmigaLibP) {
        if (Bitmap* dos = GetDosArt(asset)) return dos;
    }
    NoteAmigaArtInDos(asset, "plain");

    for (auto& i : imageAssets) {
        if (i.first == asset) {
            return i.second.get();
        }
    }

    // Only the played game's lib.p is decoded up front.
    if (asset.location == SrLibFileAmigaLibP && IsGameLoaded(asset.game)) {
        UpdateAsset(GetLibPData(asset.game), asset.id, asset.game);
        for (auto& i : imageAssets) {
            if (i.first == asset) return i.second.get();
        }
    }

    LOG_ERROR("Warning: Asset not found (wrong type of asset?): %d", asset.id);
    return nullptr;
}

// SR2 has no stickers.
void AssetManager::LoadCarDecals() {
    if (game != SrGame::SR1) return;
    const Asset asset = {LibAssetSpritesheet, SrLibFileAmigaLibP, DECALS};
    const SDL_Rect cropDecal = {4, 9, 222, 51};
    if (!amigaDecals) {
        const SrDosArt saved = SrLibDosArt();
        SrLibSetDosArt(SrDosArt::Off);
        amigaDecals = static_cast<AnimatedBitmap*>(GetBitmapAsset(asset));
        SrLibSetDosArt(saved);
        if (!amigaDecals) throw AssetLoadError("Failed to load car decals");
        amigaDecals->Crop(cropDecal);
    }
    carDecals = amigaDecals;
}

AnimatedBitmap* AssetManager::GetCarDecals() {
    return this->carDecals;
}

Bitmap* AssetManager::GetBitmapAssetWithPalette(byte_vector& libfile, Asset asset, const std::vector<uint16_t>& carPalette) {
    size_t paletteHash = hashPalette(carPalette);
    AssetPaletteKey cacheKey{asset.id, paletteHash, asset.game};

    auto it = paletteVariantCache.find(cacheKey);
    if (it != paletteVariantCache.end()) {
        return it->second.get();
    }

    NoteAmigaArtInDos(asset, "car paint");
    CreateAndCachePaletteVariant(libfile, asset, carPalette, cacheKey);
    return paletteVariantCache[cacheKey].get();
}

void AssetManager::CreateAndCachePaletteVariant(byte_vector& libfile, const Asset& asset, const std::vector<uint16_t>& carPalette, const AssetPaletteKey& cacheKey) {
    const int index = asset.id;
    const auto& entries = GetImageEntries(asset.game);
    if (index < 0 || index >= (int)entries.second.size()) {
        LOG_ERROR("CreateAndCachePaletteVariant: index %d outside lib.p (%zu entries)",
                  index, entries.second.size());
        return;
    }
    BitmapEntry_t b = entries.second[index];
    std::vector<uint8_t> data = bp.ReadImage(libfile, b, index, entries.first);
    std::vector<uint16_t> palData =
        bp.GetPalette(asset.location, index, asset.game, Files(asset.game).palettes);

    Palette processedCarPalette = bp.PrepareCarPalette(carPalette);
    Palette basePal = bp.PreparePalette(palData, true);

    std::vector<SrLibColor> chunkyData = bp.PlanarToChunky(data, b, basePal, processedCarPalette, index, asset.game);

    const LibAssetType type = bp.GetAssetType(asset.location, index, asset.game);
    const bool isMask = type == LibAssetMask;
    const bool loadOpaque = bp.LoadsOpaque(asset.location, index, asset.game);

    std::unique_ptr<Bitmap> bitmap = std::make_unique<Bitmap>();
    bitmap->LoadBitmapFromChunky(chunkyData, b.width, b.height, isMask, loadOpaque);
    bitmap->SetDimensions(b.width, b.height);

    // Not in imageAssets, to prevent unbounded growth.
    paletteVariantCache[cacheKey] = std::move(bitmap);
}

byte_vector AssetManager::LoadDosDataFile(const fs::path& loosePath, const fs::path& zipPath,
        const std::string& zipEntry, const char* what) {
    byte_vector data;

    if (fs::exists(loosePath)) {
        std::ifstream file(loosePath, std::ios::binary | std::ios::ate);
        if (!file) {
            LOG_INFO("Failed to open %s at %s", what, loosePath.string().c_str());
            return {};
        }
        std::streamsize size = file.tellg();
        file.seekg(0, std::ios::beg);
        data.resize(size);
        if (!file.read(reinterpret_cast<char*>(data.data()), size)) {
            LOG_INFO("Failed to read %s at %s", what, loosePath.string().c_str());
            return {};
        }
        return data;
    }

    if (fs::exists(zipPath)) {
        data = ZipExtractToMemory(zipPath, zipEntry);
        if (data.empty()) {
            LOG_INFO("%s found but %s not inside, %s unavailable",
                     zipPath.filename().string().c_str(), zipEntry.c_str(), what);
        }
        return data;
    }

    LOG_INFO("No %s or %s found, %s unavailable",
             loosePath.filename().string().c_str(), zipPath.filename().string().c_str(), what);
    return {};
}

std::unique_ptr<Bitmap> AssetManager::DecodeDosSprite(byte_vector& libData,
        const std::pair<int, std::vector<DOSBitmapEntry_t>>& entries, int index,
        const std::vector<uint16_t>* carPalette, bool sheet, int darkEntry, int lightEntry,
        const Palette* fixedPalette) {
    if (index < 0 || index >= entries.first) {
        return nullptr;
    }

    DOSBitmapEntry_t entry = entries.second[index];
    std::vector<uint8_t> planarData = bp.ReadImageDOS(libData, entry, index, entries.first);
    Palette palette = fixedPalette ? *fixedPalette
                    : carPalette   ? bp.GetDOSCarPalette(entry.type, *carPalette, darkEntry, lightEntry)
                                   : bp.GetDOSPalette(entry.type);
    // Street Rod's pictures in Street Rod 2 (its cars and drivers) keep Street Rod's palette: colour 10 is red there,
    // light blue in SR2's screens.
    if (!fixedPalette && SrLibDosSr2() && &libData != &dosLib3 && &libData != &sr1DosLib2) {
        const Palette screen = DosPaletteFromRegisters(DOS_SR2_SCREEN_REGS);
        for (int i = 1; i < 16; i++) {
            if (i != 6 && i != 7) palette[i] = screen[i];
        }
    }
    std::vector<SrLibColor> chunkyData = bp.PlanarToChunky(planarData, entry, palette);

    std::unique_ptr<Bitmap> bitmap = sheet ? std::make_unique<AnimatedBitmap>() : std::make_unique<Bitmap>();
    // Opaque, so black pixels are preserved.
    bitmap->LoadBitmapFromChunky(chunkyData, entry.width, entry.height, false, true);

    // Colour 0 is see-through: punch alpha by pixel value, since a paint colour can equal the colour-0 marker.
    if (entry.type == 1) {
        SDL_Surface* surf = bitmap->GetSurface();
        const size_t plane = static_cast<size_t>(entry.width / 8 * entry.height);
        if (surf && planarData.size() >= plane * 4) {
            SDL_LockSurface(surf);
            for (int y = 0; y < entry.height; y++) {
                uint32_t* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(surf->pixels) + y * surf->pitch);
                for (int x = 0; x < entry.width; x++) {
                    const size_t at = static_cast<size_t>(y * (entry.width / 8) + x / 8);
                    const uint8_t bit = static_cast<uint8_t>(0x80 >> (x % 8));
                    if (!((planarData[at] | planarData[at + plane] | planarData[at + 2 * plane] |
                           planarData[at + 3 * plane]) & bit)) {
                        row[x] &= ~surf->format->Amask;
                    }
                }
            }
            SDL_UnlockSurface(surf);
            bitmap->UpdateFromSurface();
        }
    }

    return bitmap;
}

void AssetManager::InitDosArt() {
    SrLibSetDosArt(SrDosArt::Off);
    srrace::SetSr2Dos(false);
    if (!dos || (game != SrGame::SR1 && game != SrGame::SR2)) return;
    const bool sr2 = game == SrGame::SR2;
    const char* zipName = sr2 ? "sr2pc.zip" : "sr1pc.zip";
    auto load = [&](const std::string& name) {
        return LoadDosDataFile(gameBasePath / name, gameBasePath / zipName, (sr2 ? "" : "SR1/") + name, "DOS art");
    };
    dosLib1 = load("LIB1");
    dosLib2 = load("LIB2");
    dosLib3 = sr2 ? load("LIB3") : byte_vector{};
    dosHotData = load(sr2 ? "SR2_DATA" : "HOT_DATA");
    dosSr2Shp = sr2 ? load("SR2_SHP") : byte_vector{};
    if (dosLib1.empty() || dosLib2.empty() || dosHotData.empty() || (sr2 && dosLib3.empty())) {
        LOG_WARN("DOS files missing from %s or the game folder, using Amiga mode", zipName);
        dos = false;
        return;
    }
    dosLib1Entries = bp.ReadEntriesDOS(dosLib1, sr2);
    dosLib2Entries = bp.ReadEntriesDOS(dosLib2, sr2);
    if (sr2) dosLib3Entries = bp.ReadEntriesDOS(dosLib3, true);
    // Street Rod's cars in Street Rod 2 take Street Rod's DOS art.
    sr1DosLib2.clear();
    sr1DosHotData.clear();
    if (sr2 && DosAvailable(gameBasePath, SrGame::SR1)) {
        auto loadSr1 = [&](const std::string& name) {
            return LoadDosDataFile(gameBasePath / name, gameBasePath / "sr1pc.zip", "SR1/" + name, "Street Rod DOS cars");
        };
        sr1DosLib2 = loadSr1("LIB2");
        sr1DosHotData = loadSr1("HOT_DATA");
        if (!sr1DosLib2.empty()) sr1DosLib2Entries = bp.ReadEntriesDOS(sr1DosLib2, false);
    }
    // The audio set-up has SR1's SR.EXE unpacked unless audio is off; an SR2 run needs its own.
    if (sr2 || dosSrExeUnpacked_vec.empty()) {
        const byte_vector packed = load("SR.EXE");
        exepack::UnpackExeResult unpacked = exepack::unpack_exepack_to_exe_bytes(packed.data(), packed.size());
        if (unpacked.ok()) dosSrExeUnpacked_vec = std::move(unpacked.exe_bytes);
    }
    SrLibSetDosArt(sr2 ? SrDosArt::Sr2 : SrDosArt::Sr1);
    srrace::SetSr2Dos(sr2);
    if (SFont_Font* dosFont = sr2 ? LoadDosFontFromExe(dosSrExeUnpacked_vec, 0x26E6, 6)
                                  : LoadDosFontFromExe(dosSrExeUnpacked_vec)) {
        if (mainFont) {
            SDL_FreeSurface(mainFont->Surface);
            free(mainFont);
        }
        mainFont = dosFont;
    }
    LOG_INFO("DOS art: LIB1 %d, LIB2 %d, LIB3 %d pictures", dosLib1Entries.first, dosLib2Entries.first,
             sr2 ? dosLib3Entries.first : 0);
}

// nullptr when the asset has no DOS picture.
Bitmap* AssetManager::GetDosArt(const Asset& asset) {
    const int key = static_cast<int>(asset.game) * 1000 + asset.id;
    auto cached = dosArtCache.find(key);
    if (cached != dosArtCache.end()) return cached->second.get();

    const bool sr2 = asset.game == SrGame::SR2;
    int pic = sr2 ? DosSr2PictureForAmiga(asset.id)
                  : SrLibDosSr2() ? DosSr2PictureForSr1Screen(asset.id) : DosSr1PictureForAmiga(asset.id);
    // Street Rod 2's DOS version: Street Rod's cars and drivers, with Street Rod's DOS LIB2.
    bool sr1Lib = false;
    if (pic < 0 && !sr2 && SrLibDosSr2() && HasSr1DosCars()) {
        pic = DosSr1PictureForAmiga(asset.id);
        sr1Lib = pic / 1000 == 1;
        if (!sr1Lib) pic = -1;
    }
    if (pic < 0) return nullptr;
    const int index = pic % 1000;
    auto [data, entries] = DosLib(pic, sr1Lib);
    const bool sheet = bp.GetAssetType(SrLibFileAmigaLibP, asset.id, asset.game) == LibAssetSpritesheet;
    // The hall of fame has a palette of its own.
    const Palette hall = DosPaletteFromRegisters({9, 1, 8, 0, 15, 7, 11, 3, 14, 2, 4, 12, 13, 10, 6, 14});
    auto bitmap = DecodeDosSprite(data, entries, index, nullptr, sheet, DOS_CAR_SHADE_DARK, DOS_CAR_SHADE_LIGHT,
                                  SrLibDosSr2() && pic == 1209 ? &hall : nullptr);
    if (!bitmap) return nullptr;
    const DOSBitmapEntry_t& entry = entries.second[index];
    bitmap->SetDimensions(entry.width, entry.height);
    if (sheet) {
        std::pair<int, int> grid = bp.GetSpritesheetInfo(SrLibFileAmigaLibP, asset.id, asset.game);
        if (grid.first > 0 && grid.second > 0) {
            static_cast<AnimatedBitmap*>(bitmap.get())->SetGrid(grid.first, grid.second);
        }
    }
    Bitmap* raw = bitmap.get();
    dosArtCache[key] = std::move(bitmap);
    return raw;
}

byte_vector AssetManager::ReadDosExe(uint16_t seg, uint16_t off, size_t n) const {
    return DosExeRead(dosSrExeUnpacked_vec, seg, off, n);
}

Bitmap* AssetManager::GetDosLib2Sprite(int index, const std::vector<uint16_t>& carPalette, bool sr1Lib) {
    auto& cache = sr1Lib ? sr1DosLib2Cache : dosLib2Cache;
    AssetPaletteKey key{index, carPalette.empty() ? 0 : hashPalette(carPalette)};
    auto cached = cache.find(key);
    if (cached != cache.end()) return cached->second.get();

    auto [data, entries] = DosLib(HOT_DATA_SPRITE_BASE + index, sr1Lib);
    auto bitmap = DecodeDosSprite(data, entries, index, carPalette.empty() ? nullptr : &carPalette);
    if (!bitmap) return nullptr;
    const DOSBitmapEntry_t& entry = entries.second[index];
    bitmap->SetDimensions(entry.width, entry.height);
    Bitmap* raw = bitmap.get();
    cache[key] = std::move(bitmap);
    return raw;
}

AssetManager::DosLibRef AssetManager::DosLib(int pic, bool sr1Lib) {
    const int lib = pic / 1000;
    if (lib == 0) return {dosLib1, dosLib1Entries};
    if (lib == 1) return sr1Lib ? DosLibRef{sr1DosLib2, sr1DosLib2Entries} : DosLibRef{dosLib2, dosLib2Entries};
    return {dosLib3, dosLib3Entries};
}

std::unique_ptr<Bitmap> AssetManager::DecodeDosPicture(int pic, const std::vector<uint16_t>& carPalette,
                                                       int darkEntry, int lightEntry, bool sr1Lib) {
    auto [data, entries] = DosLib(pic, sr1Lib);
    const int index = pic % 1000;
    auto bitmap = DecodeDosSprite(data, entries, index, &carPalette, false, darkEntry, lightEntry);
    if (bitmap) bitmap->SetDimensions(entries.second[index].width, entries.second[index].height);
    return bitmap;
}

std::vector<uint8_t> AssetManager::DosPictureIndices(int pic, int* w, int* h) {
    auto [data, entries] = DosLib(pic);
    const int index = pic % 1000;
    if (index < 0 || index >= entries.first) return {};
    const DOSBitmapEntry_t& e = entries.second[index];
    const std::vector<uint8_t> planes = bp.ReadImageDOS(data, e, index, entries.first);
    const size_t plane = static_cast<size_t>(e.width / 8 * e.height);
    if (planes.size() < plane * 4) return {};
    std::vector<uint8_t> out(static_cast<size_t>(e.width * e.height));
    for (int y = 0; y < e.height; y++) {
        for (int x = 0; x < e.width; x++) {
            const size_t at = static_cast<size_t>(y * (e.width / 8) + x / 8);
            const int bit = 7 - x % 8;
            uint8_t v = 0;
            for (int p = 0; p < 4; p++) v |= static_cast<uint8_t>(((planes[at + p * plane] >> bit) & 1) << p);
            out[static_cast<size_t>(y * e.width + x)] = v;
        }
    }
    *w = e.width;
    *h = e.height;
    return out;
}

std::unique_ptr<Bitmap> AssetManager::DecodeDosLib1(int index, const Palette* palette) {
    auto bitmap = DecodeDosSprite(dosLib1, dosLib1Entries, index, nullptr, false, DOS_CAR_SHADE_DARK,
                                  DOS_CAR_SHADE_LIGHT, palette);
    if (bitmap) bitmap->SetDimensions(dosLib1Entries.second[index].width, dosLib1Entries.second[index].height);
    return bitmap;
}

Bitmap* AssetManager::GetDosLib2Masked(int index, int maskIndex) {
    auto cached = dosMaskedCache.find({index, maskIndex});
    if (cached != dosMaskedCache.end()) return cached->second.get();
    if (maskIndex < 0 || maskIndex >= dosLib2Entries.first) return nullptr;

    auto bitmap = DecodeDosSprite(dosLib2, dosLib2Entries, index);
    if (!bitmap) return nullptr;
    const DOSBitmapEntry_t& mask = dosLib2Entries.second[maskIndex];
    const std::vector<bool> front = GetDosLib2MaskFront(maskIndex);
    SDL_Surface* surf = bitmap->GetSurface();
    SDL_LockSurface(surf);
    for (int y = 0; y < std::min<int>(surf->h, mask.height); y++) {
        Uint32* row = reinterpret_cast<Uint32*>(static_cast<Uint8*>(surf->pixels) + y * surf->pitch);
        for (int x = 0; x < std::min<int>(surf->w, mask.width); x++) {
            if (!front[y * mask.width + x]) row[x] &= ~surf->format->Amask;
        }
    }
    SDL_UnlockSurface(surf);
    bitmap->UpdateFromSurface();
    const DOSBitmapEntry_t& entry = dosLib2Entries.second[index];
    bitmap->SetDimensions(entry.width, entry.height);
    Bitmap* raw = bitmap.get();
    dosMaskedCache[{index, maskIndex}] = std::move(bitmap);
    return raw;
}

std::vector<bool> AssetManager::GetDosLib2MaskFront(int maskIndex) {
    if (maskIndex < 0 || maskIndex >= dosLib2Entries.first) return {};
    const DOSBitmapEntry_t& mask = dosLib2Entries.second[maskIndex];
    const std::vector<uint8_t> planes = bp.ReadImageDOS(dosLib2, mask, maskIndex, dosLib2Entries.first);
    const int rowBytes = mask.width / 8;
    std::vector<bool> front(static_cast<size_t>(mask.width * mask.height), false);
    for (int y = 0; y < mask.height; y++) {
        for (int x = 0; x < mask.width; x++) {
            const size_t at = static_cast<size_t>(y * rowBytes + x / 8);
            front[y * mask.width + x] = at < planes.size() && !(planes[at] >> (7 - x % 8) & 1);
        }
    }
    return front;
}

void AssetManager::InitDosAssets() {
    // The stickers are the SE redraws; stock SR1 LIB2 is the fallback without the SE data disk.
    lib2Data_vec = LoadDosDataFile(gameBasePath / "SRSE" / "LIB2", gameBasePath / "srsepc.zip",
                                   "SRSE/LIB2", "SE decals");
    if (lib2Data_vec.empty()) {
        lib2Data_vec = LoadDosDataFile(gameBasePath / "LIB2", gameBasePath / "sr1pc.zip",
                                       "SR1/LIB2", "DOS decals");
    }
    if (lib2Data_vec.empty()) {
        return;
    }

    dosImageEntries = bp.ReadEntriesDOS(lib2Data_vec);
    LOG_INFO("LIB2: parsed %d entries", dosImageEntries.first);

    const int dosDecalIndices[] = {
        DOS_LIB2_SE_DECAL_1, DOS_LIB2_SE_DECAL_2, DOS_LIB2_SE_DECAL_3, DOS_LIB2_SE_DECAL_4,
        DOS_LIB2_SE_DECAL_5, DOS_LIB2_SE_DECAL_6, DOS_LIB2_SE_DECAL_7, DOS_LIB2_SE_DECAL_8
    };

    for (int i = 0; i < 8; i++) {
        int idx = dosDecalIndices[i];
        auto bitmap = DecodeDosSprite(lib2Data_vec, dosImageEntries, idx);
        if (!bitmap) {
            LOG_INFO("LIB2: decal index %d out of range (%d entries), skipping", idx, dosImageEntries.first);
            dosDecalBitmaps.push_back(nullptr);
            continue;
        }
        const DOSBitmapEntry_t& entry = dosImageEntries.second[idx];
        dosDecalBitmaps.push_back(std::move(bitmap));
        LOG_INFO("LIB2: loaded DOS decal %d (%dx%d)", i, entry.width, entry.height);
    }

    LOG_INFO("Loaded %zu DOS decals from LIB2", dosDecalBitmaps.size());
}

void AssetManager::InitCarSets() {
    const std::vector<CarSetDef>& defs = GetCarSetDefs();
    for (size_t i = 0; i < defs.size(); i++) {
        const CarSetDef& def = defs[i];
        if (!CarSetFitsGame(def, game)) continue;   // never mixes backwards
        if (def.zipName.empty()) {
            // Reads a game's own lib.p and data file.
            if (CarSetIsOwnGame(def, game)) carSets[i].enabled = true;
            else LoadGame(def.game);
            continue;
        }

        const fs::path zip = gameBasePath / def.zipName;
        CarSetAssets& set = carSets[i];

        set.libData = LoadDosDataFile(gameBasePath / def.looseDir / fs::path(def.libEntry).filename(),
                                      zip, def.libEntry, def.name.c_str());
        if (set.libData.empty()) {
            continue;
        }

        // Stats, sprite numbers and offsets live in the data file.
        set.carData = LoadDosDataFile(gameBasePath / def.looseDir / fs::path(def.dataEntry).filename(),
                                      zip, def.dataEntry, def.name.c_str());
        if (set.carData.empty()) {
            set.libData.clear();
            continue;
        }

        set.imageEntries = bp.ReadEntriesDOS(set.libData);
        LOG_INFO("Car set '%s': %d sprites, %zu bytes of car data",
                 def.id.c_str(), set.imageEntries.first, set.carData.size());
    }
}

bool AssetManager::HasCarSetData(int carSet) const {
    if (carSet < 0 || carSet >= (int)carSets.size()) return false;
    const CarSetDef& def = GetCarSetDefs()[carSet];
    // Street Rod 2's cars cannot race in Street Rod, so its set is not offered there.
    if (!CarSetFitsGame(def, game)) return false;
    // A set with no files of its own is there exactly when its game is.
    if (def.zipName.empty()) return IsGameLoaded(def.game);
    return !carSets[carSet].libData.empty() && !carSets[carSet].carData.empty();
}

const byte_vector& AssetManager::GetCarSetData(int carSet) const {
    static const byte_vector empty;
    if (carSet < 0 || carSet >= (int)carSets.size()) return empty;
    return carSets[carSet].carData;
}

const std::pair<int, std::vector<DOSBitmapEntry_t>>& AssetManager::GetCarSetImageEntries(int carSet) const {
    static const std::pair<int, std::vector<DOSBitmapEntry_t>> empty;
    if (carSet < 0 || carSet >= (int)carSets.size()) return empty;
    return carSets[carSet].imageEntries;
}

bool AssetManager::IsCarSetEnabled(int carSet) const {
    if (carSet < 0 || carSet >= (int)carSets.size()) return false;
    if (CarSetIsOwnGame(GetCarSetDefs()[carSet], game)) return true;
    return carSets[carSet].enabled && HasCarSetData(carSet) && CarSetUsable(carSet);
}

bool AssetManager::CarSetUsable(int carSet) const {
    const CarSetDef& def = GetCarSetDefs()[carSet];
    return !(SrLibDosSr2() && def.art == CarSetArt::AmigaLibP && def.game == SrGame::SR1 && !HasSr1DosCars());
}

void AssetManager::SetCarSetEnabled(int carSet, bool enabled) {
    if (carSet < 0 || carSet >= (int)carSets.size()) return;
    if (CarSetIsOwnGame(GetCarSetDefs()[carSet], game)) return;
    carSets[carSet].enabled = enabled;
}

Bitmap* AssetManager::GetCarSetSprite(int carSet, int spriteIndex) {
    if (carSet < 0 || carSet >= (int)carSets.size()) return nullptr;
    CarSetAssets& set = carSets[carSet];

    auto cached = set.spriteCache.find(spriteIndex);
    if (cached != set.spriteCache.end()) {
        return cached->second.get();
    }

    auto bitmap = DecodeDosSprite(set.libData, set.imageEntries, spriteIndex);
    if (!bitmap) {
        LOG_INFO("Car set '%s': sprite %d out of range (%d entries)",
                 GetCarSetDefs()[carSet].id.c_str(), spriteIndex, set.imageEntries.first);
        return nullptr;
    }
    const DOSBitmapEntry_t& entry = set.imageEntries.second[spriteIndex];
    bitmap->SetDimensions(entry.width, entry.height);

    Bitmap* raw = bitmap.get();
    set.spriteCache[spriteIndex] = std::move(bitmap);
    return raw;
}

Bitmap* AssetManager::GetCarSetSpriteWithPalette(int carSet, int spriteIndex,
                                                 const std::vector<uint16_t>& carPalette) {
    if (carSet < 0 || carSet >= (int)carSets.size()) return nullptr;
    if (carPalette.empty()) return GetCarSetSprite(carSet, spriteIndex);

    CarSetAssets& set = carSets[carSet];
    AssetPaletteKey cacheKey{spriteIndex, hashPalette(carPalette)};

    auto cached = set.paletteVariantCache.find(cacheKey);
    if (cached != set.paletteVariantCache.end()) {
        return cached->second.get();
    }

    auto bitmap = DecodeDosSprite(set.libData, set.imageEntries, spriteIndex, &carPalette);
    if (!bitmap) {
        LOG_INFO("Car set '%s': sprite %d out of range (%d entries)",
                 GetCarSetDefs()[carSet].id.c_str(), spriteIndex, set.imageEntries.first);
        return nullptr;
    }
    const DOSBitmapEntry_t& entry = set.imageEntries.second[spriteIndex];
    bitmap->SetDimensions(entry.width, entry.height);

    Bitmap* raw = bitmap.get();
    set.paletteVariantCache[cacheKey] = std::move(bitmap);
    return raw;
}

Bitmap* AssetManager::GetDosDecal(int index) {
    if (index < 0 || index >= (int)dosDecalBitmaps.size()) return nullptr;
    return dosDecalBitmaps[index].get();
}

bool AssetManager::HasDosDecals() const {
    return !dosDecalBitmaps.empty();
}

std::vector<AssetManager::GameSearchPath> AssetManager::GameSearchPaths() {
    std::vector<GameSearchPath> out = {
        { fs::current_path(),               "current directory" },
        { fs::current_path() / "..",        "parent directory" },
        { fs::current_path() / ".." / "..", "grandparent directory" },
    };

    // Launched from Finder the working directory differs; three levels up is the folder holding RodLegacy.app.
    if (char* base = SDL_GetBasePath()) {
        const fs::path dir = fs::u8path(base);
        SDL_free(base);
        out.push_back({ dir.lexically_normal(),                        "executable directory" });
        out.push_back({ (dir / "..").lexically_normal(),               "executable parent" });
        out.push_back({ (dir / ".." / "..").lexically_normal(),        "executable grandparent" });
        out.push_back({ (dir / ".." / ".." / "..").lexically_normal(), "beside the app bundle" });
    }

    if (const char* envPath = getenv("STREETROD_DATA")) {
        out.push_back({ fs::path(envPath), "STREETROD_DATA env var" });
    }
    return out;
}

fs::path AssetManager::FindGameDirectory() {
    fs::path savedPath = LoadSavedGamePath();
    if (!savedPath.empty() && ValidateGamePath(savedPath)) {
        LOG_INFO("Game data: %s (saved config)", savedPath.string().c_str());
        return savedPath;
    }

    const std::vector<GameSearchPath> searchPaths = GameSearchPaths();

    for (const auto& entry : searchPaths) {
        if (ValidateGamePath(entry.path)) {
            LOG_INFO("Game data: %s (found via %s)", entry.path.string().c_str(), entry.source);
            SaveGamePath(entry.path);
            return entry.path;
        }
    }

    LOG_WARN("No valid game directory found in search paths:");
    for (const auto& entry : searchPaths) {
        LOG_WARN("  checked %s: %s", entry.source, entry.path.string().c_str());
    }

    throw AssetLoadError("Could not find game data directory. Please set STREETROD_DATA environment variable.");
}

bool AssetManager::GameAvailable(const fs::path& path, SrGame which) {
    const SrGameFiles& gf = SrGameGetFiles(which);
    const char* disk1 = SrLibArchiveNames[gf.disk1];
    const char* disk2 = SrLibArchiveNames[gf.disk2];
    if (fs::exists(path / disk1) && fs::exists(path / disk2)) {
        return true;
    }
    // Accept the game's zip containing both disks
    const fs::path zip = path / gf.zipName;
    return fs::exists(zip) && ZipContainsAll(zip, {disk1, disk2});
}

bool AssetManager::DosAvailable(const fs::path& path, SrGame which) {
    if (!GameAvailable(path, which)) return false;
    const bool sr2 = which == SrGame::SR2;
    const char* data = sr2 ? "SR2_DATA" : "HOT_DATA";
    std::vector<std::string> zipEntries;
    for (const char* name : {"LIB1", "LIB2", data, sr2 ? "LIB3" : nullptr}) {
        if (!name) continue;
        const fs::path file = path / name;
        if (fs::exists(file)) {
            std::error_code ec;
            if (!fs::is_regular_file(file, ec) || fs::file_size(file, ec) == 0 || ec) return false;
        } else {
            zipEntries.push_back(std::string(sr2 ? "" : "SR1/") + name);
        }
    }
    if (zipEntries.empty()) return true;
    const fs::path zip = path / (sr2 ? "sr2pc.zip" : "sr1pc.zip");
    return fs::exists(zip) && ZipContainsAll(zip, zipEntries);
}

bool AssetManager::ValidateGamePath(const fs::path& path) {
    // Either game is playable on its own, so one of them is enough.
    for (SrGame g : {SrGame::SR1, SrGame::SR2}) {
        if (GameAvailable(path, g)) return true;
    }
    LOG_WARN("ValidateGamePath: no valid game files in %s", path.string().c_str());
    return false;
}

void AssetManager::SetCustomPath(const std::string& customPath) {
    fs::path path = fs::path(customPath);

    if (!ValidateGamePath(path)) {
        throw AssetLoadError("Selected folder does not contain required game files");
    }

    gameBasePath = path;

    LOG_INFO("Using game directory: %s", gameBasePath.string().c_str());

    InitFonts();
    std::string error;
    if (!LoadGame(game, &error)) throw AssetLoadError(error);
    LoadAmigaFontFromExe();
    InitStockPalettes();
}

fs::path AssetManager::ResolvePath(fs::path relativePath) {
    fs::path fullPath = dataPath / relativePath;
    if (!fs::exists(fullPath)) {
        throw AssetLoadError("Required game file not found: " + fullPath.string());
    }
    return fullPath;
}

fs::path AssetManager::GetPrefDir() {
    if (char* base = SDL_GetBasePath()) {
        const fs::path dir = fs::u8path(base);
        SDL_free(base);
        if (fs::exists(dir / "portable.txt")) return dir;
    }
    char* p = SDL_GetPrefPath("grovdata","rodlegacy");
    if (!p) return {};
    fs::path result = fs::u8path(p);
    SDL_free(p);
    return result;
}

static fs::path GetConfigPath() {
    fs::path dir = AssetManager::GetPrefDir();
    if (dir.empty()) return {};
    return dir / "config.txt";
}

static std::map<std::string, std::string> ReadConfigFile() {
    std::map<std::string, std::string> kv;
    fs::path p = GetConfigPath();
    if (p.empty() || !fs::exists(p)) return kv;
    std::ifstream f(p);
    std::string line;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return kv;
}

static void WriteConfigFile(const std::map<std::string, std::string>& kv) {
    fs::path p = GetConfigPath();
    if (p.empty()) return;
    std::ofstream f(p, std::ios::out | std::ios::trunc);
    for (const auto& pair : kv)
        f << pair.first << "=" << pair.second << "\n";
    LOG_INFO("Config saved to %s", p.string().c_str());
}

fs::path AssetManager::LoadSavedGamePath() {
    auto kv = ReadConfigFile();
    auto it = kv.find("game_path");
    if (it == kv.end()) return {};
    fs::path path(it->second);
    if (fs::exists(path)) return path;
    return {};
}

fs::path AssetManager::GetSavesDir() {
    fs::path dir = GetPrefDir();
    if (dir.empty()) return {};
    return dir / "saves";
}

std::string AssetManager::ReadSetting(const std::string& key) {
    auto kv = ReadConfigFile();
    auto it = kv.find(key);
    return it == kv.end() ? std::string() : it->second;
}

void AssetManager::WriteSetting(const std::string& key, const std::string& value) {
    auto kv = ReadConfigFile();
    kv[key] = value;
    WriteConfigFile(kv);
}

void AssetManager::SaveGamePath(const fs::path& path) {
    auto kv = ReadConfigFile();
    kv["game_path"] = path.string();
    WriteConfigFile(kv);
}

// Audio sources are per version: SR1 DOS defaults to the PC speaker, SR2 DOS to AdLib.
static std::string AudioKey(SrGame game, bool dos, const char* key) {
    return std::string(SrGameSaveKey(game)) + (dos ? "_dos." : "_amiga.") + key;
}

static AudioManager::MusicSource DefaultMusicSource(AudioManager* am, SrGame game, bool dos) {
    if (dos && game == SrGame::SR2 && am->HasAdlibMusic()) return AudioManager::MusicSource::ADLIB;
    if (dos && am->HasPCSpeaker()) return AudioManager::MusicSource::DOS;
    if (am->HasAmigaMusic()) return AudioManager::MusicSource::AMIGA;
    if (am->HasPCSpeaker())  return AudioManager::MusicSource::DOS;
    if (am->HasAdlibMusic()) return AudioManager::MusicSource::ADLIB;
    if (am->HasC64Music())   return AudioManager::MusicSource::C64;
    return AudioManager::MusicSource::NONE;
}

static AudioManager::MusicSource ParseMusicSource(const std::string& s, AudioManager* am, SrGame game, bool dos) {
    if (s == "amiga" && am->HasAmigaMusic()) return AudioManager::MusicSource::AMIGA;
    if (s == "dos"   && am->HasPCSpeaker())  return AudioManager::MusicSource::DOS;
    if (s == "adlib" && am->HasAdlibMusic()) return AudioManager::MusicSource::ADLIB;
    if (s == "c64"   && am->HasC64Music())   return AudioManager::MusicSource::C64;
    return DefaultMusicSource(am, game, dos);
}

// config.txt's `engine_source`: "amiga" for Street Rod's looped sample, "adlib"
// for Street Rod 2's DOS OPL engine, "pcspeaker" for Street Rod's DOS speaker note. Anything else keeps the Amiga one.
static AudioManager::EngineSource ParseEngineSource(const std::string& s) {
    if (s == "adlib") return AudioManager::EngineSource::ADLIB;
    if (s == "pcspeaker") return AudioManager::EngineSource::PCSPEAKER;
    if (s == "c64") return AudioManager::EngineSource::C64;
    return AudioManager::EngineSource::AMIGA;
}

static AudioManager::SfxSource ParseSfxSource(const std::string& s) {
    if (s == "pcspeaker") return AudioManager::SfxSource::PCSPEAKER;
    if (s == "adlib") return AudioManager::SfxSource::ADLIB;
    if (s == "c64") return AudioManager::SfxSource::C64;
    return AudioManager::SfxSource::AMIGA;
}

// Effects and engine default to the version's own device.
static std::string DefaultDeviceName(AudioManager* am, SrGame game, bool dos) {
    if (!dos) return "amiga";
    return game == SrGame::SR2 && am->HasAdlibSfx() ? "adlib" : "pcspeaker";
}

static void ApplyAudioSources(AudioManager* am, const std::map<std::string, std::string>& kv, SrGame game,
                              bool dos, bool skipIntro) {
    auto get = [&](const char* key) {
        auto it = kv.find(AudioKey(game, dos, key));
        return it != kv.end() ? it->second : std::string();
    };
    const std::string device = DefaultDeviceName(am, game, dos);
    const std::string engine = get("engine_source");
    const std::string sfx = get("sfx_source");
    am->SetMusicSource(ParseMusicSource(get("music_source"), am, game, dos), skipIntro);
    am->SetEngineSource(ParseEngineSource(engine.empty() ? device : engine));
    am->SetSfxSource(ParseSfxSource(sfx.empty() ? device : sfx));
}

static std::string EngineSourceName(AudioManager::EngineSource src) {
    switch (src) {
        case AudioManager::EngineSource::ADLIB:     return "adlib";
        case AudioManager::EngineSource::PCSPEAKER: return "pcspeaker";
        case AudioManager::EngineSource::C64:       return "c64";
        default:                                    return "amiga";
    }
}

static std::string MusicSourceName(AudioManager::MusicSource src) {
    switch (src) {
        case AudioManager::MusicSource::AMIGA: return "amiga";
        case AudioManager::MusicSource::DOS:   return "dos";
        case AudioManager::MusicSource::ADLIB: return "adlib";
        case AudioManager::MusicSource::C64:   return "c64";
        default:                               return "none";
    }
}

void AssetManager::LoadSettings() {
    auto kv = ReadConfigFile();
    if (kv.empty()) {
        // The intro starts the music itself, partway in.
        if (audioManager) ApplyAudioSources(audioManager, kv, game, dos, skipIntro);
        return;
    }
    try {
        auto zoneOverlaysIt = kv.find("debug_show_zone_overlays");
        if (zoneOverlaysIt != kv.end()) debugShowZoneOverlays = std::stoi(zoneOverlaysIt->second) != 0;

        auto hillOcclusionIt = kv.find("hill_occlusion");
        if (hillOcclusionIt != kv.end()) hillOcclusion = std::stoi(hillOcclusionIt->second) != 0;

        auto skipIntroIt = kv.find("skip_intro");
        if (skipIntroIt != kv.end()) skipIntro = std::stoi(skipIntroIt->second) != 0;

        auto extraAnimationsIt = kv.find("extra_animations");
        if (extraAnimationsIt != kv.end()) extraAnimations = std::stoi(extraAnimationsIt->second) != 0;

        auto betterClickboxesIt = kv.find("better_clickboxes");
        if (betterClickboxesIt != kv.end()) betterClickboxes = std::stoi(betterClickboxesIt->second) != 0;

        auto analogSteeringIt = kv.find("analog_steering");
        if (analogSteeringIt != kv.end()) analogSteering = std::stoi(analogSteeringIt->second) != 0;

        auto uncapIt = kv.find("uncap_top_speed");
        if (uncapIt != kv.end()) uncapTopSpeed = std::stoi(uncapIt->second) != 0;
        // race_sim holds its own copy.
        srrace::SetUncapTopSpeed(uncapTopSpeed);

        auto sr2FixIt = kv.find("sr2_fix_bugs");
        if (sr2FixIt != kv.end()) sr2FixBugs = std::stoi(sr2FixIt->second) != 0;
        srrace::SetSr2BugFixes(sr2FixBugs);

        auto smoothIt = kv.find("smooth_racing");
        if (smoothIt != kv.end()) smoothRacing = std::stoi(smoothIt->second) != 0;

        auto recordScaleIt = kv.find("record_scale");
        if (recordScaleIt != kv.end()) recordScale = std::clamp(std::stoi(recordScaleIt->second), 1, 4);

        auto speedIt = kv.find("race_speed");
        if (speedIt != kv.end()) srrace::SetSimHz(std::stoi(speedIt->second));

        // Stored by id, so reordering the registry cannot flip what is enabled.
        const std::vector<CarSetDef>& defs = GetCarSetDefs();
        // The played game's own set is not optional, so it has no key.
        for (size_t i = 0; i < defs.size() && i < carSets.size(); i++) {
            if (CarSetIsOwnGame(defs[i], game)) continue;
            auto it = kv.find("car_set_" + defs[i].id);
            if (it != kv.end()) carSets[i].enabled = std::stoi(it->second) != 0;
        }

        if (audioManager) {
            auto it = kv.find("sfx_volume");
            if (it != kv.end()) audioManager->SetSfxVolume(std::stoi(it->second));
            it = kv.find("music_volume");
            if (it != kv.end()) audioManager->SetMusicVolume(std::stoi(it->second));
            it = kv.find("music_muted");
            if (it != kv.end()) audioManager->SetMusicMuted(std::stoi(it->second) != 0);
            ApplyAudioSources(audioManager, kv, game, dos, skipIntro);
        }
    } catch (...) {}
}

int AssetManager::GetRaceSpeed() const {
    return srrace::SimHz();
}

void AssetManager::SetRaceSpeed(int hz) {
    srrace::SetSimHz(hz);
}

void AssetManager::SaveSettings() {
    auto kv = ReadConfigFile();
    const std::vector<CarSetDef>& carSetDefs = GetCarSetDefs();
    for (size_t i = 0; i < carSetDefs.size() && i < carSets.size(); i++) {
        if (CarSetIsOwnGame(carSetDefs[i], game)) continue;
        kv["car_set_" + carSetDefs[i].id] = carSets[i].enabled ? "1" : "0";
    }
    if (audioManager) {
        kv["sfx_volume"]    = std::to_string(audioManager->GetSfxVolume());
        kv["music_volume"]  = std::to_string(audioManager->GetMusicVolume());
        kv["music_muted"]   = audioManager->IsMusicMuted() ? "1" : "0";
        for (const char* old : {"music_source", "engine_source", "sfx_source"}) kv.erase(old);
        kv[AudioKey(game, dos, "music_source")]  = MusicSourceName(audioManager->GetMusicSource());
        kv[AudioKey(game, dos, "engine_source")] = EngineSourceName(audioManager->GetEngineSource());
        kv[AudioKey(game, dos, "sfx_source")]    = audioManager->GetSfxSource() == AudioManager::SfxSource::PCSPEAKER ? "pcspeaker"
                            : audioManager->GetSfxSource() == AudioManager::SfxSource::ADLIB   ? "adlib"
                            : audioManager->GetSfxSource() == AudioManager::SfxSource::C64     ? "c64"
                                                                                                : "amiga";
    }
    kv["debug_show_zone_overlays"] = debugShowZoneOverlays ? "1" : "0";
    kv["hill_occlusion"] = hillOcclusion ? "1" : "0";
    kv["extra_animations"] = extraAnimations ? "1" : "0";
    kv["better_clickboxes"] = betterClickboxes ? "1" : "0";
    kv["skip_intro"] = skipIntro ? "1" : "0";
    kv["analog_steering"] = analogSteering ? "1" : "0";
    kv["uncap_top_speed"] = uncapTopSpeed ? "1" : "0";
    kv["sr2_fix_bugs"] = sr2FixBugs ? "1" : "0";
    kv["smooth_racing"] = smoothRacing ? "1" : "0";
    kv["race_speed"] = std::to_string(srrace::SimHz());
    WriteConfigFile(kv);
}
