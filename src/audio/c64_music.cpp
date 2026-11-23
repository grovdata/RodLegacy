#include "audio/c64_music.h"
#include "audio/audio_output.h"
#include "audio/record_tap.h"

#include "core/log.h"

#include <cstring>

C64Music::~C64Music() { Shutdown(); }

bool C64Music::Init() {
    if (sourceId_ >= 0) {
        return true;
    }
    if (!AudioOutput::Ready()) {
        return false;
    }
    sourceId_ = AudioOutput::AddSource(&C64Music::MixerFill, this);
    return sourceId_ >= 0;
}

void C64Music::Shutdown() {
    if (sourceId_ >= 0) {
        AudioOutput::RemoveSource(sourceId_);
        sourceId_ = -1;
    }
    playing_ = false;
    paused_ = false;
    songs_.clear();
    playlist_ = 0;
    victory_ = -1;
    current_ = 0;
}

bool C64Music::AddSong(const std::string& name, const std::vector<uint8_t>& prg) {
    // The win piece sits at the end of songs_, so a playlist song added after it would land on the wrong side.
    if (victory_ >= 0 || !BuildInto(name, prg)) {
        return false;
    }
    playlist_++;
    return true;
}

bool C64Music::SetVictorySong(const std::string& name, const std::vector<uint8_t>& prg) {
    if (victory_ >= 0 || !BuildInto(name, prg)) {
        return false;
    }
    victory_ = static_cast<int>(songs_.size()) - 1;
    return true;
}

bool C64Music::BuildInto(const std::string& name, const std::vector<uint8_t>& prg) {
    auto tune = std::make_unique<c64::Tune>();
    if (!tune->Load(prg, AudioOutput::SampleRate())) {
        return false;
    }
    songs_.push_back({name, std::move(tune)});
    return true;
}

// The win piece plays to its loop point. UpdateMusic's loop check then moves back into the playlist.
void C64Music::PlayVictorySong() {
    if (sourceId_ < 0 || victory_ < 0) {
        return;
    }
    AudioOutput::Lock();
    current_ = victory_;
    Restart();
    AudioOutput::Unlock();
    playing_ = true;
    paused_ = false;
}

std::string C64Music::CurrentSongName() const {
    if (current_ < 0 || current_ >= static_cast<int>(songs_.size())) {
        return "C64";
    }
    return songs_[static_cast<size_t>(current_)].name;
}

void C64Music::SetSong(int index) {
    if (playlist_ <= 0) {
        return;
    }
    const int n = playlist_;
    index = ((index % n) + n) % n;
    AudioOutput::Lock();
    current_ = index;
    Restart();
    AudioOutput::Unlock();
}

void C64Music::Restart() {
    songs_[static_cast<size_t>(current_)].tune->Start();
    fade_ = -1;
}

void C64Music::Play() {
    if (sourceId_ < 0 || songs_.empty()) {
        return;
    }
    if (current_ >= playlist_ && playlist_ > 0) {
        current_ = 0;      // leave the win piece; Play only starts the playlist
    }
    AudioOutput::Lock();
    Restart();
    AudioOutput::Unlock();
    playing_ = true;
    paused_ = false;
}

void C64Music::Stop() {
    if (sourceId_ < 0) {
        return;
    }
    playing_ = false;
    paused_ = false;
}

void C64Music::Pause() {
    if (sourceId_ < 0 || !playing_ || paused_) {
        return;
    }
    paused_ = true;
}

void C64Music::Resume() {
    if (sourceId_ < 0 || !playing_ || !paused_) {
        return;
    }
    paused_ = false;
}

void C64Music::SetVolume(float v) {
    const float clamped = v < 0.0F ? 0.0F : (v > 1.0F ? 1.0F : v);
    volume_.store(static_cast<int>(clamped * kNormalizeGain * 256.0F), std::memory_order_relaxed);
}

void C64Music::Fill(int16_t* out, int frames) {
    mono_.resize(static_cast<size_t>(frames));
    const bool wrapped = songs_[static_cast<size_t>(current_)].tune->Render(mono_.data(), frames);
    // Only the rotation leaves a song; one with nowhere to go loops seamlessly.
    if (wrapped && fade_ < 0 && (playlist_ >= 2 || current_ >= playlist_)) fade_ = 0;
    const int vol = volume_.load(std::memory_order_relaxed);
    const int rate = AudioOutput::SampleRate();
    const int fadeFrames = static_cast<int>(static_cast<int64_t>(kFadeFrames) * rate / kSampleRate);
    const int gapFrames = static_cast<int>(static_cast<int64_t>(kGapFrames) * rate / kSampleRate);
    for (int i = 0; i < frames; i++) {
        int gain = 256;
        if (fade_ >= 0) {
            gain = fade_ < fadeFrames ? 256 * (fadeFrames - fade_) / fadeFrames : 0;
            if (fade_ < fadeFrames + gapFrames && ++fade_ == fadeFrames + gapFrames)
                looped_.store(true, std::memory_order_relaxed);
        }
        int v = mono_[static_cast<size_t>(i)] * gain / 256 * vol / 256;
        v = v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
        out[i * 2] = out[i * 2 + 1] = static_cast<int16_t>(v);
    }
}

void C64Music::MixerFill(void* userdata, int16_t* stereo, int frames) {
    auto* self = static_cast<C64Music*>(userdata);
    if (!self->playing_ || self->paused_ || self->songs_.empty() ||
        self->current_ >= static_cast<int>(self->songs_.size())) {
        std::memset(stereo, 0, static_cast<size_t>(frames) * 2 * sizeof(int16_t));
    } else {
        self->Fill(stereo, frames);
    }
    record_tap::Write("c64_music", AudioOutput::SampleRate(), 2, stereo,
                      frames * 2 * static_cast<int>(sizeof(int16_t)));
}

C64Sfx::~C64Sfx() { Shutdown(); }

bool C64Sfx::Init(const std::vector<uint8_t>& prg) {
    if (sourceId_ >= 0) return true;
    if (!AudioOutput::Ready()) return false;
    if (!tune_.Load(prg, AudioOutput::SampleRate())) return false;
    sourceId_ = AudioOutput::AddSource(&C64Sfx::MixerFill, this);
    return sourceId_ >= 0;
}

void C64Sfx::Shutdown() {
    if (sourceId_ >= 0) {
        AudioOutput::RemoveSource(sourceId_);
        sourceId_ = -1;
    }
}

void C64Sfx::SetVolume(float v) {
    const float clamped = v < 0.0F ? 0.0F : (v > 1.0F ? 1.0F : v);
    volume_.store(static_cast<int>(clamped * C64Music::kNormalizeGain * 256.0F), std::memory_order_relaxed);
}

void C64Sfx::Play(int song, double seconds) {
    if (sourceId_ < 0) return;
    AudioOutput::Lock();
    tune_.Start(song);
    stopIn_ = seconds > 0 ? static_cast<int>(seconds * AudioOutput::SampleRate()) : -1;
    AudioOutput::Unlock();
}

void C64Sfx::Stop() {
    if (sourceId_ < 0) return;
    AudioOutput::Lock();
    tune_.Stop();
    stopIn_ = -1;
    AudioOutput::Unlock();
}

void C64Sfx::MixerFill(void* userdata, int16_t* out, int frames) {
    auto* self = static_cast<C64Sfx*>(userdata);
    self->mono_.resize(static_cast<size_t>(frames));
    int done = 0;
    while (done < frames) {
        int n = frames - done;
        if (self->stopIn_ >= 0 && self->stopIn_ < n) n = self->stopIn_;
        self->tune_.Render(self->mono_.data() + done, n);
        done += n;
        if (self->stopIn_ >= 0 && (self->stopIn_ -= n) == 0) {
            self->tune_.Stop();
            self->stopIn_ = -1;
        }
    }
    const int vol = self->volume_.load(std::memory_order_relaxed);
    for (int i = 0; i < frames; i++) {
        int v = self->mono_[static_cast<size_t>(i)] * vol / 256;
        v = v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
        out[i * 2] = out[i * 2 + 1] = static_cast<int16_t>(v);
    }
    record_tap::Write("c64_sfx", AudioOutput::SampleRate(), 2, out,
                      frames * 2 * static_cast<int>(sizeof(int16_t)));
}
