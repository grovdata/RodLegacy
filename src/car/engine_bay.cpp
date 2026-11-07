#include "core/state.h"
#include "car/engine_bay.h"
#include <cstdlib>
#include "car/engine_bay_layout.h"
#include "gfx/animated_bitmap.h"
#include "car/sr2_engine_bay_layout.h"

const int buttonWidth = 39;
const int buttonHeight = 9;

BayParts BayPartsOf(const Car& car) {
    BayParts p;
    p.engine = car.GetEngineType();
    p.manifold = car.GetManifoldType();
    for (int i = 0; i < kMaxCarburetors; i++) p.carbs[i] = car.GetCarburetor(i).partType.carburetorType;
    return p;
}

static BayLayout LayoutFor(AssetManager& assets, const BayParts& parts) {
    return ComputeBayLayout(parts, [&assets](AmigaLibAsset a) {
        Bitmap* bmp = assets.GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, a});
        return bmp ? bmp->GetNaturalSize() : SDL_Rect{0, 0, 0, 0};
    });
}

namespace {
// At the art's own size: scaling wrecks the 1-bit lettering.
SDL_Rect SidebarRect(Bitmap* sidebar) {
    const int x = 225;
    if (!sidebar) return {x, 0, 71, 190};
    const SDL_Rect natural = sidebar->GetNaturalSize();
    return {x, 0, natural.w, natural.h};
}
}

EngineBay::EngineBay(int tuneLevel, State& state, ButtonCallback buttonCallback, ZoneHoverCallback zoneHoverCallback,
                      ZoneClickCallback zoneClickCallback, std::function<BayParts()> partsSource)
    : state(&state), currentState(ENGINE_BAY_OVERVIEW), partsSource(std::move(partsSource)) {

    this->tuneLevel = tuneLevel;
    this->engineSpeed = tuneLevel;
    
    SDL_Rect engineBayRect = {24, 0, 200, 189};
    SDL_Rect engineBayFillRect = {28, 4, 193, 181};
    SDL_Rect sidebarRect = {225, 1, 71, 189};
    SDL_Rect gapRect = {223, 0, 2, 187};

    SDL_Rect tuneRect = {243, 31, buttonWidth, buttonHeight};
    SDL_Rect partsRect = {243, 90, buttonWidth, buttonHeight};
    SDL_Rect doneRect = {243, 150, buttonWidth, buttonHeight};
    SDL_Rect doneRectTune = partsRect;

    SDL_Rect engineBackdropRect = {34,31,168,152};
    SDL_Rect retardRect = {98, 9, 10, 11};
    SDL_Rect advanceRect = {143, 9, 10, 11};

    const bool dos = SrLibDosSr1();
    if (dos) {
        // DOS: the bay picture with its tool bar under it.
        engineBayRect = {0x60, 9, 200, 175};
        engineBayFillRect = engineBayRect;
        tuneRect = {111, 158, 40, 12};
        partsRect = {176, 158, 40, 12};
        doneRect = {242, 158, 40, 12};
        retardRect = {202, 58, 14, 20};
        advanceRect = {202, 89, 14, 20};
        doneRectTune = {177, 158, 40, 12};
    }
    SDL_Rect tuningGadgetRect = {98, 9, 56, 11};
    // From the original's blit records; by-eye values did not line up.
    SDL_Rect beltAnimationRect = {65, 37, 86, 53};
    SDL_Rect leftPistonRect = {53, 68, 42, 55};
    SDL_Rect rightPistonRect = {134, 68, 41, 54};
    SDL_Rect crankRect = {79, 122, 71, 33};
    SDL_Rect flywheelRect = {148, 122, 43, 34};
    SDL_Rect camRect = {95, 109, 39, 14};
    SDL_Rect tuneKnobRect = {124, 22, 16, 10};


    Zone tuneZone("tune", "Tune", tuneRect);
    Zone partsZone("parts", "Parts", partsRect);
    Zone doneZone("done", "Done", doneRect);
    Zone retardZone("retard", "Retard", retardRect);
    Zone advanceZone("advance", "Advance", advanceRect);
    Zone doneTuneZone("done_tune", "Done", partsRect);

    auto& assets = state.GetAssets();
    // With no car yet, placeholder parts until RefreshPartsForCurrentCar.
    Car* currentCar = state.GetCurrentCar();
    const BayLayout lay = Layout();
    auto art = [&assets](const BayArt& a) {
        return assets.GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, a.asset});
    };
    Bitmap* engineBmp = art(lay.parts[0]);
    Bitmap* manifoldBmp = art(lay.parts[1]);
    Bitmap* wireBmp = art(lay.wire[0]);

    SDL_Rect engineBodyRect = lay.parts[0].rect;
    SDL_Rect manifoldBodyRect = lay.parts[1].rect;
    SDL_Rect wireRect = lay.wire[0].rect;
    const SDL_Point* screwAnchor = lay.screws;
    const int carbMounts = currentCar ? currentCar->GetCarburetorSlots() : 1;

    // Click to open the picker once a slot is unscrewed; also the only way back in after "Forget it".
    Zone enginePartZone("part_0", "Engine", engineBodyRect);
    Zone manifoldPartZone("part_1", "Manifold", manifoldBodyRect);

    Zone wireZone("wire_0", "Wire", wireRect);

    // Hit-testing takes the first containing zone, so the smallest go first.
    std::vector<Zone> engineDialogZones = {tuneZone, partsZone, doneZone};
    for (int i = 0; i < kEngineBayScrewCount; i++) {
        engineDialogZones.emplace_back("screw_" + std::to_string(i), "Screw",
                                       EngineBayScrewZone(screwAnchor[i]));
    }
    engineDialogZones.push_back(wireZone);
    // RefreshPartsForCurrentCar disables the mounts this manifold lacks.
    for (int i = 0; i < kMaxCarburetors; i++) {
        engineDialogZones.emplace_back("part_" + std::to_string(2 + i), "Carburetor", lay.parts[2 + i].rect,
                                       i < carbMounts);
    }
    engineDialogZones.push_back(manifoldPartZone);
    engineDialogZones.push_back(enginePartZone);
    std::vector<Zone> tuneDialogZones = {retardZone, advanceZone, doneTuneZone};

    // DOS has its tool bar in LIB2 222.
    Bitmap* buttonBitmap = dos ? nullptr : state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_WINDOWBUTTONS});
    Bitmap* buttonBitmapDone = dos ? nullptr : state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_WINDOWBUTTONS_DONE});
    
    std::vector<ButtonConfig> overviewButtons = {
        {
            .bounds = tuneRect,
            .text = "Tune",
            .onClick = nullptr,
            .defaultChoice = true,
            .index = 0,
            .textColor = ButtonDefaultTextColor,
            .fillColor = ButtonDefaultFillColor,
            .borderColor = ButtonDefaultBorderColor,
            .invisible = true,
            .bitmapConfig = {buttonBitmap, {18, 31, buttonWidth, buttonHeight}}
        },
        {
            .bounds = partsRect,
            .text = "Parts",
            .onClick = nullptr,
            .defaultChoice = false,
            .index = 1,
            .textColor = ButtonDefaultTextColor,
            .fillColor = ButtonDefaultFillColor,
            .borderColor = ButtonDefaultBorderColor,
            .invisible = true,
            .bitmapConfig = {buttonBitmap, {18, 90, buttonWidth, buttonHeight}}
        },
        {
            .bounds = doneRect,
            .text = "Done",
            .onClick = nullptr,
            .defaultChoice = false,
            .index = 2,
            .textColor = ButtonDefaultTextColor,
            .fillColor = ButtonDefaultFillColor,
            .borderColor = ButtonDefaultBorderColor,
            .invisible = true,
            .bitmapConfig = {buttonBitmap, {18, 150, buttonWidth, buttonHeight}},
            .cancelChoice = true
        }
    };

    std::vector<ButtonConfig> tuningButtons;
    tuningButtons = {
        {
            .bounds = retardRect,
            .text = "Retard",
            .onClick = nullptr,
            .defaultChoice = false,
            .index = 0,
            .textColor = ButtonDefaultTextColor,
            .fillColor = ButtonDefaultFillColor,
            .borderColor = ButtonDefaultBorderColor,
            .invisible = true,
            .bitmapConfig = {buttonBitmapDone, {98, 9, 10, 11}}
        },
        {
            .bounds = advanceRect,
            .text = "Advance",
            .onClick = nullptr,
            .defaultChoice = false,
            .index = 1,
            .textColor = ButtonDefaultTextColor,
            .fillColor = ButtonDefaultFillColor,
            .borderColor = ButtonDefaultBorderColor,
            .invisible = true,
            .bitmapConfig = {buttonBitmapDone, {143, 9, 10, 11}}
        },
        {
            .bounds = doneRectTune,
            .text = "Done",
            .onClick = nullptr,
            .defaultChoice = true,
            .index = 2,
            .textColor = ButtonDefaultTextColor,
            .fillColor = ButtonDefaultFillColor,
            .borderColor = ButtonDefaultBorderColor,
            .invisible = true,
            .bitmapConfig = {buttonBitmapDone, {18, 150, buttonWidth, buttonHeight}},
            .cancelChoice = true
        }
    };

    LOG_INFO("Tuning buttons created:");
    for (size_t i = 0; i < tuningButtons.size(); i++) {
        LOG_INFO("  Button %zu: %s (index: %d)", i, tuningButtons[i].text.c_str(), tuningButtons[i].index);
    }

    auto buttonCallbackWrapper = [buttonCallback](const int buttonIndex) {
        LOG_INFO("=== OVERVIEW BUTTON CALLBACK ===");
        LOG_INFO("Overview button index: %d", buttonIndex);
        if (buttonIndex == 0) { // Tune button - handled by caller
            LOG_INFO("Tune button pressed in overview");
        }
        if (buttonCallback) {
            LOG_INFO("Calling original buttonCallback from overview");
            buttonCallback(buttonIndex);
        }
        LOG_INFO("=== END OVERVIEW BUTTON CALLBACK ===");
    };
    
    auto tuningButtonCallbackWrapper = [this, buttonCallback](const int buttonIndex) {
        LOG_INFO("=== TUNING BUTTON CALLBACK ===");
        LOG_INFO("tunelevel %d, buttonIndex: %d", this->tuneLevel, buttonIndex);
        if (buttonIndex == 0) { // Retard button
            LOG_INFO("Retard button pressed - decreasing tune level");
            SetKnobPosition(this->tuneLevel - 1);
        } else if (buttonIndex == 1) { // Advance button
            LOG_INFO("Advance button pressed - increasing tune level");
            SetKnobPosition(this->tuneLevel + 1);
        } else if (buttonIndex == 2) { // Done button
            LOG_INFO("Done button pressed - switching back to overview");
            SwitchToState(ENGINE_BAY_OVERVIEW);
            LOG_INFO("Current state after switch: %d", this->currentState);
            if (buttonCallback) {
                buttonCallback(99); // Special index to just update dialog without state change
            }
        } else {
            LOG_INFO("Unknown button index: %d", buttonIndex);
            if (buttonCallback) {
                buttonCallback(buttonIndex);
            }
        }
        LOG_INFO("=== END TUNING BUTTON CALLBACK ===");
    };
    
    auto zoneHoverWrapper = zoneHoverCallback ? zoneHoverCallback : [](Zone& zone) {
        LOG_INFO("Engine Bay Zone Hover: %s (Zone ID: %s)", zone.GetText().c_str(), zone.GetId().c_str());
    };

    DialogConfig overviewConfig;
    overviewConfig.bounds = engineBayRect;
    overviewConfig.backgroundColor = {0, 0, 0, 255};
    overviewConfig.borderColor = {0, 0, 0, 0};
    overviewConfig.zones = engineDialogZones;
    if (dos) {
        // The pictures carry the labels.
        for (auto& b : overviewButtons) b.bitmapConfig = {};
        for (auto& b : tuningButtons) b.bitmapConfig = {};
    }
    overviewConfig.buttons = overviewButtons;
    overviewConfig.contentAreas = dos ? std::vector<SDL_Rect>{engineBayFillRect}
                                      : std::vector<SDL_Rect>{engineBayFillRect, sidebarRect, gapRect};
    overviewConfig.font = state.GetAssets().GetMainFont();
    overviewConfig.onButtonPressed = buttonCallbackWrapper;
    overviewConfig.onZoneHover = zoneHoverWrapper;
    overviewConfig.onZoneClick = zoneClickCallback;

    overviewConfig.bitmaps["background"] = {
        state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_WINDOWFRAME}),
        engineBayRect, 0
    };
    // At its own size (72x189); squeezing it jagged the labels.
    overviewConfig.bitmaps["button_sidebar"] = {
        buttonBitmap, SidebarRect(buttonBitmap), 1
    };
    if (dos) {
        overviewConfig.bitmaps["background"] = {assets.GetDosLib2Sprite(69), EngineBayBounds(), 0};
        overviewConfig.bitmaps["button_sidebar"] = {assets.GetDosLib2Sprite(222), {0x60, 0x94, 200, 36}, 1};
    }
    overviewConfig.bitmaps["engine_body"] = {engineBmp, engineBodyRect, 2};
    overviewConfig.bitmaps["manifold_body"] = {manifoldBmp, manifoldBodyRect, 2};
    for (int i = 0; i < kMaxCarburetors; i++) {
        carbBitmap[i] = std::make_unique<Bitmap>(*art(lay.parts[2 + i]));
        carbBitmap[i]->SetVisible(currentCar && currentCar->HasCarburetor(i));
        overviewConfig.bitmaps["carb_body_" + std::to_string(i)] = {carbBitmap[i].get(), lay.parts[2 + i].rect, 4};
    }
    // Toggled between ENGINE_WIRE_ATTACHED/ENGINE_WIRE_DETACHED.
    overviewConfig.bitmaps["engine_wire"] = {wireBmp, wireRect, 3};

    // Independent copies, so hiding one screw can't affect the others.
    Bitmap* boltSrc = assets.GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_BOLT});
    for (int i = 0; i < kEngineBayScrewCount; i++) {
        screwBitmap[i] = std::make_unique<Bitmap>(*boltSrc);
        screwBitmap[i]->SetVisible(i < 3 || (currentCar && currentCar->HasCarburetor(EngineBayScrewCarb(i)) &&
                                             EngineBayScrewExists(i)));
        SDL_Rect natural = screwBitmap[i]->GetNaturalSize();
        screwNaturalSize[i] = {natural.w, natural.h};
        SDL_Rect frameCrop = {0, 0, natural.w, SrLibDosSr1() ? natural.h : natural.h / 3};  // state 0 = seated
        overviewConfig.bitmaps["screw_" + std::to_string(i)] = {
            screwBitmap[i].get(),
            {screwAnchor[i].x, screwAnchor[i].y - frameCrop.h, frameCrop.w, frameCrop.h},
            5, frameCrop
        };
    }

    engineDialog = new Dialog(overviewConfig);

    DialogConfig tuningConfig = overviewConfig;
    
    tuningConfig.buttons = tuningButtons;
    tuningConfig.zones = tuneDialogZones;
    tuningConfig.onButtonPressed = tuningButtonCallbackWrapper;
    
    tuningConfig.bitmaps.clear();
    if (dos) {
        // The timing light strobes; its mark is a cell of the same picture.
        tuningConfig.bitmaps["background"] = {assets.GetDosLib2Sprite(71), {0x60, 9, 200, 175}, 0};
        Bitmap* light = assets.GetDosLib2Sprite(75);
        AnimatedBitmap* strobe = new AnimatedBitmap(light, {160, 52, 16, 94});
        strobe->SetAnimationFrames({{0, 0, 16, 94}, {16, 0, 16, 94}, {32, 0, 16, 94}});
        strobe->SetSpeed(4 / 72.8f);
        strobe->Play();
        tuningConfig.bitmaps["dos_strobe"] = {strobe, {160, 52, 16, 94}, 5};
        tuningConfig.bitmaps["tune_knob"] = {light, {176, 75, 8, 11}, 6, {48, 0, 8, 11}};
        tuneDialog = new Dialog(tuningConfig);
        InitPartsDialog();
        SetKnobPosition(tuneLevel);
        return;
    }
    tuningConfig.bitmaps["background"] = {
        state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_WINDOWFRAME}),
        engineBayRect, 0
    };
    // Same 1:1 rule.
    tuningConfig.bitmaps["button_sidebar_done"] = {
        buttonBitmapDone, SidebarRect(buttonBitmapDone), 1
    };
    tuningConfig.bitmaps["tuning_gadget"] = {
        state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP,ENGINE_TUNE_GADGET}),
        tuningGadgetRect, 3
    };

    // Above the window frame, below everything that animates.
    tuningConfig.bitmaps["engine_backdrop"] = {
        state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP,ENGINE_TUNING_SCREEN}),
        engineBackdropRect, 2
    };

    Bitmap* engineTuneAnimationBelt = state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_BELT_ANIMATION});
    AnimatedBitmap* engineTuneAnimation = new AnimatedBitmap(engineTuneAnimationBelt, beltAnimationRect);
    engineTuneAnimation->SetAnimationFromInfo(GetSpriteAnimationInfo(ENGINE_BELT_ANIMATION));
    engineTuneAnimation->Play();

    tuningConfig.bitmaps["engine_tune_animation"] = {
        engineTuneAnimation,
        beltAnimationRect,
        5
    };

    Bitmap* leftPiston = state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_PISTON_LEFT_ANIMATION});
    AnimatedBitmap *leftPistonAnimation = new AnimatedBitmap(leftPiston, leftPistonRect);
    leftPistonAnimation->SetAnimationFromInfo(GetSpriteAnimationInfo(ENGINE_PISTON_LEFT_ANIMATION));
    leftPistonAnimation->Play();

    tuningConfig.bitmaps["left_piston_animation"] = {
        leftPistonAnimation,
        leftPistonRect,
        5
    };

    Bitmap* rightPiston = state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_PISTON_RIGHT_ANIMATION});
    AnimatedBitmap *rightPistonAnimation = new AnimatedBitmap(rightPiston, rightPistonRect);
    rightPistonAnimation->SetAnimationFromInfo(GetSpriteAnimationInfo(ENGINE_PISTON_RIGHT_ANIMATION));
    rightPistonAnimation->Play();

    tuningConfig.bitmaps["right_piston_animation"] = {
        rightPistonAnimation,
        rightPistonRect,
        5
    };

    Bitmap* crank = state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_CRANK_ANIMATION});
    AnimatedBitmap *crankAnimation = new AnimatedBitmap(crank, crankRect);
    crankAnimation->SetAnimationFromInfo(GetSpriteAnimationInfo(ENGINE_CRANK_ANIMATION));
    crankAnimation->Play();

    tuningConfig.bitmaps["crank_animation"] = {
        crankAnimation,
        crankRect,
        5
    };

    Bitmap* flywheel = state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_FLYWHEEL_ANIMATION});
    AnimatedBitmap *flywheelAnimation = new AnimatedBitmap(flywheel, flywheelRect);
    flywheelAnimation->SetAnimationFromInfo(GetSpriteAnimationInfo(ENGINE_FLYWHEEL_ANIMATION));
    flywheelAnimation->Play();

    tuningConfig.bitmaps["flywheel_animation"] = {
        flywheelAnimation,
        flywheelRect,
        5
    };

    Bitmap* camshaft = state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_CAM_ANIMATION});
    AnimatedBitmap *camshaftAnimation = new AnimatedBitmap(camshaft, camRect);
    camshaftAnimation->SetAnimationFromInfo(GetSpriteAnimationInfo(ENGINE_CAM_ANIMATION));
    camshaftAnimation->Play();

    tuningConfig.bitmaps["cam_animation"] = {
        camshaftAnimation,
        camRect,
        5
    };

    Bitmap* tuneKnob = state.GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, ENGINE_TUNE_INDICATOR});
    tuningConfig.bitmaps["tune_knob"] = {
        tuneKnob,
        tuneKnobRect,
        5
    };


    tuneDialog = new Dialog(tuningConfig);
    
    InitPartsDialog();
    
    SetKnobPosition(tuneLevel);
}

EngineBay::~EngineBay() {
    // The dialogs are owned by the Garage. Stop the drone or it outlives the screen.
    UpdateBayDrone(false);
}

// Play the ignition once, then hold the ordinary engine loop as the idle.
void EngineBay::UpdateBayDrone(bool wanted) {
    AudioManager* audio = state ? state->GetAssets().GetAudioManager() : nullptr;
    if (!audio) {
        return;
    }
    // Only the tuning window runs the drone; the level also moves from the parts view.
    if (!wanted || currentState != ENGINE_BAY_TUNING) {
        if (bayDronePlaying) {
            audio->StopEngineBayDrone();
            bayDronePlaying = false;
        }
        return;
    }
    const int off = tuneLevel - kPerfectTuneLevel;
    if (bayDronePlaying) {
        audio->SetEngineBayTune(off);
    } else {
        audio->StartEngineBayDrone(off);
        bayDronePlaying = true;
    }
}

void EngineBay::SwitchToState(EngineBayState newState) {
    if (currentState == newState) {
        return; // Already in this state
    }

    LOG_INFO("EngineBay::SwitchToState: %d -> %d", currentState, newState);
    currentState = newState;
    UpdateBayDrone(currentState == ENGINE_BAY_TUNING);
}

void EngineBay::ResetToOverview() {
    currentState = ENGINE_BAY_OVERVIEW;
    UpdateBayDrone(false);
    LOG_INFO("EngineBay::ResetToOverview: Reset to overview state");
}

Dialog* EngineBay::GetDialog() {
    switch (currentState) {
        case ENGINE_BAY_TUNING:
            return tuneDialog;
        case ENGINE_BAY_PARTS:
            return partsDialog.get();
        case ENGINE_BAY_OVERVIEW:
        default:
            return engineDialog;
    }
}

// The bay shows the car's own assembly state.
bool EngineBay::IsPartFitted(int partSlot) {
    Car* car = state->GetCurrentCar();
    if (!car) return false;
    if (partSlot == 0) return car->HasEngine();
    if (partSlot == 1) return car->HasManifold();
    return car->HasCarburetor(partSlot - 2);
}

// A 2-barrel's extra carb mounts clamp onto a real one, so leaving them on parks a phantom carburetor.
bool EngineBay::IsPartSlotUsed(int partSlot) {
    Car* car = state->GetCurrentCar();
    if (partSlot < 2 || !car) return true;
    return partSlot - 2 < car->GetCarburetorSlots();
}

void EngineBay::OnDialogShown() {
    // Show() turns every bitmap on; Garage fixes what's fitted, this only hides impossible mounts.
    if (!engineDialog) return;
    for (int slot = 2; slot < kEngineBayPartSlots; slot++) {
        if (IsPartSlotUsed(slot)) continue;
        SetPartVisible(slot, false);
        for (int screw = EngineBayFirstScrew(slot); screw < kEngineBayScrewCount; screw += 3) {
            if (screwBitmap[screw]) screwBitmap[screw]->SetVisible(false);
        }
    }
}

std::string EngineBay::GetPartBitmapId(int partSlot) {
    if (partSlot == 0) return "engine_body";
    if (partSlot == 1) return "manifold_body";
    return "carb_body_" + std::to_string(partSlot - 2);
}

SDL_Rect EngineBay::GetPartRect(int partSlot) {
    return Layout().parts[partSlot].rect;
}

void EngineBay::SetPartVisible(int partSlot, bool visible) {
    if (!engineDialog) return;
    DialogBitmap* db = engineDialog->GetBitmap(GetPartBitmapId(partSlot));
    if (db && db->bitmap) db->bitmap->SetVisible(visible && IsPartSlotUsed(partSlot));
}

void EngineBay::SetPartAsset(int partSlot, AmigaLibAsset asset) {
    if (!engineDialog) return;
    DialogBitmap* db = engineDialog->GetBitmap(GetPartBitmapId(partSlot));
    if (!db) return;
    Bitmap* src = state->GetAssets().GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, asset});
    if (partSlot >= 2) {
        // Mounts often share one asset, so each needs its own copy.
        carbBitmap[partSlot - 2] = std::make_unique<Bitmap>(*src);
        db->bitmap = carbBitmap[partSlot - 2].get();
    } else {
        db->bitmap = src;
    }
}

SDL_Point EngineBay::GetScrewAnchor(int screwIndex) {
    return Layout().screws[screwIndex];
}

BayParts EngineBay::Parts() {
    if (partsSource) return partsSource();
    Car* car = state->GetCurrentCar();
    return car ? BayPartsOf(*car) : BayParts{};
}

BayLayout EngineBay::Layout() {
    return LayoutFor(state->GetAssets(), Parts());
}

void EngineBay::UpdateZones() {
    if (!engineDialog) return;
    const BayLayout lay = Layout();
    for (int slot = 0; slot < kEngineBayPartSlots; slot++) {
        if (Zone* z = engineDialog->GetZone("part_" + std::to_string(slot))) z->SetRect(lay.parts[slot].rect);
    }
    for (int i = 0; i < kEngineBayScrewCount; i++) {
        if (Zone* z = engineDialog->GetZone("screw_" + std::to_string(i))) z->SetRect(EngineBayScrewZone(lay.screws[i]));
    }
}

void EngineBay::RefreshPartsForCurrentCar() {
    Car* car = state->GetCurrentCar();
    if (!car || !engineDialog) return;

    // The tuning window keeps its own copy of the level.
    SetKnobPosition(car->GetTuneLevel());

    const BayLayout lay = Layout();
    int carbSlots = car->GetCarburetorSlots();
    for (int slot = 0; slot < kEngineBayPartSlots; slot++) {
        SetPartAsset(slot, lay.parts[slot].asset);
        SetPartVisible(slot, IsPartFitted(slot));

        DialogBitmap* db = engineDialog->GetBitmap(GetPartBitmapId(slot));
        if (!db) continue;
        db->rect = lay.parts[slot].rect;
        db->sourceRect = {0, 0, 0, 0};
        if (Zone* z = engineDialog->GetZone("part_" + std::to_string(slot))) {
            z->SetRect(db->rect);
            z->SetEnabled(slot < 2 || slot - 2 < carbSlots);
        }
    }

    if (DialogBitmap* db = engineDialog->GetBitmap("engine_wire"); db && db->bitmap) {
        db->sourceRect = {0, 0, 0, 0};
    }

    for (int i = 0; i < kEngineBayScrewCount; i++) {
        const int carb = EngineBayScrewCarb(i);
        bool used = carb < 0 || (carb < carbSlots && EngineBayScrewExists(i));
        SDL_Point anchor = lay.screws[i];
        if (Zone* z = engineDialog->GetZone("screw_" + std::to_string(i))) {
            z->SetRect(EngineBayScrewZone(anchor));
            z->SetEnabled(used);
        }
        DialogBitmap* db = engineDialog->GetBitmap("screw_" + std::to_string(i));
        if (!db) continue;
        screwBitmap[i]->SetVisible(used && IsPartFitted(EngineBayScrewPart(i)));
        // DOS has a whole picture per state.
        SDL_Rect frameCrop = {0, 0, screwNaturalSize[i].x, screwNaturalSize[i].y / (SrLibDosSr1() ? 1 : 3)};
        db->sourceRect = frameCrop;
        db->rect = {anchor.x, anchor.y - frameCrop.h, frameCrop.w, frameCrop.h};
    }
}

void EngineBay::SetKnobPosition(int level) {
    if (level < 0) level = 0;
    if (level > 12) level = 12;

    // Hooked here: Retard/Advance exist as both buttons and zones.
    if (level != tuneLevel) {
        UpdateBayDrone(true);
    }

    tuneLevel = level;
    engineSpeed = level * 0.0625f;

    if (state->GetCurrentCar()) {
        state->GetCurrentCar()->SetTuneLevel(level);
    }

    // Higher tune level = faster animations.
    const char* animationNames[] = {
        "engine_tune_animation", "left_piston_animation", "right_piston_animation",
        "crank_animation", "flywheel_animation", "cam_animation"
    };
    
    for (const char* name : animationNames) {
        DialogBitmap* bitmap = tuneDialog->GetBitmap(name);
        if (bitmap && bitmap->bitmap) {
            if (AnimatedBitmap* anim = dynamic_cast<AnimatedBitmap*>(bitmap->bitmap)) {
                float frameDuration = 1.0f - engineSpeed;
                anim->SetSpeed(frameDuration);
            }
        }
    }

    // Move the dialog entry's rect: Dialog::Draw re-applies it to the bitmap every frame.
    DialogBitmap* knobBitmap = tuneDialog->GetBitmap("tune_knob");
    if (knobBitmap) {
        // Level 8 is where the indicator's own rect sits (124).
        knobBitmap->rect.x = 108 + level * 2;
        // DOS: the mark moves 2 rows per ignition step.
        if (SrLibDosSr1()) knobBitmap->rect = {176, (level - kPerfectTuneLevel) * 2 + 0x4B, 8, 11};
    }
}

void EngineBay::InitPartsDialog() {
    SDL_Rect partsDialogRect = {36, 26, 260, 136};
    SDL_Rect partsListRect = {40, 40, 242, 80};
    SDL_Rect topRect = {37, 27, 246, 95};
    SDL_Rect bottomRect = {37, 123, 246, 40};
    SDL_Rect selectedPartRect = {39, 127, 242, 12};
    
    const int buttonWidth = 66;
    const int buttonHeight = 16;
    const int buttonY = partsDialogRect.y + partsDialogRect.h - buttonHeight - 8;

    SDL_Rect changeRect = {partsDialogRect.x + 34, buttonY, buttonWidth, buttonHeight};
    SDL_Rect forgetItRect = {partsDialogRect.x + 135, buttonY, buttonWidth, buttonHeight};

    SDL_Rect scrollTopRect = {partsDialogRect.x + partsDialogRect.w + 2, partsDialogRect.y + 14, 15, 15};
    SDL_Rect scrollUpRect = {partsDialogRect.x + partsDialogRect.w + 2, partsDialogRect.y + 30, 15, 15};
    SDL_Rect scrollDownRect = {partsDialogRect.x + partsDialogRect.w + 2, partsDialogRect.y + partsDialogRect.h - 31, 15, 15};
    SDL_Rect scrollBottomRect = {partsDialogRect.x + partsDialogRect.w + 2, partsDialogRect.y + partsDialogRect.h - 15, 15, 15};
    
    std::vector<std::string> partsLabels = {
        "Engine Block",
        "Carburetor",
        "Exhaust",
        "Transmission",
        "Tires",
        "Brakes",
        "Suspension",
        "Radiator",
        "Battery",
        "Alternator",
        "Starter",
        "Fuel Pump"
    };



    
    std::vector<ButtonConfig> partsButtons = {
        {
            .bounds = changeRect,
            .text = "Change",
            .onClick = nullptr,
            .defaultChoice = true,
            .index = 0,
            .textColor = ButtonDefaultTextColor,
            .fillColor = ButtonDefaultFillColor,
            .borderColor = ButtonDefaultBorderColor,
            .invisible = false,
            .bitmapConfig = {nullptr, {0, 0, 0, 0}}
        },
        {
            .bounds = forgetItRect,
            .text = "Forget it",
            .onClick = nullptr,
            .defaultChoice = false,
            .index = 1,
            .textColor = ButtonDefaultTextColor,
            .fillColor = ButtonDefaultFillColor,
            .borderColor = ButtonDefaultBorderColor,
            .invisible = false,
            .bitmapConfig = {nullptr, {0, 0, 0, 0}},
            .cancelChoice = true
        }
    };

    std::vector<DialogTextConfig> partsTexts = {
        DialogTextConfig{SDL_Rect{28, 30, 193, 10}, "Spare parts", {0xFF, 0xFF, 0xFF, 0xFF}, true}
    };
    
    std::vector<SDL_Rect> partsLines = {
        {40, 39, 240, 1},
    };
    
    DialogConfig partsDialogConfig;
    partsDialogConfig.bounds = partsDialogRect;
    partsDialogConfig.backgroundColor = {0, 208, 0, 255};
    partsDialogConfig.borderColor = {0, 111, 239, 255};
    partsDialogConfig.buttons = partsButtons;
    partsDialogConfig.texts = partsTexts;
    partsDialogConfig.lines = partsLines;
    partsDialogConfig.contentAreas = std::vector<SDL_Rect>{topRect, bottomRect};
    partsDialogConfig.font = state->GetAssets().GetMainFont();
    partsDialogConfig.onButtonPressed = [this](int buttonIndex) {
        switch (buttonIndex) {
            case 0: // Change
                LOG_INFO("Change part selected");
                break;
            case 1: // Forget it
                LOG_INFO("Forget it selected");
                SwitchToState(ENGINE_BAY_OVERVIEW);
                break;
        }
    };
    
    ListDialogConfig listConfig;
    listConfig.labels = partsLabels;
    listConfig.listBoxRect = partsListRect;
    listConfig.selectedItemRect = selectedPartRect;
    listConfig.scrollButtons = {
        scrollTopRect,
        scrollUpRect,
        scrollDownRect,
        scrollBottomRect
    };
    listConfig.onItemSelected = [](int selectedIndex) {
        LOG_INFO("Parts dialog: Selected part index=%d", selectedIndex);
    };
    
    partsDialog = std::make_unique<ListDialog>(partsDialogConfig, listConfig);
}

EngineBayView::EngineBayView(Car& car, State& state, std::function<void()> onClose) {
    auto& assets = state.GetAssets();
    // DOS Street Rod 2: the bay without its tool bar, every bolt seated.
    if (SrLibDosSr2()) {
        const std::vector<uint16_t> ramp = GetStandardCarColor(car.GetColor());
        const int carbs = car.GetCarburetorSlots();
        const Sr2DosBayLayout lay = ComputeSr2DosBayLayout(static_cast<int>(car.GetEngineType()) % 3,
                                                           ManifoldClass(car.GetManifoldType()),
                                                           static_cast<int>(car.GetCarburator().partType.carburetorType),
                                                           carbs);
        DialogConfig cfg;
        cfg.bounds = {0x18, 0, 0xC8, 0xBD};
        cfg.backgroundColor = {0, 0, 0, 255};
        cfg.borderColor = {0, 0, 0, 0};
        cfg.font = assets.GetMainFont();
        cfg.zones = {Zone("close", "", {0, 0, GAME_WIDTH, GAME_HEIGHT})};
        cfg.onZoneClick = [onClose](Zone&) { if (onClose) onClose(); };
        cfg.onDismiss = onClose;
        auto add = [&](const std::string& id, int pic, SDL_Point at, int z, bool clip) {
            Bitmap* bmp = assets.GetDosLib2Sprite(pic - 1000, ramp);
            if (!bmp) return;
            const SDL_Rect nat = bmp->GetNaturalSize();
            DialogBitmap db = {bmp, {at.x, at.y, nat.w, nat.h}, z};
            if (clip) ClipDialogBitmapToRect(db, kSr2DosBayClip, {at.x, at.y, nat.w, nat.h});
            cfg.bitmaps[id] = db;
        };
        auto bolt = [&](int i) {
            const SDL_Point b = lay.bolts[i];
            if (b.x == 0 && b.y == 0) return;
            const std::string id = "bolt_" + std::to_string(i);
            add(id, 1186, {b.x + 0x18, b.y - 4}, 10, false);
            if (DialogBitmap* db = &cfg.bitmaps[id]) { db->rect = {b.x + 0x18, b.y - 4, 8, 4}; db->sourceRect = {0, 0, 8, 4}; }
        };
        add("backdrop", 1054, {0x18, 0}, 0, false);
        if (car.HasEngine()) {
            add("engine", lay.engine.pic, lay.engine.at, 2, true);
            bolt(0);
            add("plug", 1075, {lay.connector.x - 0xC, lay.connector.y - 0x14}, 11, false);
        }
        if (car.HasManifold()) {
            add("manifold", lay.manifold.pic, lay.manifold.at, 3, true);
            bolt(1);
            bolt(2);
        }
        for (int k = 0; k < carbs && k < 3; ++k) {
            if (!car.HasCarburetor(k) || !lay.carbs[k].pic) continue;
            add("carb_" + std::to_string(k), lay.carbs[k].pic, lay.carbs[k].at, 4 + k, true);
            bolt(3 + k);
        }
        dialog = std::make_unique<Dialog>(cfg);
        return;
    }
    if (assets.GetGame() == SrGame::SR2) {
        const std::vector<uint16_t> ramp = GetStandardCarColor(car.GetColor());
        auto sr2 = [&assets, &ramp](int id) {
            return assets.GetBitmapAssetWithPalette(assets.GetLibPData(SrGame::SR2),
                                                    {LibAssetRegular, SrLibFileAmigaLibP, id, SrGame::SR2}, ramp);
        };
        const SDL_Rect mask = {kSr2BayOrigin.x, kSr2BayOrigin.y, kSr2BayWidth, kSr2BayClipBottom - kSr2BayOrigin.y};
        const int carbs = car.GetCarburetorSlots();
        const ManifoldType manifoldType = car.GetManifoldType();
        const Sr2BayLayout lay = ComputeSr2BayLayout(static_cast<int>(car.GetEngineType()) % 3, ManifoldClass(manifoldType),
                                                    static_cast<int>(car.GetCarburator().partType.carburetorType), carbs);

        DialogConfig cfg;
        cfg.bounds = {kSr2BayOrigin.x, kSr2BayOrigin.y, kSr2BayWidth, 171};
        cfg.backgroundColor = {0, 0, 0, 255};
        cfg.borderColor = {0, 0, 0, 0};
        cfg.font = assets.GetMainFont();
        cfg.zones = {Zone("close", "", {0, 0, GAME_WIDTH, GAME_HEIGHT})};
        cfg.onZoneClick = [onClose](Zone&) { if (onClose) onClose(); };
        cfg.onDismiss = onClose;

        auto add = [&](const std::string& id, int asset, SDL_Point at, int z) {
            Bitmap* bmp = sr2(asset);
            if (!bmp) return;
            const SDL_Rect nat = bmp->GetNaturalSize();
            DialogBitmap db = {bmp, {at.x, at.y, nat.w, nat.h}, z};
            ClipDialogBitmapToRect(db, mask, {at.x, at.y, nat.w, nat.h});
            cfg.bitmaps[id] = db;
        };
        cfg.bitmaps["bay"] = {sr2(SR2_ENGINE_BAY), {kSr2BayOrigin.x, kSr2BayOrigin.y, kSr2BayWidth, kSr2BayHeight}, 0};
        auto screw = [&](const std::string& id, SDL_Point anchor, int z) {
            add(id, 6, {anchor.x, anchor.y - 1}, z);
            if (DialogBitmap* db = &cfg.bitmaps[id]) { db->rect = {anchor.x, anchor.y - 1, 4, 2}; db->sourceRect = {0, 0, 4, 2}; }
        };
        if (car.HasEngine()) {
            add("engine", lay.engine.asset, lay.engine.at, 2);
            add("plug", 11, lay.wire, 3);
            add("loose_wire", 7, lay.looseWire, 6);
        }
        if (car.HasManifold()) {
            add("manifold", lay.manifold.asset, lay.manifold.at, 4);
            for (size_t i = 0; i < lay.bodyScrews.size(); ++i) screw("screw_" + std::to_string(i), lay.bodyScrews[i].at, 7);
        }
        for (int k = 0; k < carbs && k < 3; ++k) {
            if (!car.HasCarburetor(k) || !lay.carbs[k].present) continue;
            add("carb_" + std::to_string(k), lay.carbs[k].asset, lay.carbs[k].at, 5 + k);
            if (lay.airFilters[k].present) add("filter_" + std::to_string(k), lay.airFilters[k].asset, lay.airFilters[k].at, 8);
            for (size_t j = 0; j < lay.carbScrews[k].size(); ++j) {
                screw("screw_c" + std::to_string(k) + "_" + std::to_string(j), lay.carbScrews[k][j].at, 9);
            }
        }
        dialog = std::make_unique<Dialog>(cfg);
        return;
    }
    auto lib = [&assets](AmigaLibAsset a) {
        return assets.GetBitmapAsset({LibAssetRegular, SrLibFileAmigaLibP, a});
    };

    const BayLayout lay = LayoutFor(assets, BayPartsOf(car));

    // Same bay rect as the garage, so every position table lands the same, on black.
    SDL_Rect bounds = EngineBayBounds();

    DialogConfig cfg;
    cfg.bounds = bounds;
    cfg.backgroundColor = {0, 0, 0, 255};
    cfg.borderColor = {0, 0, 0, 255};
    cfg.contentAreas = std::vector<SDL_Rect>{bounds};
    cfg.font = assets.GetMainFont();
    cfg.zones = {Zone("close", "", {0, 0, GAME_WIDTH, GAME_HEIGHT})};
    cfg.onZoneClick = [onClose](Zone&) { if (onClose) onClose(); };
    cfg.onDismiss = onClose;

    // The garage bay's window border (lib.p 288), minus its sidebar.
    cfg.bitmaps["background"] = {lib(ENGINE_WINDOWFRAME), bounds, 0};

    // Only fitted parts get an entry: Show() turns every bitmap visible.
    Bitmap* boltBmp = lib(ENGINE_BOLT);
    SDL_Rect boltNatural = boltBmp->GetNaturalSize();
    // Amiga: the seated third of the strip. DOS: a whole picture per state, this one tight.
    SDL_Rect boltCrop = {0, 0, boltNatural.w, boltNatural.h / (SrLibDosSr1() ? 1 : 3)};
    auto addScrews = [&](int partSlot) {
        for (int n = 0; n < EngineBayScrewCount(partSlot); n++) {
            const int screwIndex = EngineBayScrew(partSlot, n);
            const SDL_Point anchor = lay.screws[screwIndex];
            cfg.bitmaps["screw_" + std::to_string(screwIndex)] = {
                boltBmp, {anchor.x, anchor.y - boltCrop.h, boltCrop.w, boltCrop.h}, 5, boltCrop};
        }
    };

    if (car.HasEngine()) {
        cfg.bitmaps["engine_body"] = {lib(lay.parts[0].asset), lay.parts[0].rect, 2};
        cfg.bitmaps["engine_wire"] = {lib(lay.wire[0].asset), lay.wire[0].rect, 3};
        addScrews(0);
    }
    if (car.HasManifold()) {
        cfg.bitmaps["manifold_body"] = {lib(lay.parts[1].asset), lay.parts[1].rect, 2};
        addScrews(1);
    }
    for (int i = 0; i < car.GetCarburetorSlots(); i++) {
        if (!car.HasCarburetor(i)) continue;
        cfg.bitmaps["carb_body_" + std::to_string(i)] = {lib(lay.parts[2 + i].asset), lay.parts[2 + i].rect, 4};
        addScrews(2 + i);
    }

    dialog = std::make_unique<Dialog>(cfg);
}