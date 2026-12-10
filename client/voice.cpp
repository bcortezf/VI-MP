// VI:MP voice chat (see voice.h and docs/VOICE.md).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include "voice.h"

#include <opus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

#pragma comment(lib, "winmm.lib")

namespace voice {

bool (*talkingFn)(int) = nullptr;

Scripted& scripted() {
    static Scripted s;
    return s;
}

// A speaker: their frames by (unwrapped) sequence number, waiting their turn, and the decoder.
struct Core::Stream {
    OpusDecoder* dec = nullptr;
    std::map<uint32_t, std::vector<uint8_t>> q;
    uint32_t lastExt = 0;  // the newest sequence number seen, unwrapped
    bool any = false;
    bool playing = false;
    uint32_t next = 0;
    int lost = 0;
    uint64_t lastRecv = 0;
    float range = 0.f;
    Placement at;
    float hpX = 0, hpY = 0, lpY = 0;  // the radio effect's filters
    ~Stream() {
        if (dec) opus_decoder_destroy(dec);
    }
};

Core::Core() {
    int err = 0;
    enc_ = opus_encoder_create(kRate, 1, OPUS_APPLICATION_VOIP, &err);
    if (enc_) {
        opus_encoder_ctl(enc_, OPUS_SET_BITRATE(32000));
        opus_encoder_ctl(enc_, OPUS_SET_INBAND_FEC(1));
        opus_encoder_ctl(enc_, OPUS_SET_PACKET_LOSS_PERC(10));
        opus_encoder_ctl(enc_, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    }
}

Core::~Core() {
    if (enc_) opus_encoder_destroy(enc_);
}

void Core::transmitFor(uint64_t now, uint64_t ms) {
    uint64_t until = now + ms;
    if (until > txUntil_.load()) txUntil_ = until;
}

void Core::setRoute(const Route& r) {
    std::lock_guard<std::mutex> lk(routeMu_);
    route_ = r;
}

namespace {
void put16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
}
void put32(std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
}  // namespace

void Core::capture(const int16_t* pcm, uint64_t now) {
    // Loudness, after the microphone gain.
    float g = micGain.load();
    int16_t frame[kFrame];
    double sum = 0;
    for (int i = 0; i < kFrame; ++i) {
        float v = pcm[i] * g;
        v = v > 32767.f ? 32767.f : (v < -32768.f ? -32768.f : v);
        frame[i] = static_cast<int16_t>(v);
        sum += static_cast<double>(v) * v;
    }
    float rms = static_cast<float>(std::sqrt(sum / kFrame) / 32768.0);
    micLevel = rms;
    if (openMic.load() && rms >= vadLevel.load()) vadUntil_ = now + 300;  // keep talking 300 ms after

    bool tx = now < txUntil_.load() || now < vadUntil_.load();
    if (!tx || muted.load() || !enc_ || !send) return;

    unsigned char data[kMaxData];
    int n = opus_encode(enc_, frame, kFrame, data, static_cast<opus_int32>(kMaxData));
    if (n <= 0) return;
    Route r;
    {
        std::lock_guard<std::mutex> lk(routeMu_);
        r = route_;
    }
    std::vector<uint8_t> b = {'V', 'M', kVoice};
    put16(b, seq_++);
    b.push_back(r.flags);
    uint32_t range;
    std::memcpy(&range, &r.range, 4);
    put32(b, range);
    size_t nc = std::min(r.channels.size(), kMaxTargets), np = std::min(r.players.size(), kMaxTargets);
    b.push_back(static_cast<uint8_t>(nc));
    for (size_t i = 0; i < nc; ++i) put32(b, static_cast<uint32_t>(r.channels[i]));
    b.push_back(static_cast<uint8_t>(np));
    for (size_t i = 0; i < np; ++i) put16(b, r.players[i]);
    b.push_back(static_cast<uint8_t>(n));
    b.insert(b.end(), data, data + n);
    send(b);
    lastSent_ = now;
    ++framesSent;
}

void Core::onFrom(uint16_t from, uint16_t seq, float range, const uint8_t* data, size_t n, uint64_t now) {
    if (!n || n > kMaxData) return;
    std::lock_guard<std::mutex> lk(mu_);
    auto& sp = streams_[from];
    if (!sp) {
        sp = std::make_unique<Stream>();
        int err = 0;
        sp->dec = opus_decoder_create(kRate, 1, &err);
    }
    Stream& s = *sp;
    // Unwrap: the 16-bit number nearest to the newest one we have.
    uint32_t ext = s.any ? s.lastExt + static_cast<int16_t>(seq - static_cast<uint16_t>(s.lastExt)) : 0x10000u + seq;
    if (!s.any || static_cast<int32_t>(ext - s.lastExt) > 0) s.lastExt = ext;
    s.any = true;
    s.lastRecv = now;
    s.range = range;
    if (s.playing && static_cast<int32_t>(ext - s.next) < 0) return;  // too late
    s.q[ext].assign(data, data + n);
    while (s.q.size() > 25) s.q.erase(s.q.begin());
}

void Core::place(uint16_t id, const Placement& p) {
    std::lock_guard<std::mutex> lk(mu_);
    auto f = streams_.find(id);
    if (f != streams_.end()) f->second->at = p;
}

bool Core::talking(uint16_t id, uint64_t now) {
    std::lock_guard<std::mutex> lk(mu_);
    auto f = streams_.find(id);
    return f != streams_.end() && now - f->second->lastRecv < 250;
}

std::vector<std::pair<uint16_t, float>> Core::speakers() {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<std::pair<uint16_t, float>> v;
    for (auto& [id, s] : streams_) v.push_back({id, s->range});
    return v;
}

void Core::mix(int16_t* stereo, uint64_t now) {
    float acc[kFrame * 2] = {};
    float pcm[kFrame];
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto it = streams_.begin(); it != streams_.end();) {
            Stream& s = *it->second;
            if (now - s.lastRecv > 10000 && s.q.empty()) {  // quiet for 10 s: let it go
                it = streams_.erase(it);
                continue;
            }
            ++it;
            if (!s.dec) continue;
            if (!s.playing) {
                // Wait for 60 ms of voice (or for the first frame to be 80 ms old) before playing.
                if (s.q.empty() || (s.q.size() < 3 && now - s.lastRecv < 80)) continue;
                s.playing = true;
                s.next = s.q.begin()->first;
                s.lost = 0;
            }
            // Fallen behind (a burst came in): skip to the last 60 ms.
            while (s.q.size() > 8) s.q.erase(s.q.begin());
            if (!s.q.empty() && static_cast<int32_t>(s.q.begin()->first - s.next) > 0 && s.q.size() > 4)
                s.next = s.q.begin()->first;

            int got = 0;
            auto f = s.q.find(s.next);
            if (f != s.q.end()) {
                got = opus_decode_float(s.dec, f->second.data(), static_cast<opus_int32>(f->second.size()), pcm, kFrame, 0);
                s.q.erase(f);
                s.lost = 0;
                ++framesPlayed;
            } else if (s.lost < 5 && (!s.q.empty() || now - s.lastRecv < 100)) {
                // Missing: the next frame's redundant copy (FEC) if it is here, else a guess.
                auto nx = s.q.find(s.next + 1);
                if (nx != s.q.end())
                    got = opus_decode_float(s.dec, nx->second.data(), static_cast<opus_int32>(nx->second.size()), pcm, kFrame, 1);
                else
                    got = opus_decode_float(s.dec, nullptr, 0, pcm, kFrame, 0);
                ++s.lost;
                ++framesLost;
            } else {
                s.playing = false;  // they stopped talking (or the line broke): buffer again
                continue;
            }
            ++s.next;
            if (got != kFrame) continue;

            if (s.at.radio) {
                // A radio: 300 Hz .. 3 kHz, a little overdriven.
                const float a = 0.962f, b = 0.33f;
                for (int i = 0; i < kFrame; ++i) {
                    float x = pcm[i];
                    s.hpY = a * (s.hpY + x - s.hpX);
                    s.hpX = x;
                    s.lpY += b * (s.hpY - s.lpY);
                    pcm[i] = std::tanh(s.lpY * 2.5f) * 0.6f;
                }
            }
            float pan = std::max(-1.f, std::min(1.f, s.at.pan));
            float ang = (pan + 1.f) * 0.78539816f;  // equal power
            float gl = s.at.gain * std::cos(ang) * 1.41421356f, gr = s.at.gain * std::sin(ang) * 1.41421356f;
            if (gl > 1.f) gl = 1.f;
            if (gr > 1.f) gr = 1.f;
            for (int i = 0; i < kFrame; ++i) {
                acc[2 * i] += pcm[i] * gl;
                acc[2 * i + 1] += pcm[i] * gr;
            }
        }
    }
    float v = volume.load() * 32767.f;
    for (int i = 0; i < kFrame * 2; ++i) {
        float x = acc[i] * v;
        stereo[i] = static_cast<int16_t>(x > 32767.f ? 32767.f : (x < -32768.f ? -32768.f : x));
    }
}

// ---- devices ------------------------------------------------------------------------------------
namespace {

std::thread g_thread;
std::atomic<bool> g_run{false};

void deviceLoop(Core* core, void (*log)(const char*)) {
    HANDLE inEv = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    HANDLE outEv = CreateEventA(nullptr, FALSE, FALSE, nullptr);

    WAVEFORMATEX in{};
    in.wFormatTag = WAVE_FORMAT_PCM;
    in.nChannels = 1;
    in.nSamplesPerSec = kRate;
    in.wBitsPerSample = 16;
    in.nBlockAlign = 2;
    in.nAvgBytesPerSec = kRate * 2;
    WAVEFORMATEX out = in;
    out.nChannels = 2;
    out.nBlockAlign = 4;
    out.nAvgBytesPerSec = kRate * 4;

    HWAVEIN wi = nullptr;
    HWAVEOUT wo = nullptr;
    constexpr int kIn = 4, kOut = 3;
    static int16_t inBuf[kIn][kFrame];
    static int16_t outBuf[kOut][kFrame * 2];
    WAVEHDR inHdr[kIn]{}, outHdr[kOut]{};

    if (waveOutOpen(&wo, WAVE_MAPPER, &out, reinterpret_cast<DWORD_PTR>(outEv), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        log("voice: no speakers (waveOutOpen failed): voice is off");
        wo = nullptr;
    } else {
        for (int i = 0; i < kOut; ++i) {
            outHdr[i].lpData = reinterpret_cast<LPSTR>(outBuf[i]);
            outHdr[i].dwBufferLength = sizeof outBuf[i];
            waveOutPrepareHeader(wo, &outHdr[i], sizeof(WAVEHDR));
            std::memset(outBuf[i], 0, sizeof outBuf[i]);
            waveOutWrite(wo, &outHdr[i], sizeof(WAVEHDR));
        }
    }
    if (waveInOpen(&wi, WAVE_MAPPER, &in, reinterpret_cast<DWORD_PTR>(inEv), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        log("voice: no microphone (waveInOpen failed): you can hear, not talk");
        wi = nullptr;
    } else {
        for (int i = 0; i < kIn; ++i) {
            inHdr[i].lpData = reinterpret_cast<LPSTR>(inBuf[i]);
            inHdr[i].dwBufferLength = sizeof inBuf[i];
            waveInPrepareHeader(wi, &inHdr[i], sizeof(WAVEHDR));
            waveInAddBuffer(wi, &inHdr[i], sizeof(WAVEHDR));
        }
        waveInStart(wi);
    }
    if (wo || wi) log("voice: devices open (48 kHz, 20 ms frames)");

    HANDLE evs[2] = {inEv, outEv};
    while (g_run.load()) {
        WaitForMultipleObjects(2, evs, FALSE, 20);
        uint64_t now = GetTickCount64();
        if (wi)
            for (auto& h : inHdr)
                if (h.dwFlags & WHDR_DONE) {
                    if (h.dwBytesRecorded == sizeof inBuf[0]) core->capture(reinterpret_cast<int16_t*>(h.lpData), now);
                    h.dwFlags &= ~WHDR_DONE;
                    waveInAddBuffer(wi, &h, sizeof(WAVEHDR));
                }
        if (wo)
            for (auto& h : outHdr)
                if (h.dwFlags & WHDR_DONE) {
                    core->mix(reinterpret_cast<int16_t*>(h.lpData), now);
                    h.dwFlags &= ~WHDR_DONE;
                    waveOutWrite(wo, &h, sizeof(WAVEHDR));
                }
    }
    if (wi) {
        waveInStop(wi);
        waveInReset(wi);
        for (auto& h : inHdr) waveInUnprepareHeader(wi, &h, sizeof(WAVEHDR));
        waveInClose(wi);
    }
    if (wo) {
        waveOutReset(wo);
        for (auto& h : outHdr) waveOutUnprepareHeader(wo, &h, sizeof(WAVEHDR));
        waveOutClose(wo);
    }
    CloseHandle(inEv);
    CloseHandle(outEv);
}

}  // namespace

bool startDevices(Core& core, void (*log)(const char*)) {
    if (g_run.exchange(true)) return true;
    g_thread = std::thread(deviceLoop, &core, log);
    return true;
}

void stopDevices() {
    if (!g_run.exchange(false)) return;
    if (g_thread.joinable()) g_thread.join();
}

}  // namespace voice
