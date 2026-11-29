// Akeno Gaming Hub - HTML5 runtime: sound clips and voices (see audio_mixer.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/html5/audio_mixer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#pragma GCC diagnostic pop
#undef L
#undef R
#undef C

namespace akeno::html5
{

namespace
{

constexpr int kSlots = 256;

// Linear resampling of interleaved `channels` to 48 kHz stereo.
void to_stereo_48k(const std::vector<float> &in, int channels, int rate, std::vector<float> &out)
{
    out.clear();
    if (channels < 1 || rate < 1000 || in.empty())
        return;
    const std::size_t frames = in.size() / channels;
    const double step = static_cast<double>(rate) / AudioMixer::kRate;
    const std::size_t out_frames = static_cast<std::size_t>(frames / step);
    out.resize(out_frames * 2);
    for (std::size_t i = 0; i < out_frames; ++i)
    {
        const double src = i * step;
        const std::size_t a = static_cast<std::size_t>(src);
        const std::size_t b = std::min(a + 1, frames - 1);
        const float t = static_cast<float>(src - a);
        for (int c = 0; c < 2; ++c)
        {
            const int ch = channels == 1 ? 0 : c;
            out[i * 2 + c] = in[a * channels + ch] * (1 - t) + in[b * channels + ch] * t;
        }
    }
}

std::uint32_t le32(const std::uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24); }
std::uint16_t le16(const std::uint8_t *p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

} // namespace

bool decode_wav(const std::uint8_t *data, std::size_t size, std::vector<float> &out)
{
    if (size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0)
        return false;
    int format = 0, channels = 0, rate = 0, bits = 0;
    const std::uint8_t *pcm = nullptr;
    std::size_t pcm_size = 0;
    for (std::size_t at = 12; at + 8 <= size;)
    {
        const std::uint32_t len = le32(data + at + 4);
        const std::uint8_t *body = data + at + 8;
        const std::size_t avail = std::min<std::size_t>(len, size - at - 8);
        if (std::memcmp(data + at, "fmt ", 4) == 0 && avail >= 16)
        {
            format = le16(body);
            channels = le16(body + 2);
            rate = static_cast<int>(le32(body + 4));
            bits = le16(body + 14);
            if (format == 0xFFFE && avail >= 26)
                format = le16(body + 24); // WAVE_FORMAT_EXTENSIBLE: sub-format
        }
        else if (std::memcmp(data + at, "data", 4) == 0)
        {
            pcm = body;
            pcm_size = avail;
        }
        at += 8 + len + (len & 1);
    }
    if (!pcm || channels < 1 || channels > 8 || (format != 1 && format != 3))
        return false;
    const int bytes = bits / 8;
    if (bytes < 1 || bytes > 4 || (format == 3 && bytes != 4))
        return false;
    std::vector<float> samples(pcm_size / bytes);
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const std::uint8_t *p = pcm + i * bytes;
        float v = 0;
        if (format == 3)
        {
            std::uint32_t u = le32(p);
            std::memcpy(&v, &u, 4);
        }
        else if (bytes == 1)
            v = (p[0] - 128) / 128.f;
        else if (bytes == 2)
            v = static_cast<std::int16_t>(le16(p)) / 32768.f;
        else if (bytes == 3)
            v = static_cast<float>(static_cast<std::int32_t>((p[0] << 8) | (p[1] << 16) | (static_cast<std::uint32_t>(p[2]) << 24)) / 2147483648.0);
        else
            v = static_cast<float>(static_cast<std::int32_t>(le32(p)) / 2147483648.0);
        samples[i] = v;
    }
    to_stereo_48k(samples, channels, rate, out);
    return !out.empty();
}

bool decode_ogg(const std::uint8_t *data, std::size_t size, std::vector<float> &out)
{
    if (size < 4 || std::memcmp(data, "OggS", 4) != 0)
        return false;
    int channels = 0, rate = 0;
    short *pcm = nullptr;
    const int frames = stb_vorbis_decode_memory(data, static_cast<int>(size), &channels, &rate, &pcm);
    if (frames <= 0 || !pcm)
        return false;
    std::vector<float> samples(static_cast<std::size_t>(frames) * channels);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = pcm[i] / 32768.f;
    std::free(pcm);
    to_stereo_48k(samples, channels, rate, out);
    return !out.empty();
}

int AudioMixer::add_clip(std::vector<float> samples)
{
    std::lock_guard lock(mutex_);
    auto clip = std::make_shared<Clip>();
    clip->samples = std::move(samples);
    clips_.push_back(std::move(clip));
    return static_cast<int>(clips_.size()) - 1;
}

int AudioMixer::decode(const std::uint8_t *data, std::size_t size)
{
    std::vector<float> samples;
    if (!decode_wav(data, size, samples) && !decode_ogg(data, size, samples))
        return -1;
    return add_clip(std::move(samples));
}

int AudioMixer::load(const std::string &path)
{
    {
        std::lock_guard lock(mutex_);
        if (auto it = by_path_.find(path); it != by_path_.end())
            return it->second;
    }
    auto bytes = reader_ ? reader_(path) : std::nullopt;
    if (!bytes)
        return -1;
    const int id = decode(reinterpret_cast<const std::uint8_t *>(bytes->data()), bytes->size());
    if (id >= 0)
    {
        std::lock_guard lock(mutex_);
        by_path_[path] = id;
    }
    return id;
}

double AudioMixer::duration(int clip)
{
    std::lock_guard lock(mutex_);
    if (clip < 0 || clip >= static_cast<int>(clips_.size()))
        return 0;
    return clips_[clip]->samples.size() / 2.0 / kRate;
}

int AudioMixer::play(int clip, bool loop, float volume, double offset)
{
    std::lock_guard lock(mutex_);
    if (clip < 0 || clip >= static_cast<int>(clips_.size()))
        return -1;
    if (voices_.empty())
        voices_.resize(kSlots);
    int slot = -1;
    for (int i = 0; i < kSlots; ++i)
        if (!voices_[i].active)
        {
            slot = i;
            break;
        }
    if (slot < 0)
        return -1;
    Voice &v = voices_[slot];
    v.clip = clip;
    v.pos = std::max(0.0, offset) * kRate;
    v.volume = std::clamp(volume, 0.f, 1.f);
    v.loop = loop;
    v.active = true;
    v.generation = (v.generation + 1) & 0xFFFFF;
    return slot | (v.generation << 8);
}

#define VOICE(id)                                                                                                      \
    std::lock_guard lock(mutex_);                                                                                      \
    const int slot = (id) & 0xFF;                                                                                      \
    if ((id) < 0 || slot >= static_cast<int>(voices_.size()) || voices_[slot].generation != ((id) >> 8))

void AudioMixer::stop(int voice)
{
    VOICE(voice) return;
    voices_[slot].active = false;
}

void AudioMixer::volume(int voice, float volume)
{
    VOICE(voice) return;
    voices_[slot].volume = std::clamp(volume, 0.f, 1.f);
}

bool AudioMixer::playing(int voice)
{
    VOICE(voice) return false;
    return voices_[slot].active;
}

double AudioMixer::time(int voice)
{
    VOICE(voice) return 0;
    return voices_[slot].pos / kRate;
}

void AudioMixer::mix(float *out, int frames)
{
    std::fill(out, out + frames * 2, 0.f);
    std::lock_guard lock(mutex_);
    for (Voice &v : voices_)
    {
        if (!v.active)
            continue;
        const auto &s = clips_[v.clip]->samples;
        const std::size_t total = s.size() / 2;
        if (total == 0)
        {
            v.active = false;
            continue;
        }
        const float g = v.volume * master;
        for (int i = 0; i < frames; ++i)
        {
            std::size_t p = static_cast<std::size_t>(v.pos);
            if (p >= total)
            {
                if (!v.loop)
                {
                    v.active = false;
                    break;
                }
                v.pos = 0;
                p = 0;
            }
            out[i * 2] += s[p * 2] * g;
            out[i * 2 + 1] += s[p * 2 + 1] * g;
            v.pos += 1;
        }
    }
    for (int i = 0; i < frames * 2; ++i)
        out[i] = std::clamp(out[i], -1.f, 1.f);
}

} // namespace akeno::html5
