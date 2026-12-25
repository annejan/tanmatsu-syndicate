// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// FreeSynd's Audio on fs_platform.h: a mixer of 16 channels for the game's
// VOC samples, and libADLMIDI for its XMI songs. In place of
// engine/src/sound/mixer of FreeSynd.

#pragma once

#include "fs-engine/sound/audio.h"

namespace fs_eng {

class AudioSoft final : public Audio {
public:
    static constexpr int kMaxVolume = 128;
    static constexpr int kChannelCount = 16;

    bool init(EFrequency frequency = FRQ_DEFAULT, EFormat format = FMT_DEFAULT, EChannel channels = CHN_DEFAULT,
              int chunksize = 1024) override;
    bool isInitialized() override { return initialized_; }
    bool quit() override;

    int getMaxVolume() override { return kMaxVolume; }
    void setMusicVolume(int volume) override;
    int getMusicVolume() override;
    void setSoundVolume(int volume, int channel = -1) override;
    int getSoundVolume(int channel = -1) override;
    void stopSound(int channel) override;
    std::unique_ptr<Sound> createSound() override;

    bool openFile(std::string path) override;
    void playMusic(int songNb, bool loop) override;
    void stopMusic() override;
    void pauseMusic() override;
    void resumeMusic() override;

    static void takeStats(uint32_t &mixUs, uint32_t &musicUs);

private:
    bool initialized_ = false;
};

//! A sample: unsigned 8-bit, one channel, at the rate of the VOC file.
class SoundSoft final : public Sound {
public:
    SoundSoft() = default;
    ~SoundSoft() override;
    SoundSoft(const SoundSoft &) = delete;
    SoundSoft &operator=(const SoundSoft &) = delete;

    void play(int channel, int loops = 0) const override;
    void stop(int channel) const override;
    bool setVolume(int volume) override;
    bool loadSound(uint8_t *soundData, uint32_t size) override;

private:
    uint8_t *samples_ = nullptr;
    uint32_t length_ = 0;
    uint32_t rate_ = 0;
    int repeats_ = 0;  // from the file; -1 is without end
    int volume_ = AudioSoft::kMaxVolume;
};

}  // namespace fs_eng
