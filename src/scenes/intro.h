/*
 * RodLegacy - The intro scene: Intro renders IntroPlayer and plays its sounds.
 *
 * Created: 2026-09-19
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once

#include "scenes/scene.h"
#include "scenes/intro_player.h"

#include <array>

class Intro : public Scene {
public:
    void Init(bool debugMode) override;
    bool WantsPointer() const override { return false; }
    void OnSceneEnter() override;
    void Update(Uint64 deltaTime) override;
    void DrawScene() override;
    bool PushEvent(SDL_Event* event) override;
    void OnFadeComplete() override;

private:
    void PlaySound(IntroSound sound);
    void Leave();

    std::array<IntroImage, 6> images;
    // Street Rod 2: every libstart.p picture, and its palette table.
    std::vector<IntroImage> sr2Images;
    std::vector<std::array<uint16_t, 32>> sr2Palettes;
    IntroPlayer player;
    sdl2::TexturePtr frame;
    Uint64 tickAccumMs = 0;
    int plateTicks = 0;
    bool leaving = false;
    bool musicStarted = false;

    // DOS: "California Dreams presents", the title, the credits plate.
    std::unique_ptr<Bitmap> dosPics[3];
    int dosStage = -1;
    bool dosSr2 = false;
    Uint64 dosStageMs = 0;
    void NextDosStage();
};
