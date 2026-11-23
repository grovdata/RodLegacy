#include "audio/c64_engine.h"
#include "audio/c64_music.h"
#include "audio/audio_output.h"
#include "audio/record_tap.h"

#include "core/log.h"

#include <cstring>

namespace {

constexpr int kBayDrone = 11;
constexpr int kDriveIn = 12;
constexpr int kDriveOut = 16;

}  // namespace

C64Engine::~C64Engine() { Shutdown(); }

bool C64Engine::Init(const std::vector<uint8_t>& seqgar1) {
    if (sourceId_ >= 0) return true;
    if (!AudioOutput::Ready()) return false;
    if (!tune_.Load(seqgar1, AudioOutput::SampleRate())) return false;
    sourceId_ = AudioOutput::AddSource(&C64Engine::MixerFill, this);
    return sourceId_ >= 0;
}

void C64Engine::Shutdown() {
    if (sourceId_ >= 0) {
        AudioOutput::RemoveSource(sourceId_);
        sourceId_ = -1;
    }
    active_.store(false);
}

void C64Engine::SetVolume(float v) {
    const float clamped = v < 0.0F ? 0.0F : (v > 1.0F ? 1.0F : v);
    volume_.store(static_cast<int>(clamped * C64Music::kNormalizeGain * 256.0F), std::memory_order_relaxed);
}

void C64Engine::StartRace() {
    if (sourceId_ < 0) return;
    AudioOutput::Lock();
    LoadRace(tune_);
    AudioOutput::Unlock();
    active_.store(true);
}

void C64Engine::SetRpm(int rpm) {
    if (sourceId_ < 0) return;
    const uint16_t f = FreqForRpm(rpm);
    AudioOutput::Lock();
    tune_.WriteSid(0, static_cast<uint8_t>(f));
    tune_.WriteSid(1, static_cast<uint8_t>(f >> 8));
    AudioOutput::Unlock();
}

void C64Engine::PlayScene(bool arriving) {
    if (sourceId_ < 0) return;
    AudioOutput::Lock();
    tune_.Start(arriving ? kDriveIn : kDriveOut);
    AudioOutput::Unlock();
    active_.store(true);
}

void C64Engine::StartBay(int tuneOffset) {
    if (sourceId_ < 0) return;
    AudioOutput::Lock();
    tune_.Poke(static_cast<uint16_t>(tune_.Base() + 0x12), BayPitch(tuneOffset));
    tune_.Start(kBayDrone);
    AudioOutput::Unlock();
    active_.store(true);
}

void C64Engine::SetBayTune(int tuneOffset) {
    if (sourceId_ < 0) return;
    AudioOutput::Lock();
    tune_.Poke(static_cast<uint16_t>(tune_.Base() + 0x12), BayPitch(tuneOffset));
    AudioOutput::Unlock();
}

void C64Engine::Stop() {
    if (sourceId_ < 0) return;
    active_.store(false);
    AudioOutput::Lock();
    tune_.Stop();
    tune_.WriteSid(4, 0x40);
    AudioOutput::Unlock();
}

void C64Engine::MixerFill(void* userdata, int16_t* out, int frames) {
    auto* self = static_cast<C64Engine*>(userdata);
    if (!self->active_.load()) {
        std::memset(out, 0, static_cast<size_t>(frames) * 2 * sizeof(int16_t));
        return;
    }
    self->mono_.resize(static_cast<size_t>(frames));
    self->tune_.Render(self->mono_.data(), frames);
    const int vol = self->volume_.load(std::memory_order_relaxed);
    for (int i = 0; i < frames; i++) {
        int v = self->mono_[static_cast<size_t>(i)] * vol / 256;
        v = v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
        out[i * 2] = out[i * 2 + 1] = static_cast<int16_t>(v);
    }
    record_tap::Write("c64_engine", AudioOutput::SampleRate(), 2, out,
                      frames * 2 * static_cast<int>(sizeof(int16_t)));
}
