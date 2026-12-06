// SPDX-License-Identifier: GPL-2.0-or-later
// s3eSound (PCM channels) + s3eAudio (MP3 music) on one SDL audio device (44.1 kHz, stereo, s16).
// Semantics and enum values: docs/kb/api/s3eSound.md and docs/kb/api/s3eAudio.md (official Marmalade
// doxygen snapshots). The game imports no s3eSoundChannelRegister/s3eAudioRegister, so no END_SAMPLE /
// STOP callbacks are generated.
#include <filesystem>
#include <SDL.h>

#define MINIMP3_IMPLEMENTATION
#include <minimp3/minimp3.h>
#include <minimp3/minimp3_ex.h>

#include <algorithm>
#include <cstdlib>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "emu.h"
#include "host.h"
#include "log.h"
#include "mods.h"
#include "perf.h"

namespace s3e {

bool FileReadAll(const std::string& path, std::vector<uint8_t>* out);  // hle/file.cpp

namespace {
constexpr int kOutRate = 44100;
constexpr int kChannels = 16;
constexpr int32_t kMaxVolume = 0x100;   // S3E_SOUND_MAX_VOLUME / S3E_AUDIO_MAX_VOLUME
constexpr int32_t kDefaultFreq = 11000; // S3E_SOUND_DEFAULT_FREQ default (official)

struct SoundChannel {
    const int16_t* data = nullptr;  // guest memory (host view); valid while the game keeps it
    uint32_t num = 0, loopfrom = 0;
    int32_t repeat = 0;             // 0 = forever, n = plays left
    double pos = 0;
    int32_t rate = kDefaultFreq, volume = kMaxVolume, uservar = 0;
    bool playing = false, paused = false;
};

struct Music {
    std::shared_ptr<std::vector<int16_t>> pcm;  // interleaved stereo at kOutRate
    size_t pos = 0;                             // in frames
    uint32_t repeat = 1;                        // 0 = forever
    bool playing = false, paused = false, loading = false;
    uint32_t generation = 0;
};

// Sound of the TV video (hle/tv_video.cpp): plays once, its position is the video clock.
struct Extra {
    std::shared_ptr<std::vector<int16_t>> pcm;  // interleaved stereo at kOutRate
    size_t pos = 0;
    bool playing = false, ended = false;
};

SDL_AudioDeviceID g_dev = 0;
std::mutex g_mu;  // guards everything below (mixer runs on the SDL audio thread)
SoundChannel g_ch[kChannels];
Music g_music;
Extra g_extra;
int32_t g_sound_volume = kMaxVolume, g_audio_volume = kMaxVolume;

inline int16_t Clamp16(int32_t v) { return static_cast<int16_t>(std::clamp(v, -32768, 32767)); }

void Mix(void*, Uint8* stream, int len) {
    int16_t* out = reinterpret_cast<int16_t*>(stream);
    int frames = len / 4;
    std::vector<int32_t> acc(static_cast<size_t>(frames) * 2, 0);
    {
        std::lock_guard<std::mutex> lk(g_mu);
        for (auto& c : g_ch) {
            if (!c.playing || c.paused || !c.data || !c.num) continue;
            double step = static_cast<double>(c.rate) / kOutRate;
            int32_t vol = c.volume * g_sound_volume / kMaxVolume;
            for (int f = 0; f < frames && c.playing; ++f) {
                int32_t s = c.data[static_cast<uint32_t>(c.pos)] * vol / kMaxVolume;
                acc[2 * f] += s;
                acc[2 * f + 1] += s;
                c.pos += step;
                if (c.pos >= c.num) {
                    if (c.repeat == 1) {
                        c.playing = false;
                    } else {
                        if (c.repeat > 1) c.repeat--;
                        c.pos = c.loopfrom < c.num ? c.loopfrom : 0;
                    }
                }
            }
        }
        Extra& x = g_extra;
        if (x.playing && x.pcm) {
            const auto& p = *x.pcm;
            const size_t total = p.size() / 2;
            for (int f = 0; f < frames && x.playing; ++f) {
                acc[2 * f] += p[2 * x.pos] * g_sound_volume / kMaxVolume;
                acc[2 * f + 1] += p[2 * x.pos + 1] * g_sound_volume / kMaxVolume;
                if (++x.pos >= total) x.playing = false, x.ended = true;
            }
        }
        Music& m = g_music;
        // the TV video's sound replaces the music while it plays (the music waits where it was)
        if (m.playing && !m.paused && m.pcm && !g_extra.playing) {
            const auto& p = *m.pcm;
            size_t total = p.size() / 2;
            for (int f = 0; f < frames && m.playing; ++f) {
                acc[2 * f] += p[2 * m.pos] * g_audio_volume / kMaxVolume;
                acc[2 * f + 1] += p[2 * m.pos + 1] * g_audio_volume / kMaxVolume;
                if (++m.pos >= total) {
                    m.pos = 0;
                    if (m.repeat == 1) m.playing = false;
                    else if (m.repeat > 1) m.repeat--;
                }
            }
        }
    }
    int32_t peak = 0;
    for (int i = 0; i < frames * 2; ++i) {
        out[i] = Clamp16(acc[static_cast<size_t>(i)]);
        peak = std::max(peak, std::abs(static_cast<int32_t>(out[i])));
    }
    {
        int n = 0;
        for (const auto& ch : g_ch) n += ch.playing && !ch.paused;
        g_perf_sound_channels = n;
        g_perf_music = g_music.playing ? (g_music.pcm ? 2 : 1) : 0;
        g_perf_audio_peak = peak;
    }
    // Diagnostics: output peak every ~5 s.
    static int blocks = 0;
    static int32_t window_peak = 0;
    window_peak = std::max(window_peak, peak);
    if (++blocks * frames >= 5 * kOutRate) {
        LOGI("audio", "mixer peak %d (music %s, vol music %d / sound %d)", window_peak,
             g_music.playing ? (g_music.pcm ? "playing" : "decoding") : "off", g_audio_volume, g_sound_volume);
        blocks = 0;
        window_peak = 0;
    }
    // S3E_MUTE=1 (automated test runs): everything is mixed and measured as usual, the device gets
    // silence. Not a volume control: the game's volume stays pinned at 100% (NOTES.md).
    static const bool mute = [] {
        const char* e = SDL_getenv("S3E_MUTE");
        return e && *e && *e != '0';
    }();
    if (mute) SDL_memset(stream, 0, static_cast<size_t>(len));
}

bool EnsureDevice() {
    if (g_dev) return true;
    SDL_AudioSpec want{}, have{};
    want.freq = kOutRate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = Mix;
    g_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!g_dev) {
        LOGE("audio", "SDL_OpenAudioDevice: %s", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(g_dev, 0);
    LOGI("audio", "output %d Hz, %d ch", have.freq, have.channels);
    return true;
}

// Decode an MP3 to interleaved stereo s16 at kOutRate (linear resampling).
std::shared_ptr<std::vector<int16_t>> DecodeMp3(const std::vector<uint8_t>& file) {
    mp3dec_t dec;
    mp3dec_file_info_t info{};
    if (mp3dec_load_buf(&dec, file.data(), file.size(), &info, nullptr, nullptr) || !info.samples) return nullptr;
    int ch = info.channels, hz = info.hz;
    size_t in_frames = info.samples / static_cast<size_t>(ch);
    double ratio = static_cast<double>(hz) / kOutRate;
    size_t out_frames = static_cast<size_t>(in_frames / ratio);
    auto out = std::make_shared<std::vector<int16_t>>(out_frames * 2);
    for (size_t f = 0; f < out_frames; ++f) {
        double src = f * ratio;
        size_t i0 = static_cast<size_t>(src);
        size_t i1 = std::min(i0 + 1, in_frames - 1);
        double t = src - static_cast<double>(i0);
        for (int c = 0; c < 2; ++c) {
            int sc = ch == 1 ? 0 : c;
            double a = info.buffer[i0 * ch + sc], b = info.buffer[i1 * ch + sc];
            (*out)[2 * f + c] = static_cast<int16_t>(a + (b - a) * t);
        }
    }
    std::free(info.buffer);
    return out;
}
}  // namespace

void AudioExtraSet(std::shared_ptr<std::vector<int16_t>> pcm) {
    EnsureDevice();
    std::lock_guard<std::mutex> lk(g_mu);
    g_extra = Extra{};
    g_extra.pcm = std::move(pcm);
    g_extra.ended = !g_extra.pcm || g_extra.pcm->size() < 2;
}

void AudioExtraPlay(bool on) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_extra.playing = on && g_extra.pcm && !g_extra.ended;
}

// Seconds played; *ended once the end was reached.
double AudioExtraSeconds(bool* ended) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (ended) *ended = g_extra.ended;
    return static_cast<double>(g_extra.pos) / kOutRate;
}

int AudioOutRate() { return kOutRate; }

void AudioSetPaused(bool paused) {
    if (g_dev) SDL_PauseAudioDevice(g_dev, paused ? 1 : 0);
}

// ------------------------------------------------------------------------------------------ s3eSound
// int32 s3eSoundGetInt(s3eSoundProperty): VOLUME 0, OUTPUT_FREQ 1, DEFAULT_FREQ 2, NUM_CHANNELS 3,
// USED_CHANNELS 4, AVAILABLE 5, VOLUME_DEFAULT 6, STEREO_ENABLED 7
HLE(s3eSoundGetInt) {
    EnsureDevice();
    std::lock_guard<std::mutex> lk(g_mu);
    switch (c.u(0)) {
        case 0: return static_cast<uint32_t>(g_sound_volume);
        case 1: return kOutRate;
        case 2: return kDefaultFreq;
        case 3: return kChannels;
        case 4: {
            uint32_t mask = 0;
            for (int i = 0; i < kChannels; ++i)
                if (g_ch[i].playing || g_ch[i].paused) mask |= 1u << i;
            return mask;
        }
        case 5: return g_dev ? 1 : 0;
        case 6: return kMaxVolume;
        case 7: return 1;
        default: return static_cast<uint32_t>(-1);
    }
}

HLE(s3eSoundSetInt) {
    LOGI("audio", "s3eSoundSetInt(%u, %d)", c.u(0), c.i(1));
    std::lock_guard<std::mutex> lk(g_mu);
    // Master sound volume pinned at 100% too (see s3eAudioSetInt).
    return 0;
}

HLE(s3eSoundGetFreeChannel) {
    EnsureDevice();
    std::lock_guard<std::mutex> lk(g_mu);
    for (int i = 0; i < kChannels; ++i)
        if (!g_ch[i].playing && !g_ch[i].paused) return static_cast<uint32_t>(i);
    return static_cast<uint32_t>(-1);
}

// s3eResult s3eSoundChannelSetInt(int ch, prop, value): PITCH 0, RATE 1, USERVAR 2, VOLUME 3
HLE(s3eSoundChannelSetInt) {
    uint32_t ch = c.u(0);
    if (ch >= kChannels) return 1;
    std::lock_guard<std::mutex> lk(g_mu);
    SoundChannel& s = g_ch[ch];
    int32_t v = c.i(2);
    switch (c.u(1)) {
        case 0: s.rate = static_cast<int32_t>(static_cast<int64_t>(v) * kDefaultFreq / 0x10000); break;
        case 1: s.rate = std::clamp(v, 1, 0x40000); break;
        case 2: s.uservar = v; break;
        case 3: break;  // channel volume pinned at 100% (see s3eAudioSetInt)
        default: return 1;
    }
    return 0;
}

HLE(s3eSoundChannelGetInt) {
    uint32_t ch = c.u(0);
    if (ch >= kChannels) return static_cast<uint32_t>(-1);
    std::lock_guard<std::mutex> lk(g_mu);
    const SoundChannel& s = g_ch[ch];
    switch (c.u(1)) {
        case 0: return static_cast<uint32_t>(static_cast<int64_t>(s.rate) * 0x10000 / kDefaultFreq);
        case 1: return static_cast<uint32_t>(s.rate);
        case 2: return static_cast<uint32_t>(s.uservar);
        case 3: return static_cast<uint32_t>(s.volume);
        case 4: return s.playing ? 1 : 0;
        case 5: return s.paused ? 1 : 0;
        default: return static_cast<uint32_t>(-1);
    }
}

// s3eResult s3eSoundChannelPlay(int ch, int16* start, uint32 numSamples, int32 repeat, int32 loopfrom)
HLE(s3eSoundChannelPlay) {
    uint32_t ch = c.u(0), start = c.u(1), num = c.u(2);
    if (ch >= kChannels || !start || !num || !c.emu.Valid(start, num * 2)) return 1;
    EnsureDevice();
    std::lock_guard<std::mutex> lk(g_mu);
    SoundChannel& s = g_ch[ch];
    s.data = reinterpret_cast<const int16_t*>(c.emu.Host(start));
    s.num = num;
    s.repeat = c.i(3);
    s.loopfrom = c.stack_word(0);
    s.pos = 0;
    s.playing = true;
    s.paused = false;
    LOGD("audio", "sound ch%u: %u samples @%d Hz repeat %d (lr 0x%08x)", ch, num, s.rate, s.repeat, c.emu.Reg(14));
    return 0;
}

HLE(s3eSoundChannelStop) {
    uint32_t ch = c.u(0);
    if (ch >= kChannels) return 1;
    std::lock_guard<std::mutex> lk(g_mu);
    g_ch[ch].playing = g_ch[ch].paused = false;
    g_ch[ch].data = nullptr;
    return 0;
}

HLE(s3eSoundChannelPause) {
    uint32_t ch = c.u(0);
    if (ch >= kChannels) return 1;
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_ch[ch].playing) g_ch[ch].paused = true;
    return 0;
}

HLE(s3eSoundChannelResume) {
    uint32_t ch = c.u(0);
    if (ch >= kChannels) return 1;
    std::lock_guard<std::mutex> lk(g_mu);
    g_ch[ch].paused = false;
    return 0;
}

HLE(s3eSoundChannelRegister) { return 0; }
HLE(s3eSoundChannelUnRegister) { return 0; }

HLE(s3eSoundStopAllChannels) {
    std::lock_guard<std::mutex> lk(g_mu);
    for (auto& s : g_ch) s.playing = s.paused = false;
    return 0;
}

// ------------------------------------------------------------------------------------------ s3eAudio
// s3eAudioCodec: MP3 = 2 (official). Only MP3 is decoded.
HLE(s3eAudioIsCodecSupported) { return c.u(0) == 2 ? 1 : 0; }

// s3eResult s3eAudioPlay(const char* filename, uint32 repeatCount)  (0 = forever, 1 = once)
HLE(s3eAudioPlay) {
    std::string name = c.emu.Str(c.u(0));
    uint32_t repeat = c.u(1);
    auto file = std::make_shared<std::vector<uint8_t>>();
    // host override (mods/<id>/host.json "music"): another file, or a playlist that advances per play
    bool loaded = false;
    if (std::string alt = ModsMusicOverride(name); !alt.empty()) {
        if (alt.rfind("game:", 0) == 0) {
            loaded = FileReadAll(alt.substr(5), file.get());
        } else if (FILE* f = _wfopen(std::filesystem::path(alt).wstring().c_str(), L"rb")) {
            std::fseek(f, 0, SEEK_END);
            file->resize(static_cast<size_t>(std::ftell(f)));
            std::fseek(f, 0, SEEK_SET);
            loaded = std::fread(file->data(), 1, file->size(), f) == file->size();
            std::fclose(f);
        }
        if (loaded) name = alt;
        else LOGW("audio", "music override %s could not be read; playing the game's file", alt.c_str());
    }
    if (!loaded && !FileReadAll(name, file.get())) {
        LOGW("audio", "s3eAudioPlay(\"%s\"): file not found", name.c_str());
        return 1;
    }
    if (!EnsureDevice()) return 1;
    uint32_t gen;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_music.playing = true;  // STATUS reads PLAYING while decoding
        g_music.paused = false;
        g_music.loading = true;
        g_music.pcm.reset();
        g_music.pos = 0;
        g_music.repeat = repeat;
        gen = ++g_music.generation;
    }
    LOGI("audio", "music \"%s\" (%zu bytes, repeat %u)", name.c_str(), file->size(), repeat);
    std::thread([file, gen, name] {
        auto pcm = DecodeMp3(*file);
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_music.generation != gen) return;  // superseded or stopped meanwhile
        g_music.loading = false;
        if (!pcm) {
            LOGW("audio", "\"%s\": MP3 decode failed", name.c_str());
            g_music.playing = false;
            return;
        }
        g_music.pcm = pcm;
        LOGI("audio", "\"%s\" decoded: %.1f s", name.c_str(), pcm->size() / 2.0 / kOutRate);
    }).detach();
    return 0;
}

HLE(s3eAudioStop) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_music.playing = g_music.paused = false;
    g_music.generation++;
    return 0;
}

HLE(s3eAudioPause) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_music.playing || g_music.paused) return 1;  // WRONG_STATE
    g_music.paused = true;
    return 0;
}

HLE(s3eAudioResume) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_music.paused) return 1;
    g_music.paused = false;
    return 0;
}

HLE(s3eAudioIsPlaying) {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_music.playing && !g_music.paused ? 1 : 0;
}

// VOLUME 0, STATUS 1 (STOPPED 0 PLAYING 1 PAUSED 2), POSITION 2 (ms), VOLUME_DEFAULT 3, CHANNEL 4,
// NUM_CHANNELS 5, AVAILABLE 6, MUTES_S3ESOUND 7, DURATION 8 (ms)
HLE(s3eAudioGetInt) {
    std::lock_guard<std::mutex> lk(g_mu);
    const Music& m = g_music;
    switch (c.u(0)) {
        case 0: return static_cast<uint32_t>(g_audio_volume);
        case 1: return m.paused ? 2 : m.playing ? 1 : 0;
        case 2: return static_cast<uint32_t>(m.playing ? m.pos * 1000 / kOutRate : 0);
        case 3: return kMaxVolume;
        case 4: return 0;
        case 5: return 1;
        case 6: return 1;
        case 7: return 0;
        case 8: return static_cast<uint32_t>(m.playing && m.pcm ? m.pcm->size() / 2 * 1000 / kOutRate : 0);
        default: return static_cast<uint32_t>(-1);
    }
}

HLE(s3eAudioSetInt) {
    LOGI("audio", "s3eAudioSetInt(%u, %d)", c.u(0), c.i(1));
    std::lock_guard<std::mutex> lk(g_mu);
    // Volume is pinned at 100% (user decision): the game has no volume option and only re-applies the
    // device volume it stored in sim3set, which saves made with the old stub hold as 0 (NOTES.md).
    return 0;
}

}  // namespace s3e
