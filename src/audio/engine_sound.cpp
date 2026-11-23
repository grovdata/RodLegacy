#include "core/log.h"
#include "audio/engine_sound.h"
#include "audio/audio_output.h"
#include "audio/record_tap.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>

// Ear-matched, not from the binary.
// kLowpassHz: Paula's A500 output filter is around 4.4 kHz; a lower corner makes revs hard to hear.
// kStereoOffsetFraction: offsetting the right voice gives the two-channel drone its width.
static constexpr float kLowpassHz = 4400.0f;
static constexpr float kStereoOffsetFraction = 0.25f;

// M_PI is not standard C++.
static constexpr float kPi = 3.14159265358979323846f;

EngineSound::EngineSound() {
}

EngineSound::~EngineSound() {
    Shutdown();
}

bool EngineSound::Initialize(const std::vector<int8_t>& sampleData) {
    if (sampleData.empty()) {
        LOG_INFO("EngineSound::Initialize - Empty sample data provided");
        return false;
    }
    if (!AudioOutput::Ready()) {
        LOG_INFO("EngineSound::Initialize - AudioOutput not ready");
        return false;
    }

    baseSample = sampleData;
    sampleRate = AudioOutput::SampleRate();
    currentFreqMultiplier = 0.699f;  // 11186 Hz / 16000 Hz

    if (sourceId < 0) {
        sourceId = AudioOutput::AddSource(&EngineSound::MixerFill, this);
        if (sourceId < 0) {
            LOG_INFO("EngineSound::Initialize - AddSource failed");
            return false;
        }
    }

    LOG_INFO("Engine sound initialized: %zu bytes, rate=%d, initial mult=%.3f",
            baseSample.size(), sampleRate, currentFreqMultiplier);
    return true;
}

void EngineSound::Shutdown() {
    Stop();
    if (sourceId >= 0) {
        AudioOutput::RemoveSource(sourceId);
        sourceId = -1;
    }
}

void EngineSound::Start() {
    if (playing || sourceId < 0) return;

    LOG_INFO("EngineSound::Start - freqMult=%.3f", currentFreqMultiplier);
    playing = true;
    samplePositionL = 0.0f;
    samplePositionR = static_cast<float>(baseSample.size()) * kStereoOffsetFraction;
    filterStateL = 0.0f;
    filterStateR = 0.0f;
}

void EngineSound::Stop() {
    playing = false;
}

void EngineSound::UpdateRPM(int16_t rpm) {
    currentRPM = rpm;
    currentFreqMultiplier = RPMToFrequencyMultiplier(rpm);
    currentFreqMultiplierR = currentFreqMultiplier;
    constexpr float kRedlinePaulaVolume = 28.0f;
    const float v = static_cast<float>(RPMToPaulaVolume(rpm)) / kRedlinePaulaVolume;
    rpmVolumeScale = std::min(1.0f, v);
}

void EngineSound::UpdatePeriod(int16_t period, int paulaVolume) {
    if (period <= 0) return;

    // Callers pass final periods; the original's +6 is on the volume argument.
    float frequency = 3579545.0f / static_cast<float>(period);
    currentFreqMultiplier = frequency / 16000.0f;
    currentFreqMultiplierR = currentFreqMultiplier;
    // paulaVolume 0 keeps full (redline 28); otherwise scale to that.
    rpmVolumeScale = paulaVolume > 0 ? static_cast<float>(paulaVolume) / 28.0f : 1.0f;
}

void EngineSound::UpdatePeriodPair(int16_t leftPeriod, int16_t rightPeriod) {
    if (leftPeriod <= 0 || rightPeriod <= 0) return;
    currentFreqMultiplier = (3579545.0f / static_cast<float>(leftPeriod)) / 16000.0f;
    currentFreqMultiplierR = (3579545.0f / static_cast<float>(rightPeriod)) / 16000.0f;
    // The bay runs at Paula 28, the same level the rev ramp treats as full.
    rpmVolumeScale = 1.0f;
}

void EngineSound::SetSample(const std::vector<int8_t>& sampleData) {
    if (sampleData.empty() || sampleData == baseSample) {
        return;
    }
    baseSample = sampleData;
    samplePositionL = 0.0f;
    samplePositionR = 0.0f;
}

void EngineSound::SetVolume(float volume) {
    currentVolume = std::max(0.0f, std::min(1.0f, volume));
}

void EngineSound::MixerFill(void* userdata, int16_t* stereo, int frames) {
    auto* engine = static_cast<EngineSound*>(userdata);
    engine->FillAudioBuffer(stereo, frames);
    record_tap::Write("engine", engine->sampleRate, 2, stereo,
                      frames * 2 * static_cast<int>(sizeof(int16_t)));
}

void EngineSound::FillAudioBuffer(int16_t* stereo, int frames) {
    if (!playing || baseSample.empty()) {
        std::memset(stereo, 0, static_cast<size_t>(frames) * 2 * sizeof(int16_t));
        return;
    }

    const float sampleStepL = currentFreqMultiplier * (16000.0f / static_cast<float>(sampleRate));
    const float sampleStepR = currentFreqMultiplierR * (16000.0f / static_cast<float>(sampleRate));

    const float sampleCount = static_cast<float>(baseSample.size());
    auto sampleAt = [&](float pos) -> float {
        const size_t idx0 = static_cast<size_t>(pos);
        const size_t idx1 = (idx0 + 1U) % baseSample.size();
        const float frac = pos - static_cast<float>(idx0);
        const float s0 = static_cast<float>(baseSample[idx0]);
        const float s1 = static_cast<float>(baseSample[idx1]);
        return s0 + (s1 - s0) * frac;
    };

    const float lowpassAlpha = 1.0f - std::exp(-2.0f * kPi * kLowpassHz /
                                               static_cast<float>(sampleRate));

    for (int frame = 0; frame < frames; frame++) {
        const float leftSample = sampleAt(samplePositionL);
        const float rightSample = sampleAt(samplePositionR);

        filterStateL += lowpassAlpha * (leftSample - filterStateL);
        filterStateR += lowpassAlpha * (rightSample - filterStateR);

        const float gain = 256.0f * currentVolume * rpmVolumeScale;
        stereo[frame * 2 + 0] = static_cast<int16_t>(filterStateL * gain);
        stereo[frame * 2 + 1] = static_cast<int16_t>(filterStateR * gain);

        samplePositionL += sampleStepL;
        samplePositionR += sampleStepR;
        if (samplePositionL >= sampleCount) {
            samplePositionL = std::fmod(samplePositionL, sampleCount);
        }
        if (samplePositionR >= sampleCount) {
            samplePositionR = std::fmod(samplePositionR, sampleCount);
        }
    }
}
