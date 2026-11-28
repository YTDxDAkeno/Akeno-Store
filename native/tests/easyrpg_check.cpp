// Akeno Gaming Hub - host checks for the integrated EasyRPG runtime's codecs and code pages.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built and run by `native/tools/easyrpg.sh check` against the host archive, with the
// Player's own flags: real OGG Vorbis and MP3 decodes through the Player's AudioDecoder
// (with the speexdsp resampler to 44.1 kHz) and code-page conversion through liblcf.
#include "audio_decoder.h"
#include "filesystem_stream.h"
#include "input_buttons.h"
#include "keys.h"

#include <lcf/encoder.h>
#include <lcf/reader_util.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

static int failures = 0, checks = 0;

static void check(bool ok, const std::string &what)
{
    ++checks;
    if (!ok)
    {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

// Decodes a whole file to 44.1 kHz stereo S16 and measures length and pitch of the tone.
static void decode_tone(const std::string &path, const char *label)
{
    auto *buffer = new std::filebuf();
    if (!buffer->open(path, std::ios::in | std::ios::binary))
    {
        delete buffer;
        check(false, std::string(label) + ": cannot open " + path);
        return;
    }
    Filesystem_Stream::InputStream stream(buffer, path);
    auto decoder = AudioDecoder::Create(stream, true);
    check(decoder != nullptr, std::string(label) + ": a decoder for the file");
    if (!decoder)
        return;
    check(decoder->Open(std::move(stream)), std::string(label) + ": Open");
    decoder->SetLooping(false);
    decoder->SetFormat(44100, AudioDecoder::Format::S16, 2);
    int frequency = 0, channels = 0;
    AudioDecoder::Format format;
    decoder->GetFormat(frequency, format, channels);
    check(frequency == 44100 && channels == 2 && format == AudioDecoder::Format::S16,
          std::string(label) + ": output 44100 Hz S16 stereo (got " + std::to_string(frequency) + " Hz, " +
              std::to_string(channels) + " ch)");
    std::vector<int16_t> samples;
    std::vector<uint8_t> chunk(8192);
    for (int guard = 0; guard < 10000 && !decoder->IsFinished(); ++guard)
    {
        const int got = decoder->Decode(chunk.data(), static_cast<int>(chunk.size()));
        if (got <= 0)
            break;
        const auto *s = reinterpret_cast<const int16_t *>(chunk.data());
        samples.insert(samples.end(), s, s + got / 2);
    }
    const std::size_t frames = samples.size() / 2;
    // Rising zero crossings of the left channel over the middle of the tone give its pitch.
    int crossings = 0;
    double peak = 0;
    const std::size_t from = frames / 4, to = frames * 3 / 4;
    for (std::size_t i = from + 1; i < to; ++i)
    {
        if (samples[2 * (i - 1)] < 0 && samples[2 * i] >= 0)
            ++crossings;
        peak = std::max(peak, std::fabs(static_cast<double>(samples[2 * i])));
    }
    const double seconds = static_cast<double>(to - from) / 44100.0;
    const double pitch = seconds > 0 ? crossings / seconds : 0;
    std::printf("%s: %zu frames (%.2f s), %.1f Hz, peak %.0f\n", label, frames, frames / 44100.0, pitch, peak);
    check(frames > 44100 * 0.9 && frames < 44100 * 1.2, std::string(label) + ": about one second at 44.1 kHz");
    check(std::fabs(pitch - 440) < 8, std::string(label) + ": the 440 Hz tone (got " + std::to_string(pitch) + ")");
    check(peak > 2000, std::string(label) + ": audible level");
}

static std::string to_utf8(const std::string &bytes, const char *encoding)
{
    return lcf::ReaderUtil::Recode(bytes, encoding);
}

static std::string from_utf8(const std::string &text, const char *encoding)
{
    std::string out = text;
    lcf::Encoder encoder(encoding);
    encoder.Decode(out); // liblcf: Decode = UTF-8 -> the game's code page
    return out;
}

static void code_pages()
{
    // Japanese (Shift_JIS / CP932): "日本語のゲーム", NEC row 13 "①", IBM extension "髙", CP932's "～".
    const std::string sjis = "\x93\xfa\x96\x7b\x8c\xea\x82\xcc\x83\x51\x81\x5b\x83\x80\x87\x40\xfb\xfc\x81\x60";
    const std::string jp = "日本語のゲーム①髙～";
    check(lcf::Encoder("932").IsOk(), "932: encoder available without ICU");
    check(to_utf8(sjis, "932") == jp, "932: Shift_JIS to UTF-8 (got " + to_utf8(sjis, "932") + ")");
    check(to_utf8(sjis, "ibm-943_P15A-2003") == jp, "932: ICU name ibm-943_P15A-2003");
    check(from_utf8(jp, "932") == sjis, "932: UTF-8 back to Shift_JIS");
    check(to_utf8("\\", "932") == "\\", "932: 0x5C stays a backslash (message escape)");
    check(to_utf8("\xb1\xb2", "932") == "ｱｲ", "932: half-width katakana");
    // Korean (CP949 / UHC): "한국어" and the UHC-only syllable "똠" (0x8C 0x63).
    check(to_utf8("\xc7\xd1\xb1\xb9\xbe\xee\x8c\x63", "949") == "한국어똠", "949: to UTF-8");
    check(from_utf8("한국어똠", "949") == "\xc7\xd1\xb1\xb9\xbe\xee\x8c\x63", "949: back");
    // Simplified Chinese (CP936 / GBK): "中文游戏"; Traditional (CP950 / Big5): "中文遊戲".
    check(to_utf8("\xd6\xd0\xce\xc4\xd3\xce\xcf\xb7", "936") == "中文游戏", "936: to UTF-8");
    check(from_utf8("中文游戏", "936") == "\xd6\xd0\xce\xc4\xd3\xce\xcf\xb7", "936: back");
    check(to_utf8("\xa4\xa4\xa4\xe5\xb9\x43\xc0\xb8", "950") == "中文遊戲", "950: to UTF-8");
    check(from_utf8("中文遊戲", "950") == "\xa4\xa4\xa4\xe5\xb9\x43\xc0\xb8", "950: back");
    // Single-byte code pages: Western (1252) and Cyrillic (1251).
    check(to_utf8("Caf\xe9 \x80", "1252") == "Café €", "1252: to UTF-8");
    check(from_utf8("Café €", "1252") == "Caf\xe9 \x80", "1252: back");
    check(to_utf8("\xcf\xf0\xe8\xe2\xe5\xf2", "1251") == "Привет", "1251: to UTF-8");
    check(from_utf8("Привет", "1251") == "\xcf\xf0\xe8\xe2\xe5\xf2", "1251: back");
    // Not representable: substituted, never dropped silently.
    check(from_utf8("a한b", "1252") == "a?b", "1252: unrepresentable becomes ?");

    // Detection without ICU: the right code page comes first, windows-1252 stays as fallback.
    const auto first = [](const std::string &text) {
        auto list = lcf::ReaderUtil::DetectEncodings(text);
        return list.empty() ? std::string() : list.front();
    };
    const std::string jp_text = "\x83\x5c\x83\x74\x83\x67\x82\xf0\x8e\x6e\x82\xdf\x82\xe9 " + sjis; // ソフトを始める
    check(first(jp_text) == "932", "detect: Japanese (got " + first(jp_text) + ")");
    check(first("\xc7\xd1\xb1\xb9\xbe\xee \xb0\xd4\xc0\xd3\xc0\xbb \xbd\xc3\xc0\xdb") == "949",
          "detect: Korean (got " + first("\xc7\xd1\xb1\xb9\xbe\xee \xb0\xd4\xc0\xd3\xc0\xbb \xbd\xc3\xc0\xdb") + ")");
    const std::string zh_s = "\xbf\xaa\xca\xbc\xd3\xce\xcf\xb7 \xb1\xa3\xb4\xe6 \xbd\xe1\xca\xf8 \xce\xd2\xb5\xc4"; // 开始游戏 保存 结束 我的
    check(first(zh_s) == "936", "detect: Simplified Chinese (got " + first(zh_s) + ")");
    const std::string zh_t = "\xb6\x7d\xa9\x6c\xb9\x43\xc0\xb8 \xc0\x78\xa6\x73 \xb5\xb2\xa7\xf4 \xa7\xda\xaa\xba"; // 開始遊戲 儲存 結束 我的
    check(first(zh_t) == "950", "detect: Traditional Chinese (got " + first(zh_t) + ")");
    const std::string ru = "\xcd\xee\xe2\xe0\xff \xe8\xe3\xf0\xe0 \xc7\xe0\xe3\xf0\xf3\xe7\xe8\xf2\xfc"; // Новая игра Загрузить
    check(first(ru) == "1251", "detect: Russian (got " + first(ru) + ")");
    check(first("Neues Spiel f\xfcr M\xfcller") == "1252", "detect: German stays 1252");
    check(first("New Game") == "1252", "detect: ASCII is 1252");
    const auto all = lcf::ReaderUtil::DetectEncodings(jp_text);
    check(!all.empty() && all.back() == "1252", "detect: 1252 is always the last candidate");
}

// The DualSense layout of akeno_input_buttons.cpp (SDL game controller names).
static void controller_layout()
{
    using namespace Input;
    const ButtonMappingArray map = GetDefaultButtonMappings();
    const auto has = [&](InputButton button, Keys::InputKey key) { return map.Has({button, key}); };
    check(has(DECISION, Keys::JOY_A), "pad: Cross confirms");
    check(has(CANCEL, Keys::JOY_B), "pad: Circle cancels");
    check(has(CANCEL, Keys::JOY_Y), "pad: Triangle opens the menu (cancel)");
    check(has(SHIFT, Keys::JOY_X) && !has(CANCEL, Keys::JOY_X), "pad: Square is shift, not cancel");
    check(has(PAGE_UP, Keys::JOY_SHOULDER_LEFT) && has(PAGE_DOWN, Keys::JOY_SHOULDER_RIGHT), "pad: L1/R1 page");
    check(has(SETTINGS_MENU, Keys::JOY_START), "pad: Options opens the EasyRPG settings");
    check(has(RESET, Keys::JOY_BACK) && has(RESET, Keys::JOY_TOUCH), "pad: Create/touchpad reset (held)");
    check(!has(DEBUG_MENU, Keys::JOY_LTRIGGER_FULL) && !has(DEBUG_ABORT_EVENT, Keys::JOY_SHOULDER_LEFT) &&
              !has(TOGGLE_FPS, Keys::JOY_SHOULDER_RIGHT),
          "pad: no debug or FPS functions on the pad");
    check(has(UP, Keys::JOY_DPAD_UP) && has(UP, Keys::JOY_LSTICK_UP) && has(DECISION, Keys::RETURN),
          "pad: d-pad and stick move; the keyboard still works");
}

int main(int argc, char **argv)
{
    const std::string fixtures = argc > 1 ? argv[1] : "native/tests/fixtures";
    decode_tone(fixtures + "/audio/tone440-22k.ogg", "OGG Vorbis 22.05 kHz mono");
    decode_tone(fixtures + "/audio/tone440-48k.mp3", "MP3 48 kHz stereo");
    if (argc > 2)
        decode_tone(argv[2], "extra file");
    code_pages();
    controller_layout();
    std::printf("easyrpg: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
