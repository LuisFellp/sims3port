// SPDX-License-Identifier: GPL-2.0-or-later
// Video on the TV (tv_video.h). Decoding: Windows Media Foundation source reader (H.264/AAC MP4, WMV...;
// what the system has codecs for). The sound is decoded whole when a video starts (AudioExtraSet) and
// is the clock; a worker thread reads the video frames ahead and turns each into the atlas layout.
#include "hle/tv_video.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <chrono>
#include <thread>

#include "log.h"

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace s3e {

void AudioExtraSet(std::shared_ptr<std::vector<int16_t>> pcm);  // hle/audio.cpp
void AudioExtraPlay(bool on);
double AudioExtraSeconds(bool* ended);
int AudioOutRate();

namespace {

constexpr uint32_t kGL_RGB = 0x1907, kGL_UNSIGNED_BYTE = 0x1401, kGL_UNSIGNED_SHORT_565 = 0x8363;
constexpr int kCols = 4, kRows = 8;   // atlas cells (NOTES.md, TV)
// Filter on (default): the picture is made like the game's own channels (texture_fx_tv_screen.m3g):
// 64x32, every other line darker, edges darker, colours a little washed out and bluish. Off: 4x the
// resolution, clean.
bool g_filter = true;
int Scale() { return g_filter ? 1 : 4; }
int CellW() { return 64 * Scale(); }
int CellH() { return 32 * Scale(); }
int Side() { return 256 * Scale(); }
constexpr size_t kQueue = 6;          // decoded frames kept ahead

struct Frame {
    double t = 0;                     // seconds
    std::vector<uint8_t> rgb;         // kSide x kSide, bottom-up
};

std::vector<std::string> g_files;
size_t g_index = 0;
std::vector<uint8_t> g_atlas;         // pixels of the game's atlas (to recognise the upload)
int g_atlas_w = 0, g_atlas_h = 0;

// one video being played
struct Session {
    std::string path;
    std::thread worker;
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Frame> frames;
    std::atomic<bool> stop{false}, done{false}, ready{false}, failed{false};
};
std::unique_ptr<Session> g_session;
bool g_playing = false;
double g_shown = -1;
Frame g_current;

std::wstring Wide(const std::string& s) {
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), static_cast<int>(w.size()));
    if (!w.empty() && w.back() == L'\0') w.pop_back();
    return w;
}

template <class T> struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

bool StartupMf() {
    static const bool ok = [] {
        const HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
        if (FAILED(hr)) LOGE("tv", "MFStartup failed (0x%08lx)", static_cast<unsigned long>(hr));
        return SUCCEEDED(hr);
    }();
    return ok;
}

bool OpenReader(const std::string& path, bool video, IMFSourceReader** out) {
    Com<IMFAttributes> attr;
    MFCreateAttributes(&attr, 2);
    if (video) attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    HRESULT hr = MFCreateSourceReaderFromURL(Wide(path).c_str(), attr.p, out);
    if (FAILED(hr)) {
        LOGW("tv", "%s: cannot open (0x%08lx)", path.c_str(), static_cast<unsigned long>(hr));
        return false;
    }
    const DWORD stream = video ? MF_SOURCE_READER_FIRST_VIDEO_STREAM : MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    (*out)->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    (*out)->SetStreamSelection(stream, TRUE);
    Com<IMFMediaType> type;
    MFCreateMediaType(&type);
    type->SetGUID(MF_MT_MAJOR_TYPE, video ? MFMediaType_Video : MFMediaType_Audio);
    type->SetGUID(MF_MT_SUBTYPE, video ? MFVideoFormat_RGB32 : MFAudioFormat_PCM);
    if (!video) type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    hr = (*out)->SetCurrentMediaType(stream, nullptr, type.p);
    if (FAILED(hr)) {
        LOGW("tv", "%s: no %s decoder (0x%08lx)", path.c_str(), video ? "video" : "audio", static_cast<unsigned long>(hr));
        return false;
    }
    return true;
}

// Whole sound track as stereo s16 at the output rate (empty if the file has none).
std::shared_ptr<std::vector<int16_t>> DecodeAudio(const std::string& path) {
    auto out = std::make_shared<std::vector<int16_t>>();
    Com<IMFSourceReader> rd;
    if (!OpenReader(path, false, &rd)) return out;
    Com<IMFMediaType> cur;
    rd->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur);
    UINT32 rate = 0, ch = 0;
    cur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    cur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    if (!rate || !ch) return out;
    std::vector<int16_t> in;
    for (;;) {
        DWORD flags = 0;
        Com<IMFSample> s;
        if (FAILED(rd->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, &s))) break;
        if (s) {
            Com<IMFMediaBuffer> b;
            s->ConvertToContiguousBuffer(&b);
            BYTE* p = nullptr;
            DWORD n = 0;
            if (b && SUCCEEDED(b->Lock(&p, nullptr, &n))) {
                const int16_t* q = reinterpret_cast<const int16_t*>(p);
                in.insert(in.end(), q, q + n / 2);
                b->Unlock();
            }
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    const size_t in_frames = in.size() / ch;
    const double ratio = static_cast<double>(rate) / AudioOutRate();
    const size_t n = static_cast<size_t>(in_frames / ratio);
    out->resize(n * 2);
    for (size_t f = 0; f < n; ++f) {
        const double src = f * ratio;
        const size_t i0 = static_cast<size_t>(src), i1 = std::min(i0 + 1, in_frames - 1);
        const double t = src - static_cast<double>(i0);
        for (int c = 0; c < 2; ++c) {
            const UINT32 sc = std::min<UINT32>(static_cast<UINT32>(c), ch - 1);
            const double a = in[i0 * ch + sc], b = in[i1 * ch + sc];
            (*out)[2 * f + c] = static_cast<int16_t>(a + (b - a) * t);
        }
    }
    return out;
}

// One decoded BGRX picture -> one cell (cropped to 2:1), repeated over the atlas, rows bottom-up like
// the game's own atlas (its pictures are stored upside down).
void ToAtlas(const uint8_t* top, LONG pitch, UINT32 w, UINT32 h, std::vector<uint8_t>* out) {
    const int cw_ = CellW(), ch_ = CellH(), side = Side();
    std::vector<uint8_t> cell(static_cast<size_t>(cw_) * ch_ * 3);
    double cw = w, ch = w / 2.0, x0 = 0, y0 = (h - ch) / 2;
    if (ch > h) ch = h, cw = h * 2.0, x0 = (w - cw) / 2, y0 = 0;
    for (int y = 0; y < ch_; ++y) {
        uint8_t* dst = &cell[static_cast<size_t>(ch_ - 1 - y) * cw_ * 3];
        // box filter: average the source pixels under this cell pixel (a 13x15 area at 64x32)
        const int sy0 = static_cast<int>(y0 + y * ch / ch_), sy1 = std::max(sy0 + 1, static_cast<int>(y0 + (y + 1) * ch / ch_));
        for (int x = 0; x < cw_; ++x) {
            const int sx0 = static_cast<int>(x0 + x * cw / cw_), sx1 = std::max(sx0 + 1, static_cast<int>(x0 + (x + 1) * cw / cw_));
            double acc[3] = {0, 0, 0};
            int n = 0;
            for (int sy = sy0; sy < sy1 && sy < static_cast<int>(h); sy += 2)
                for (int sx = sx0; sx < sx1 && sx < static_cast<int>(w); sx += 2, ++n) {
                    const uint8_t* q = top + static_cast<ptrdiff_t>(sy) * pitch + sx * 4;
                    acc[0] += q[2], acc[1] += q[1], acc[2] += q[0];
                }
            double c[3] = {acc[0] / std::max(n, 1), acc[1] / std::max(n, 1), acc[2] / std::max(n, 1)};
            if (g_filter) {
                const double l = 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2];
                for (double& v : c) v = v + (l - v) * 0.2;           // washed out
                c[0] *= 0.94, c[1] *= 0.96, c[2] = c[2] * 1.04 + 6;  // bluish
                double k = (y & 1) ? 0.84 : 1.0;                       // darker every other line
                const double ex = std::min(std::min(x, cw_ - 1 - x) / 4.0, 1.0);
                const double ey = std::min(std::min(y, ch_ - 1 - y) / 3.0, 1.0);
                k *= (0.55 + 0.45 * ex) * (0.55 + 0.45 * ey);          // darker edges
                for (double& v : c) v *= k;
            }
            for (int i = 0; i < 3; ++i) dst[x * 3 + i] = static_cast<uint8_t>(std::clamp(c[i], 0.0, 255.0) + 0.5);
        }
    }
    out->resize(static_cast<size_t>(side) * side * 3);
    for (int y = 0; y < side; ++y)
        for (int cx = 0; cx < kCols; ++cx)
            std::memcpy(&(*out)[(static_cast<size_t>(y) * side + cx * cw_) * 3],
                        &cell[static_cast<size_t>(y % ch_) * cw_ * 3], static_cast<size_t>(cw_) * 3);
}

void Worker(Session* s) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    AudioExtraSet(DecodeAudio(s->path));
    Com<IMFSourceReader> rd;
    if (!OpenReader(s->path, true, &rd)) {
        s->failed = true;
        s->ready = true;
        CoUninitialize();
        return;
    }
    Com<IMFMediaType> cur;
    rd->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
    UINT32 w = 0, h = 0;
    MFGetAttributeSize(cur.p, MF_MT_FRAME_SIZE, &w, &h);
    LONG stride = static_cast<LONG>(w * 4);
    {
        UINT32 st = 0;
        if (SUCCEEDED(cur->GetUINT32(MF_MT_DEFAULT_STRIDE, &st))) stride = static_cast<LONG>(static_cast<INT32>(st));
    }
    LOGI("tv", "%s: %ux%u", s->path.c_str(), w, h);
    s->ready = true;
    while (!s->stop) {
        {
            std::unique_lock<std::mutex> lk(s->mu);
            s->cv.wait(lk, [&] { return s->stop || s->frames.size() < kQueue; });
        }
        if (s->stop) break;
        DWORD flags = 0;
        LONGLONG ts = 0;
        Com<IMFSample> smp;
        if (FAILED(rd->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &smp))) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!smp) continue;
        Frame f;
        f.t = ts / 1e7;
        // ConvertToContiguousBuffer + the real line size (length / height): the frame size is the
        // picture (854) but decoders pad lines (a 2D lock reported a pitch that did not match).
        Com<IMFMediaBuffer> cb;
        if (FAILED(smp->ConvertToContiguousBuffer(&cb))) continue;
        BYTE* p = nullptr;
        DWORD len = 0;
        if (FAILED(cb->Lock(&p, nullptr, &len))) continue;
        LONG pitch = h ? static_cast<LONG>(len / h) : 0;
        if (pitch < static_cast<LONG>(w * 4)) pitch = static_cast<LONG>(w * 4);
        const bool bottom_up = stride < 0;
        static bool logged = false;
        if (!logged) {
            logged = true;
            LOGI("tv", "frame buffer %lu bytes, %ux%u, line %ld bytes, default stride %ld", static_cast<unsigned long>(len), w, h,
                 static_cast<long>(pitch), static_cast<long>(stride));
        }
        if (static_cast<size_t>(pitch) * h <= len) {
            const uint8_t* top = bottom_up ? p + static_cast<size_t>(pitch) * (h - 1) : p;
            ToAtlas(top, bottom_up ? -pitch : pitch, w, h, &f.rgb);
        }
        cb->Unlock();
        if (f.rgb.empty()) continue;
        std::lock_guard<std::mutex> lk(s->mu);
        s->frames.push_back(std::move(f));
    }
    s->done = true;
    CoUninitialize();
}

void StopSession() {
    if (!g_session) return;
    g_session->stop = true;
    g_session->cv.notify_all();
    if (g_session->worker.joinable()) g_session->worker.join();
    g_session.reset();
    AudioExtraPlay(false);
}

void StartSession() {
    StopSession();
    if (g_files.empty() || !StartupMf()) return;
    g_session = std::make_unique<Session>();
    g_session->path = g_files[g_index % g_files.size()];
    g_shown = -1;
    LOGI("tv", "video %s", g_session->path.c_str());
    g_session->worker = std::thread(Worker, g_session.get());
}

}  // namespace

void TvVideoSetPlaylist(const std::vector<std::string>& files, bool filter) {
    StopSession();
    g_filter = filter;
    g_files = files;
    g_index = 0;
}

bool TvVideoEnabled() { return !g_files.empty(); }

void TvVideoFileLoaded(const std::string& rel, const std::vector<uint8_t>& m) {
    if (g_files.empty()) return;
    const std::string name = "texture_fx_tv_screen.m3g";
    if (rel.size() < name.size() || rel.compare(rel.size() - name.size(), name.size(), name) != 0) return;
    // first Image2D of an uncompressed M3G (docs: FindRgbaImage in file.cpp; format 99 = RGB)
    auto rd = [&](size_t o) { return static_cast<uint32_t>(m[o] | m[o + 1] << 8 | m[o + 2] << 16 | static_cast<uint32_t>(m[o + 3]) << 24); };
    for (size_t p = 12; p + 13 <= m.size();) {
        const uint32_t total = rd(p + 1);
        if (m[p] != 0 || total < 13 || p + total > m.size()) return;
        for (size_t q = p + 9; q + 5 <= p + total - 4;) {
            const uint32_t len = rd(q + 1);
            if (q + 5 + len > p + total - 4) return;
            if (m[q] == 10) {
                size_t o = q + 5 + 4;
                o += 4 + 4 * static_cast<size_t>(rd(o));
                const uint32_t n = rd(o);
                o += 4;
                for (uint32_t i = 0; i < n; ++i) o += 8 + rd(o + 4);
                const uint8_t fmt = m[o];
                const uint32_t w = rd(o + 2), h = rd(o + 6);
                o += 10;
                o += 4 + rd(o);
                const uint32_t plen = rd(o);
                o += 4;
                if (fmt == 99 && plen == w * h * 3 && o + plen <= m.size()) {
                    g_atlas.assign(m.begin() + o, m.begin() + o + plen);
                    g_atlas_w = static_cast<int>(w), g_atlas_h = static_cast<int>(h);
                    LOGI("tv", "%s: atlas %ux%u RGB", rel.c_str(), w, h);
                }
                return;
            }
            q += 5 + len;
        }
        p += total;
    }
}

bool TvVideoIsAtlas(int w, int h, uint32_t format, uint32_t type, const void* data) {
    if (g_files.empty() || !data || g_atlas.empty() || w != g_atlas_w || h != g_atlas_h || format != kGL_RGB) return false;
    if (type == kGL_UNSIGNED_BYTE) return std::memcmp(data, g_atlas.data(), g_atlas.size()) == 0;
    if (type != kGL_UNSIGNED_SHORT_565) return false;
    // the game converts RGB to 5:6:5 before uploading; compare the top bits of each channel
    const uint16_t* q = static_cast<const uint16_t*>(data);
    const size_t n = static_cast<size_t>(w) * h;
    size_t same = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* p = &g_atlas[i * 3];
        same += q[i] == ((p[0] >> 3) << 11 | (p[1] >> 2) << 5 | (p[2] >> 3));
    }
    LOGI("tv", "565 upload %dx%d: %zu of %zu texels match the atlas", w, h, same, n);
    return same > n * 9 / 10;
}

const uint8_t* TvVideoTick(bool visible, int* side) {
    *side = Side();
    if (g_files.empty()) return nullptr;
    if (visible && !g_session) StartSession();
    if (!g_session || !g_session->ready) return nullptr;
    if (g_session->failed) {  // skip a file that cannot be played
        if (g_files.size() > 1) ++g_index, StartSession();
        else StopSession(), g_files.clear();
        return nullptr;
    }
    if (visible != g_playing) {
        g_playing = visible;
        AudioExtraPlay(visible);
        LOGI("tv", "%s", visible ? "playing" : "paused (TV not drawn)");
    }
    bool ended = false;
    const double t = AudioExtraSeconds(&ended);
    Session& s = *g_session;
    const uint8_t* out = nullptr;
    {
        std::lock_guard<std::mutex> lk(s.mu);
        while (!s.frames.empty() && s.frames.front().t <= t) {
            g_current = std::move(s.frames.front());
            s.frames.pop_front();
            out = g_current.rgb.data();
        }
        // no sound track: frames follow the clock of the frames themselves
        if (ended && !s.frames.empty() && g_playing) {
            g_current = std::move(s.frames.front());
            s.frames.pop_front();
            out = g_current.rgb.data();
        }
    }
    s.cv.notify_all();
    if (ended && s.done) {
        bool empty;
        {
            std::lock_guard<std::mutex> lk(s.mu);
            empty = s.frames.empty();
        }
        if (empty) {  // next video (or the same again)
            ++g_index;
            StartSession();
            g_playing = false;
        }
    }
    if (out) g_shown = g_current.t;
    return out;
}

// Research: S3E_TV_SELFTEST=<video> decodes ~4 s of it and writes tv_frame.rgb (the atlas, 1024x1024 RGB
// bottom-up) without running the game.
int TvVideoSelfTest(const std::string& path) {
    if (!StartupMf()) return 1;
    Session s;
    s.path = path;
    std::thread t(Worker, &s);
    Frame last;
    int n = 0;
    while (n < 100) {
        std::unique_lock<std::mutex> lk(s.mu);
        if (!s.frames.empty()) {
            last = std::move(s.frames.front());
            s.frames.pop_front();
            ++n;
            s.cv.notify_all();
        } else if (s.done || s.failed) {
            break;
        } else {
            lk.unlock();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    s.stop = true;
    s.cv.notify_all();
    t.join();
    if (last.rgb.empty()) return 2;
    if (FILE* fp = std::fopen("tv_frame.rgb", "wb")) std::fwrite(last.rgb.data(), 1, last.rgb.size(), fp), std::fclose(fp);
    LOGI("tv", "selftest: frame %d at %.2f s written to tv_frame.rgb", n, last.t);
    return 0;
}

}  // namespace s3e
