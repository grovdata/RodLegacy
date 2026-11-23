/*
 * RodLegacy - Single shared SDL audio device; sources mix into one callback.
 *
 * Created: 2026-11-23
 * SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE)
 */

#pragma once

#include <cstdint>

// One SDL_OpenAudioDevice for the whole process (MorphOS AHI is exclusive).
// FillFn writes interleaved stereo S16 at SampleRate(); silence is fine.
class AudioOutput {
public:
    using FillFn = void (*)(void* userdata, int16_t* stereo, int frames);

    static bool Init();
    static void Shutdown();
    static bool Ready();
    static int SampleRate();

    static void Lock();
    static void Unlock();
    static void SetPaused(bool paused);

    // Returns source id (>=0), or -1 on failure.
    static int AddSource(FillFn fill, void* userdata);
    static void RemoveSource(int id);

    // Interleaved stereo S16 at SampleRate(). Mixed under the audio lock.
    static void Queue(const int16_t* interleaved, int frames);

    // Generate at srcRate into an SDL_AudioStream, pull `frames` at SampleRate().
    // stream may be null; created/recreated as needed. gen writes stereo S16.
    using GenFn = void (*)(void* userdata, int16_t* stereo, int frames);
    static void ResamplePull(void** stream, int srcRate, GenFn gen, void* userdata,
                             int16_t* outStereo, int frames);
};
