#include "audio/adlib_sfx.h"
#include "audio/adlib_music.h"
#include "audio/audio_output.h"
#include "audio/record_tap.h"

#include "core/log.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <new>

extern "C" {
#include "opl3/opl3.h"
}

AdlibSfx::~AdlibSfx() { Shutdown(); }

bool AdlibSfx::Init(std::vector<sr2mus::Patch> bank) {
    if (sourceId >= 0) return true;
    if (!AudioOutput::Ready()) return false;
    auto* c = new (std::nothrow) opl3_chip{};
    if (c == nullptr) return false;
    OPL3_Reset(c, sr2mus::kOplRate);
    chip = c;
    patches = std::move(bank);
    sourceId = AudioOutput::AddSource(&AdlibSfx::MixerFill, this);
    if (sourceId < 0) {
        delete c;
        chip = nullptr;
        return false;
    }
    return true;
}

void AdlibSfx::Shutdown() {
    if (sourceId >= 0) {
        AudioOutput::RemoveSource(sourceId);
        sourceId = -1;
    }
    if (resample) {
        SDL_FreeAudioStream(static_cast<SDL_AudioStream*>(resample));
        resample = nullptr;
    }
    delete static_cast<opl3_chip*>(chip);
    chip = nullptr;
}

void AdlibSfx::SetVolume(float v) {
    volume.store(AdlibMusic::VolumeScale(v));
}

void AdlibSfx::Queue(std::vector<sr2mus::RegWrite> writes) {
    if (sourceId < 0) return;
    AudioOutput::Lock();
    // A little ahead, so the first write is not already late.
    const uint32_t now = sample.load() + 256;
    for (sr2mus::RegWrite& r : writes) r.sample += now;
    pending.insert(pending.end(), writes.begin(), writes.end());
    std::stable_sort(pending.begin(), pending.end(), [](const sr2mus::RegWrite& a, const sr2mus::RegWrite& b) {
        return a.sample < b.sample;
    });
    AudioOutput::Unlock();
}

void AdlibSfx::Play(adlibfx::Sound sound, double seconds) {
    if (patches.empty()) return;
    Queue(adlibfx::Build(sound, patches, seconds > 0 ? seconds : 3600.0, std::rand() % 8));
}

namespace {
const sr2mus::Patch* Motor(const std::vector<sr2mus::Patch>& bank) {
    for (const sr2mus::Patch& p : bank) {
        if (p.name == "motor") return &p;
    }
    return nullptr;
}
}

void AdlibSfx::StartTuneDrones() {
    const sr2mus::Patch* motor = Motor(patches);
    if (!motor) return;
    std::vector<sr2mus::RegWrite> w;
    for (int ch : {3, 4}) {
        sr2mus::EffectVoice(w, *motor, ch, 0x40, 0x18, 0, static_cast<uint32_t>(3600 * sr2mus::kOplRate));
        sr2mus::EffectBend(w, ch, 0x18, 0, 6, 1);
    }
    std::stable_sort(w.begin(), w.end(), [](const sr2mus::RegWrite& a, const sr2mus::RegWrite& b) {
        return a.sample < b.sample;
    });
    Queue(std::move(w));
}

void AdlibSfx::SetTuneDrones(int ignition) {
    const sr2mus::Patch* motor = Motor(patches);
    if (!motor) return;
    const int volume = (ignition == 0 ? 0 : -8) + 0x52;
    std::vector<sr2mus::RegWrite> w;
    sr2mus::EffectBend(w, 3, 0x18, ((ignition + 0x10) * 2) << 8, 6, 0);
    sr2mus::EffectLevel(w, *motor, 3, volume, 0);
    sr2mus::EffectBend(w, 4, 0x18, (ignition * 3 + 0x20) << 8, 6, 0);
    sr2mus::EffectLevel(w, *motor, 4, volume, 0);
    Queue(std::move(w));
}

void AdlibSfx::StopTuneDrones() {
    if (sourceId < 0) return;
    AudioOutput::Lock();
    pending.erase(std::remove_if(pending.begin(), pending.end(), [](const sr2mus::RegWrite& r) {
                      const int ch = r.reg & 0x0F;
                      return (ch == 3 || ch == 4) && ((r.reg & 0xF0) == 0xA0 || (r.reg & 0xF0) == 0xB0);
                  }), pending.end());
    for (int ch : {3, 4}) {
        pending.insert(pending.begin(), sr2mus::RegWrite{sample.load(), static_cast<uint16_t>(0xB0 + ch), 0});
    }
    AudioOutput::Unlock();
}

void AdlibSfx::Stop(adlibfx::Sound sound) {
    if (sourceId < 0) return;
    const int ch = adlibfx::Voice(sound);
    AudioOutput::Lock();
    // Drop what that voice still had coming, then let it go.
    pending.erase(std::remove_if(pending.begin(), pending.end(), [&](const sr2mus::RegWrite& r) {
                      return (r.reg & 0x0F) == ch && ((r.reg & 0xF0) == 0xA0 || (r.reg & 0xF0) == 0xB0);
                  }), pending.end());
    pending.insert(pending.begin(), sr2mus::RegWrite{sample.load(), static_cast<uint16_t>(0xB0 + ch), 0});
    AudioOutput::Unlock();
}

void AdlibSfx::GenOpl(void* userdata, int16_t* stereo, int frames) {
    auto* self = static_cast<AdlibSfx*>(userdata);
    auto* c = static_cast<opl3_chip*>(self->chip);
    if (c == nullptr) {
        std::memset(stereo, 0, static_cast<size_t>(frames) * 2 * sizeof(int16_t));
        return;
    }
    const int vol = self->volume.load(std::memory_order_relaxed);
    uint32_t now = self->sample.load(std::memory_order_relaxed);
    size_t next = 0;
    for (int i = 0; i < frames; ++i, ++now) {
        while (next < self->pending.size() && self->pending[next].sample <= now) {
            OPL3_WriteReg(c, self->pending[next].reg, self->pending[next].value);
            ++next;
        }
        int16_t s[2] = {0, 0};
        OPL3_Generate(c, s);
        stereo[i * 2] = AdlibMusic::Scale(s[0], vol);
        stereo[i * 2 + 1] = AdlibMusic::Scale(s[1], vol);
    }
    self->pending.erase(self->pending.begin(), self->pending.begin() + static_cast<std::ptrdiff_t>(next));
    self->sample.store(now, std::memory_order_relaxed);
}

void AdlibSfx::MixerFill(void* userdata, int16_t* stereo, int frames) {
    auto* self = static_cast<AdlibSfx*>(userdata);
    AudioOutput::ResamplePull(&self->resample, sr2mus::kOplRate, &AdlibSfx::GenOpl, self,
                              stereo, frames);
    record_tap::Write("adlib_sfx", AudioOutput::SampleRate(), 2, stereo,
                      frames * 2 * static_cast<int>(sizeof(int16_t)));
}
