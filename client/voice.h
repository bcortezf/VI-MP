// VI:MP voice chat (docs/VOICE.md): the microphone in 20 ms Opus frames over UDP (VOICE), and the
// frames of others (VOICE_FROM) decoded, held a little against network jitter and mixed in stereo.
//
// Core is the part with no devices, so a test can feed it a tone and read what it plays.
// startDevices runs the microphone (waveIn) and the speakers (waveOut) on a thread of their own.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

struct OpusEncoder;

namespace voice {

constexpr int kRate = 48000;
constexpr int kFrame = 960;  // samples in 20 ms
constexpr uint8_t kVoice = 7, kVoiceState = 8, kVoiceFrom = 14;  // message types (proto/src/lib.rs)
constexpr uint8_t kProximity = 1;                                 // VF_PROXIMITY
constexpr size_t kMaxData = 200;                                  // MAX_DATA
constexpr size_t kMaxTargets = 64;                                // MAX_VOICE_TARGETS

// Who a frame of ours is for: as the server routes it (server/src/lib.rs, Core::voice).
struct Route {
    uint8_t flags = kProximity;
    float range = 15.f;
    std::vector<int32_t> channels;
    std::vector<uint16_t> players;
};

// How a speaker is played: volume (0..1+), left -1 .. right 1, and with the radio effect.
struct Placement {
    float gain = 1.f, pan = 0.f;
    bool radio = false;
};

class Core {
public:
    Core();
    ~Core();
    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;

    // Where our datagrams go (called from the audio thread).
    std::function<void(const std::vector<uint8_t>&)> send;

    // Audio thread: one 20 ms mono frame of the microphone; the next 20 ms to play, stereo.
    void capture(const int16_t* pcm, uint64_t now);
    void mix(int16_t* stereo, uint64_t now);

    // Game thread.
    void onFrom(uint16_t from, uint16_t seq, float range, const uint8_t* data, size_t n, uint64_t now);
    void transmitFor(uint64_t now, uint64_t ms);  // talk until now + ms (push to talk, held)
    void setRoute(const Route& r);
    void place(uint16_t id, const Placement& p);
    bool talking(uint16_t id, uint64_t now);
    bool selfTalking(uint64_t now) const { return now - lastSent_.load() < 250; }
    std::vector<std::pair<uint16_t, float>> speakers();  // ids we have a stream of, with their range

    // Settings.
    std::atomic<bool> openMic{false};      // talk when the microphone is loud enough
    std::atomic<float> vadLevel{0.02f};    // that loudness (RMS, 0..1)
    std::atomic<float> micGain{1.f}, volume{1.f};
    std::atomic<bool> muted{false};        // send nothing (scripts: MumbleSetActive(false))
    std::atomic<float> micLevel{0.f};      // the last frame's RMS, for a meter
    std::atomic<uint32_t> framesSent{0}, framesPlayed{0}, framesLost{0};

private:
    struct Stream;
    ::OpusEncoder* enc_ = nullptr;
    std::atomic<uint64_t> txUntil_{0}, lastSent_{0}, vadUntil_{0};
    uint16_t seq_ = 0;
    std::mutex routeMu_;
    Route route_;
    std::mutex mu_;
    std::map<uint16_t, std::unique_ptr<Stream>> streams_;
};

// The microphone and the speakers, feeding `core` on a thread. False when no output device.
bool startDevices(Core& core, void (*log)(const char*));
void stopDevices();

// What the resources' scripts set (FiveM's Mumble natives; server/src/prelude.lua hands it over).
// Game thread only.
struct Scripted {
    bool active = false;  // a script has set something: its route wins over our proximity chat
    int32_t channel = 0;
    std::vector<int32_t> listens;
    bool hasTarget = false;
    std::vector<int32_t> targetChannels;
    std::vector<uint16_t> targetPlayers;
    float proximity = 3.f;
    std::map<uint16_t, float> overrides;  // volume by speaker (-1 or absent: none)
    std::set<uint16_t> radio;             // speakers with an effect
    bool muted = false;
    uint64_t pttUntil = 0;                // a script holds push to talk (SetControlNormal 249)
};
Scripted& scripted();
// Is this server id talking (ourselves included)? Set by vimp.asi; false until then.
extern bool (*talkingFn)(int serverId);

}  // namespace voice
