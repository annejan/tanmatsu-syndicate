// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// See audio_soft.h.

#include "audio_soft.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "adlmidi.h"
#include "fs_platform.h"

namespace fs_eng {

namespace {

// The songs are for the FM synthesizer of a Sound Blaster. It runs at half
// the output rate, which costs half the time; fill() makes up the frames
// between.
constexpr int kMusicRate = FSP_AUDIO_RATE / 2;
constexpr int kMusicBlock = 256;  // frames
// Room for several loud sounds at a time on top of the music.
constexpr int kEffectGain = 150;  // of 256
constexpr int kMusicGain = 300;   // of 256

struct Channel {
    const uint8_t *samples = nullptr;  // nullptr: free
    uint32_t length = 0;
    uint32_t position = 0;  // in samples
    uint32_t fraction = 0;  // of 65536
    uint32_t step = 0;      // 16.16
    int loops = 0;
    int volume = AudioSoft::kMaxVolume;
};

// The game's task and the audio task both use these.
std::mutex channelLock;
Channel channels[AudioSoft::kChannelCount];
int soundVolume = AudioSoft::kMaxVolume;

// The player reads a song from the card with the lock held: the audio task
// only tries the lock, and is silent meanwhile.
std::mutex musicLock;
ADL_MIDIPlayer *player;
std::atomic<bool> musicPlaying {false};
std::atomic<int> musicVolume {AudioSoft::kMaxVolume};
int16_t musicBlock[kMusicBlock * 2];
int musicUsed = kMusicBlock;  // frames of the block that were played
int16_t lastLeft, lastRight;

std::atomic<uint32_t> mixMicros {0}, musicMicros {0};

inline int16_t clip(int value) {
    return static_cast<int16_t>(std::clamp(value, -32768, 32767));
}

// Adds the song to `out`, or gives false when there is nothing to play.
void addMusic(int32_t *out, int frames) {
    if (!musicPlaying.load(std::memory_order_relaxed)) {
        lastLeft = lastRight = 0;
        return;
    }
    std::unique_lock<std::mutex> lock(musicLock, std::try_to_lock);
    if (!lock.owns_lock() || player == nullptr) {
        return;
    }
    const int gain = musicVolume.load(std::memory_order_relaxed) * kMusicGain / AudioSoft::kMaxVolume;
    for (int i = 0; i + 1 < frames; i += 2) {
        if (musicUsed >= kMusicBlock) {
            const int got = adl_play(player, kMusicBlock * 2, musicBlock);
            if (got <= 0) {
                musicPlaying.store(false, std::memory_order_relaxed);
                return;
            }
            if (got < kMusicBlock * 2) {
                memset(musicBlock + got, 0, (kMusicBlock * 2 - got) * sizeof(int16_t));
            }
            musicUsed = 0;
        }
        const int16_t left = musicBlock[musicUsed * 2], right = musicBlock[musicUsed * 2 + 1];
        musicUsed++;
        out[i * 2] += ((lastLeft + left) / 2 * gain) >> 8;
        out[i * 2 + 1] += ((lastRight + right) / 2 * gain) >> 8;
        out[i * 2 + 2] += (left * gain) >> 8;
        out[i * 2 + 3] += (right * gain) >> 8;
        lastLeft = left;
        lastRight = right;
    }
}

void addEffects(int32_t *out, int frames) {
    std::lock_guard<std::mutex> lock(channelLock);
    for (Channel &c : channels) {
        if (c.samples == nullptr) {
            continue;
        }
        const int gain = c.volume * soundVolume * kEffectGain / (AudioSoft::kMaxVolume * AudioSoft::kMaxVolume);
        for (int i = 0; i < frames; i++) {
            const int a = c.samples[c.position] - 128;
            const int b = (c.position + 1 < c.length ? c.samples[c.position + 1] : 128) - 128;
            // 16 bits, between two samples
            const int value = (a << 8) + (((b - a) * static_cast<int>(c.fraction)) >> 8);
            const int scaled = (value * gain) >> 8;
            out[i * 2] += scaled;
            out[i * 2 + 1] += scaled;
            c.fraction += c.step;
            c.position += c.fraction >> 16;
            c.fraction &= 0xFFFF;
            if (c.position >= c.length) {
                if (c.loops == 0) {
                    c.samples = nullptr;
                    break;
                }
                if (c.loops > 0) {
                    c.loops--;
                }
                c.position = 0;
            }
        }
    }
}

// Called by the audio task.
void fill(int16_t *samples, int frames) {
    static int32_t sum[512 * 2];
    while (frames > 0) {
        const int count = std::min(frames, 512);
        memset(sum, 0, static_cast<size_t>(count) * 2 * sizeof(int32_t));
        const uint32_t start = fsp_micros();
        addMusic(sum, count);
        const uint32_t middle = fsp_micros();
        addEffects(sum, count);
        for (int i = 0; i < count * 2; i++) {
            samples[i] = clip(sum[i]);
        }
        musicMicros += middle - start;
        mixMicros += fsp_micros() - middle;
        samples += count * 2;
        frames -= count;
    }
}

}  // namespace

void AudioSoft::takeStats(uint32_t &mixUs, uint32_t &musicUs) {
    mixUs = mixMicros.exchange(0);
    musicUs = musicMicros.exchange(0);
}

bool AudioSoft::init(EFrequency, EFormat, EChannel, int) {
    if (initialized_) {
        return true;
    }
    {
        std::lock_guard<std::mutex> lock(musicLock);
        player = adl_init(kMusicRate);
        if (player != nullptr) {
            adl_switchEmulator(player, ADLMIDI_EMU_DOSBOX);
            adl_setNumChips(player, 1);
            // The instruments of Syndicate's SAMPLE.AD.
            if (adl_setBank(player, 19) < 0) {
                fsp_printf("ERROR: no instruments for the music: %s\n", adl_errorInfo(player));
            }
            adl_setRunAtPcmRate(player, 1);
        } else {
            fsp_printf("ERROR: no music: %s\n", adl_errorString());
        }
    }
    if (!fsp_audio_start(fill)) {
        return false;
    }
    initialized_ = true;
    return true;
}

bool AudioSoft::quit() {
    if (!initialized_) {
        return false;
    }
    initialized_ = false;
    musicPlaying = false;
    fsp_audio_stop();
    std::lock_guard<std::mutex> lock(musicLock);
    if (player != nullptr) {
        adl_close(player);
        player = nullptr;
    }
    return true;
}

void AudioSoft::setMusicVolume(int volume) {
    musicVolume = std::clamp(volume, 0, kMaxVolume);
}

int AudioSoft::getMusicVolume() {
    return initialized_ ? musicVolume.load() : -1;
}

void AudioSoft::setSoundVolume(int volume, int channel) {
    volume = std::clamp(volume, 0, kMaxVolume);
    std::lock_guard<std::mutex> lock(channelLock);
    if (channel < 0) {
        soundVolume = volume;
    } else if (channel < kChannelCount) {
        channels[channel].volume = volume;
    }
}

int AudioSoft::getSoundVolume(int channel) {
    if (!initialized_) {
        return -1;
    }
    std::lock_guard<std::mutex> lock(channelLock);
    return channel >= 0 && channel < kChannelCount ? channels[channel].volume : soundVolume;
}

void AudioSoft::stopSound(int channel) {
    std::lock_guard<std::mutex> lock(channelLock);
    for (int i = 0; i < kChannelCount; i++) {
        if (channel < 0 || channel == i) {
            channels[i].samples = nullptr;
        }
    }
}

std::unique_ptr<Sound> AudioSoft::createSound() {
    return std::make_unique<SoundSoft>();
}

bool AudioSoft::openFile(std::string path) {
    musicPlaying = false;
    std::lock_guard<std::mutex> lock(musicLock);
    if (player == nullptr) {
        return false;
    }
    if (adl_openFile(player, path.c_str()) < 0) {
        fsp_printf("ERROR: could not open the music file %s: %s\n", path.c_str(), adl_errorInfo(player));
        return false;
    }
    return true;
}

void AudioSoft::playMusic(int songNb, bool loop) {
    musicPlaying = false;
    {
        std::lock_guard<std::mutex> lock(musicLock);
        if (player == nullptr) {
            return;
        }
        adl_setLoopEnabled(player, loop ? 1 : 0);
        adl_selectSongNum(player, songNb);
        musicUsed = kMusicBlock;
    }
    musicPlaying = true;
}

void AudioSoft::stopMusic() {
    musicPlaying = false;
}

void AudioSoft::pauseMusic() {
    musicPlaying = false;
}

void AudioSoft::resumeMusic() {
    musicPlaying = true;
}

// Samples

SoundSoft::~SoundSoft() {
    {
        std::lock_guard<std::mutex> lock(channelLock);
        for (Channel &c : channels) {
            if (samples_ != nullptr && c.samples == samples_) {
                c.samples = nullptr;
            }
        }
    }
    free(samples_);
}

void SoundSoft::play(int channel, int loops) const {
    if (samples_ == nullptr || length_ == 0) {
        return;
    }
    std::lock_guard<std::mutex> lock(channelLock);
    if (channel < 0 || channel >= AudioSoft::kChannelCount) {
        channel = 0;  // the first one, when all are busy
        for (int i = 0; i < AudioSoft::kChannelCount; i++) {
            if (channels[i].samples == nullptr) {
                channel = i;
                break;
            }
        }
    }
    Channel &c = channels[channel];
    c.samples = samples_;
    c.length = length_;
    c.position = 0;
    c.fraction = 0;
    c.step = static_cast<uint32_t>((static_cast<uint64_t>(rate_) << 16) / FSP_AUDIO_RATE);
    c.loops = loops != 0 ? loops : repeats_;
    c.volume = volume_;
}

void SoundSoft::stop(int channel) const {
    std::lock_guard<std::mutex> lock(channelLock);
    for (int i = 0; i < AudioSoft::kChannelCount; i++) {
        if (channel < 0 || channel == i) {
            channels[i].samples = nullptr;
        }
    }
}

bool SoundSoft::setVolume(int volume) {
    volume_ = std::clamp(volume, 0, AudioSoft::kMaxVolume);
    return true;
}

// A Creative Voice File: a header, then blocks of a type byte and a length
// of three bytes. The game's samples are 8-bit without compression.
bool SoundSoft::loadSound(uint8_t *data, uint32_t size) {
    if (size < 26 || memcmp(data, "Creative Voice File", 19) != 0) {
        fsp_printf("ERROR: a sound of %u bytes is not a VOC file\n", static_cast<unsigned>(size));
        return false;
    }
    uint8_t *samples = static_cast<uint8_t *>(malloc(size));
    if (samples == nullptr) {
        return false;
    }
    uint32_t length = 0, rate = 0;
    int repeats = 0;
    uint32_t pos = data[20] | (data[21] << 8);
    while (pos + 4 <= size && data[pos] != 0) {
        const uint8_t type = data[pos];
        uint32_t blockLength = data[pos + 1] | (data[pos + 2] << 8) | (static_cast<uint32_t>(data[pos + 3]) << 16);
        const uint8_t *block = data + pos + 4;
        blockLength = std::min(blockLength, size - pos - 4);
        if (type == 1 && blockLength > 2) {  // sound: rate, codec, samples
            if (block[1] != 0) {
                fsp_printf("ERROR: a sound uses VOC codec %d\n", block[1]);
                break;
            }
            if (rate == 0) {
                rate = 1000000u / (256u - block[0]);
            }
            memcpy(samples + length, block + 2, blockLength - 2);
            length += blockLength - 2;
        } else if (type == 2) {  // more of the same
            memcpy(samples + length, block, blockLength);
            length += blockLength;
        } else if (type == 6 && blockLength >= 2) {
            // A repeat. In the game's files it is around the whole sound.
            const int count = block[0] | (block[1] << 8);
            repeats = count == 0xFFFF ? -1 : count;
        }
        // Silence, markers and texts do not matter for an effect.
        pos += 4 + blockLength;
    }
    if (length == 0 || rate == 0) {
        free(samples);
        fsp_printf("ERROR: a sound of %u bytes has no samples\n", static_cast<unsigned>(size));
        return false;
    }
    free(samples_);
    uint8_t *fitted = static_cast<uint8_t *>(realloc(samples, length));
    samples_ = fitted != nullptr ? fitted : samples;
    length_ = length;
    rate_ = rate;
    // The bips of the intro go on until the next sound. The applause of 6.7
    // seconds has 99 repeats too, but nothing stops it after the film.
    repeats_ = length < rate ? repeats : 0;
    return true;
}

}  // namespace fs_eng
