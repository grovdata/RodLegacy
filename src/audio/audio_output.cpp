#include "audio/audio_output.h"
#include "core/log.h"

#include <SDL.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace {

struct Source {
    AudioOutput::FillFn fill = nullptr;
    void* userdata = nullptr;
    bool used = false;
};

SDL_AudioDeviceID gDevice = 0;
SDL_AudioSpec gSpec = {};
std::vector<Source> gSources;
std::vector<int16_t> gQueue;
size_t gQueueRead = 0;
size_t gQueueWrite = 0;
bool gPaused = false;
bool gSwap16 = false;

// Preallocated so the audio callback never hits the heap (MorphOS AHI thread).
std::vector<int32_t> gMix;
std::vector<int16_t> gTemp;

constexpr size_t kQueueCapFrames = 44100;

size_t QueueFrames() {
    if (gQueueWrite >= gQueueRead) return (gQueueWrite - gQueueRead) / 2;
    return (gQueue.size() - gQueueRead + gQueueWrite) / 2;
}

void Callback(void* /*userdata*/, Uint8* stream, int len) {
    auto* out = reinterpret_cast<int16_t*>(stream);
    const int frames = len / (2 * static_cast<int>(sizeof(int16_t)));
    if (gPaused || frames <= 0) {
        SDL_memset(stream, 0, static_cast<size_t>(len));
        return;
    }

    const size_t need = static_cast<size_t>(frames) * 2;
    if (gMix.size() < need) gMix.resize(need);
    if (gTemp.size() < need) gTemp.resize(need);
    std::fill(gMix.begin(), gMix.begin() + static_cast<std::ptrdiff_t>(need), 0);

    for (Source& src : gSources) {
        if (!src.used || !src.fill) continue;
        src.fill(src.userdata, gTemp.data(), frames);
        for (size_t i = 0; i < need; ++i) {
            gMix[i] += gTemp[i];
        }
    }

    for (int i = 0; i < frames; ++i) {
        if (QueueFrames() == 0) break;
        gMix[static_cast<size_t>(i) * 2] += gQueue[gQueueRead];
        gMix[static_cast<size_t>(i) * 2 + 1] += gQueue[gQueueRead + 1];
        gQueueRead = (gQueueRead + 2) % gQueue.size();
    }

    for (size_t i = 0; i < need; ++i) {
        int32_t s = gMix[i];
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        int16_t v = static_cast<int16_t>(s);
        out[i] = gSwap16 ? static_cast<int16_t>(SDL_Swap16(static_cast<uint16_t>(v))) : v;
    }
}

bool AcceptSpec(const SDL_AudioSpec& spec) {
    return spec.channels == 2 &&
           (spec.format == AUDIO_S16SYS || spec.format == AUDIO_S16MSB ||
            spec.format == AUDIO_S16LSB);
}

void ApplyEndian(const SDL_AudioSpec& spec) {
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
    gSwap16 = (spec.format == AUDIO_S16LSB);
#else
    gSwap16 = (spec.format == AUDIO_S16MSB);
#endif
}

}  // namespace

bool AudioOutput::Init() {
    if (gDevice != 0) return true;

    if (SDL_WasInit(SDL_INIT_AUDIO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
            LOG_WARN("AudioOutput: SDL_InitSubSystem failed: %s", SDL_GetError());
            return false;
        }
    }

    const char* driver = SDL_GetCurrentAudioDriver();
    LOG_INFO("AudioOutput: driver=%s devices=%d",
             driver ? driver : "(none)", SDL_GetNumAudioDevices(0));

    SDL_AudioSpec want = {};
    want.freq = 22050;
    // MorphOS AHI rewrites non-8-bit to S16MSB; ask for that on BE hosts.
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
    want.format = AUDIO_S16MSB;
#else
    want.format = AUDIO_S16SYS;
#endif
    want.channels = 2;
    want.samples = 512;
    want.callback = Callback;

    SDL_AudioSpec got = {};
    // Keep the mixer callback in S16 and let SDL convert to the device format.
    gDevice = SDL_OpenAudioDevice(nullptr, 0, &want, &got,
                                  SDL_AUDIO_ALLOW_FREQUENCY_CHANGE |
                                  SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (gDevice == 0) {
        LOG_WARN("AudioOutput: OpenAudioDevice failed: %s", SDL_GetError());
        return false;
    }
    if (!AcceptSpec(got)) {
        LOG_WARN("AudioOutput: unexpected format ch=%d fmt=0x%x", got.channels, got.format);
        SDL_CloseAudioDevice(gDevice);
        gDevice = 0;
        return false;
    }

    gSpec = got;
    ApplyEndian(got);
    gQueue.assign(kQueueCapFrames * 2, 0);
    gQueueRead = gQueueWrite = 0;
    gPaused = false;
    SDL_PauseAudioDevice(gDevice, 0);
    LOG_INFO("AudioOutput: opened %d Hz stereo fmt=0x%x swap=%d",
             gSpec.freq, gSpec.format, gSwap16 ? 1 : 0);
    return true;
}

void AudioOutput::Shutdown() {
    if (gDevice == 0) return;
    SDL_CloseAudioDevice(gDevice);
    gDevice = 0;
    gSources.clear();
    gQueue.clear();
    gMix.clear();
    gTemp.clear();
    gQueueRead = gQueueWrite = 0;
}

bool AudioOutput::Ready() { return gDevice != 0; }

int AudioOutput::SampleRate() { return gSpec.freq > 0 ? gSpec.freq : 22050; }

void AudioOutput::Lock() {
    if (gDevice) SDL_LockAudioDevice(gDevice);
}

void AudioOutput::Unlock() {
    if (gDevice) SDL_UnlockAudioDevice(gDevice);
}

void AudioOutput::SetPaused(bool paused) {
    gPaused = paused;
    if (gDevice) SDL_PauseAudioDevice(gDevice, paused ? 1 : 0);
}

int AudioOutput::AddSource(FillFn fill, void* userdata) {
    if (!fill || gDevice == 0) return -1;
    Lock();
    for (size_t i = 0; i < gSources.size(); ++i) {
        if (!gSources[i].used) {
            gSources[i] = {fill, userdata, true};
            Unlock();
            return static_cast<int>(i);
        }
    }
    gSources.push_back({fill, userdata, true});
    const int id = static_cast<int>(gSources.size() - 1);
    Unlock();
    return id;
}

void AudioOutput::RemoveSource(int id) {
    if (id < 0) return;
    Lock();
    if (id < static_cast<int>(gSources.size())) {
        gSources[static_cast<size_t>(id)] = {};
    }
    Unlock();
}

void AudioOutput::Queue(const int16_t* interleaved, int frames) {
    if (!interleaved || frames <= 0 || gDevice == 0) return;
    Lock();
    for (int i = 0; i < frames; ++i) {
        const size_t next = (gQueueWrite + 2) % gQueue.size();
        if (next == gQueueRead) break;
        gQueue[gQueueWrite] = interleaved[i * 2];
        gQueue[gQueueWrite + 1] = interleaved[i * 2 + 1];
        gQueueWrite = next;
    }
    Unlock();
}

void AudioOutput::ResamplePull(void** streamSlot, int srcRate, GenFn gen, void* userdata,
                               int16_t* outStereo, int frames) {
    if (!streamSlot || !gen || !outStereo || frames <= 0) return;
    auto*& stream = *reinterpret_cast<SDL_AudioStream**>(streamSlot);
    const int dstRate = SampleRate();
    if (srcRate == dstRate) {
        gen(userdata, outStereo, frames);
        return;
    }
    if (!stream) {
        stream = SDL_NewAudioStream(AUDIO_S16SYS, 2, srcRate, AUDIO_S16SYS, 2, dstRate);
        if (!stream) {
            std::memset(outStereo, 0, static_cast<size_t>(frames) * 2 * sizeof(int16_t));
            return;
        }
    }
    const int needBytes = frames * 2 * static_cast<int>(sizeof(int16_t));
    while (SDL_AudioStreamAvailable(stream) < needBytes) {
        constexpr int kChunk = 256;
        int16_t tmp[kChunk * 2];
        gen(userdata, tmp, kChunk);
        if (SDL_AudioStreamPut(stream, tmp, kChunk * 2 * static_cast<int>(sizeof(int16_t))) < 0) {
            break;
        }
    }
    const int got = SDL_AudioStreamGet(stream, outStereo, needBytes);
    if (got < needBytes) {
        std::memset(reinterpret_cast<uint8_t*>(outStereo) + std::max(got, 0), 0,
                    static_cast<size_t>(needBytes - std::max(got, 0)));
    }
}
