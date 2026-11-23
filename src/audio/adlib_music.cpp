#include "audio/adlib_music.h"
#include "audio/audio_output.h"
#include "audio/record_tap.h"

#include "core/log.h"

#include <cstring>
#include <new>

extern "C" {
#include "opl3/opl3.h"
}

namespace {

constexpr int kSampleRate = sr2mus::kOplRate;   // no resampling needed
constexpr uint32_t kTail = sr2mus::kOplRate;    // a second of decay before the loop

}  // namespace

AdlibMusic::~AdlibMusic() { Shutdown(); }

bool AdlibMusic::Init() {
    if (sourceId_ >= 0) {
        return true;
    }
    if (!AudioOutput::Ready()) {
        return false;
    }
    auto* c = new (std::nothrow) opl3_chip{};
    if (c == nullptr) {
        return false;
    }
    chip_ = c;
    OPL3_Reset(c, kSampleRate);
    sourceId_ = AudioOutput::AddSource(&AdlibMusic::MixerFill, this);
    if (sourceId_ < 0) {
        delete c;
        chip_ = nullptr;
        return false;
    }
    return true;
}

void AdlibMusic::Shutdown() {
    if (sourceId_ >= 0) {
        AudioOutput::RemoveSource(sourceId_);
        sourceId_ = -1;
    }
    if (resample_) {
        SDL_FreeAudioStream(static_cast<SDL_AudioStream*>(resample_));
        resample_ = nullptr;
    }
    delete static_cast<opl3_chip*>(chip_);
    chip_ = nullptr;
    playing_ = false;
    paused_ = false;
    songs_.clear();
    patches_.clear();
    playlist_ = 0;
    victory_ = -1;
    current_ = 0;
}

bool AdlibMusic::LoadBank(const uint8_t* data, size_t size) {
    return sr2mus::LoadPatches(data, size, patches_);
}

bool AdlibMusic::AddSong(const std::string& name, const uint8_t* data, size_t size) {
    // The win piece sits at the end of songs_, so a playlist song added after
    // it would land on the wrong side of the split.
    if (victory_ >= 0) {
        return false;
    }
    if (!BuildInto(name, data, size)) {
        return false;
    }
    playlist_++;
    return true;
}

bool AdlibMusic::SetVictorySong(const std::string& name, const uint8_t* data, size_t size) {
    if (victory_ >= 0 || !BuildInto(name, data, size)) {
        return false;
    }
    victory_ = static_cast<int>(songs_.size()) - 1;
    return true;
}

bool AdlibMusic::BuildInto(const std::string& name, const uint8_t* data, size_t size) {
    if (patches_.empty()) {
        return false;
    }
    std::vector<sr2mus::Event> events;
    uint32_t lengthTicks = 0;
    if (!sr2mus::ParseMus(data, size, events, lengthTicks)) {
        return false;
    }
    Song song;
    song.name = name;
    song.writes = sr2mus::Build(events, patches_);
    if (song.writes.empty()) {
        return false;
    }
    song.length = song.writes.back().sample + kTail;
    songs_.push_back(std::move(song));
    return true;
}

// The win piece plays once. UpdateMusic's loop check then moves back into the playlist.
void AdlibMusic::PlayVictorySong() {
    if (sourceId_ < 0 || victory_ < 0) {
        return;
    }
    AudioOutput::Lock();
    current_ = victory_;
    Rewind();
    AudioOutput::Unlock();
    playing_ = true;
    paused_ = false;
}

std::string AdlibMusic::CurrentSongName() const {
    if (current_ < 0 || current_ >= static_cast<int>(songs_.size())) {
        return "AdLib";
    }
    return songs_[static_cast<size_t>(current_)].name;
}

void AdlibMusic::Rewind() {
    next_ = 0;
    sample_ = 0;
    if (chip_ != nullptr) {
        OPL3_Reset(static_cast<opl3_chip*>(chip_), kSampleRate);
    }
}

void AdlibMusic::SetSong(int index) {
    if (playlist_ <= 0) {
        return;
    }
    const int n = playlist_;
    index = ((index % n) + n) % n;
    AudioOutput::Lock();
    current_ = index;
    Rewind();
    AudioOutput::Unlock();
}

void AdlibMusic::Play() {
    if (sourceId_ < 0 || songs_.empty()) {
        return;
    }
    if (current_ >= playlist_ && playlist_ > 0) {
        current_ = 0;      // leave the win piece; Play only starts the playlist
    }
    AudioOutput::Lock();
    Rewind();
    AudioOutput::Unlock();
    playing_ = true;
    paused_ = false;
}

void AdlibMusic::Stop() {
    if (sourceId_ < 0) {
        return;
    }
    AudioOutput::Lock();
    Rewind();
    AudioOutput::Unlock();
    playing_ = false;
    paused_ = false;
}

void AdlibMusic::Pause() {
    if (sourceId_ < 0 || !playing_ || paused_) {
        return;
    }
    paused_ = true;
}

void AdlibMusic::Resume() {
    if (sourceId_ < 0 || !playing_ || !paused_) {
        return;
    }
    paused_ = false;
}

void AdlibMusic::SetVolume(float v) {
    volume_.store(VolumeScale(v), std::memory_order_relaxed);
}

void AdlibMusic::Fill(int16_t* out, int frames) {
    const Song& song = songs_[static_cast<size_t>(current_)];
    auto* c = static_cast<opl3_chip*>(chip_);
    const int vol = volume_.load(std::memory_order_relaxed);

    for (int i = 0; i < frames; i++) {
        while (next_ < song.writes.size() && song.writes[next_].sample <= sample_) {
            OPL3_WriteReg(c, song.writes[next_].reg, song.writes[next_].value);
            next_++;
        }
        int16_t s[2] = {0, 0};
        OPL3_Generate(c, s);
        out[i * 2] = Scale(s[0], vol);
        out[i * 2 + 1] = Scale(s[1], vol);
        sample_++;
        if (sample_ >= song.length) {
            Rewind();
            looped_.store(true, std::memory_order_relaxed);
        }
    }
}

void AdlibMusic::GenOpl(void* userdata, int16_t* stereo, int frames) {
    auto* self = static_cast<AdlibMusic*>(userdata);
    if (self->chip_ == nullptr || self->songs_.empty() ||
        self->current_ >= static_cast<int>(self->songs_.size()) ||
        !self->playing_ || self->paused_) {
        std::memset(stereo, 0, static_cast<size_t>(frames) * 2 * sizeof(int16_t));
        return;
    }
    self->Fill(stereo, frames);
}

void AdlibMusic::MixerFill(void* userdata, int16_t* stereo, int frames) {
    auto* self = static_cast<AdlibMusic*>(userdata);
    AudioOutput::ResamplePull(&self->resample_, kSampleRate, &AdlibMusic::GenOpl, self,
                              stereo, frames);
    record_tap::Write("adlib_music", AudioOutput::SampleRate(), 2, stereo,
                      frames * 2 * static_cast<int>(sizeof(int16_t)));
}
