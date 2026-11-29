// Akeno Gaming Hub - HTML5 runtime: sound clips and voices for HTMLAudioElement and Web Audio.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Clips are decoded once to 48 kHz stereo float: WAV (PCM 8/16/24/32 bit, float) and Ogg Vorbis
// (stb_vorbis). MP3/AAC/Opus are not decoded yet (load() returns -1 and the page sees an error
// event, as a browser without the codec would). mix() is called from the SDL audio callback.
#pragma once

#include "play/html5/web_page.hpp"

#include <functional>
#include <mutex>
#include <vector>

namespace akeno::html5
{

class AudioMixer : public AudioHost
{
  public:
    static constexpr int kRate = 48000;
    using Reader = std::function<std::optional<std::string>(const std::string &)>;
    explicit AudioMixer(Reader reader) : reader_(std::move(reader)) {}

    int load(const std::string &path) override;
    int decode(const std::uint8_t *data, std::size_t size) override;
    double duration(int clip) override;
    int play(int clip, bool loop, float volume, double offset) override;
    void stop(int voice) override;
    void volume(int voice, float volume) override;
    bool playing(int voice) override;
    double time(int voice) override;

    // Interleaved stereo float, `frames` frames, added to nothing (out is overwritten).
    void mix(float *out, int frames);
    float master = 1.0f;

  private:
    struct Clip
    {
        std::vector<float> samples; // stereo interleaved, kRate
    };
    struct Voice
    {
        int clip = -1;
        double pos = 0; // frames
        float volume = 1;
        bool loop = false, active = false;
        int generation = 0;
    };
    int add_clip(std::vector<float> samples);

    Reader reader_;
    std::mutex mutex_;
    std::vector<std::shared_ptr<Clip>> clips_;
    std::map<std::string, int> by_path_;
    std::vector<Voice> voices_;
};

// Decoders (exposed for the tests): 48 kHz stereo float, false if the format is unknown.
bool decode_wav(const std::uint8_t *data, std::size_t size, std::vector<float> &out);
bool decode_ogg(const std::uint8_t *data, std::size_t size, std::vector<float> &out);

} // namespace akeno::html5
