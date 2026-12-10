// voice_test: the voice chat (voice.cpp) through a real vimp-server, with no game and no devices.
//
//   vimp-server --bind 127.0.0.1:7799
//   voice_test [127.0.0.1:7799]
//   voice_test --talk 127.0.0.1:7799 [seconds 60] [x,y,z]   a player that talks a tone to everyone,
//                                    and says how much of the others' voice it heard; standing at x,y,z
//                                    (so that proximity voice reaches it) when given
//
// Two clients, A and B. A "talks" a 440 Hz tone; B decodes and mixes what reaches it, and the test
// counts the tone's zero crossings in B's output. Cases: by channel, to another channel (nothing),
// by distance (in range, out of range), to B by name, and by channel with 20% of B's datagrams lost.
// Exit code 0 when every case held.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <random>

#include "voice.h"
#include "wire.h"

#pragma comment(lib, "ws2_32.lib")

using namespace wire;

namespace {

std::mt19937 g_rng(7);
sockaddr_in g_server{};

struct Client {
    const char* label;
    SOCKET s = INVALID_SOCKET;
    int id = -1;
    double loss = 0;
    uint32_t seq = 0;
    voice::Core core;

    void send(const std::vector<uint8_t>& b) {
        sendto(s, reinterpret_cast<const char*>(b.data()), static_cast<int>(b.size()), 0,
               reinterpret_cast<const sockaddr*>(&g_server), sizeof g_server);
    }
    void open() {
        s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);
        core.send = [this](const std::vector<uint8_t>& b) { send(b); };
    }
    void receive(uint64_t now) {
        uint8_t buf[1500];
        for (;;) {
            int n = recv(s, reinterpret_cast<char*>(buf), sizeof buf, 0);
            if (n < 3) break;
            if (std::uniform_real_distribution<double>(0, 1)(g_rng) < loss) continue;
            Reader r{buf + 3, static_cast<size_t>(n - 3)};
            if (buf[2] == WELCOME && id < 0) {
                id = r.get<uint16_t>();
            } else if (buf[2] == voice::kVoiceFrom) {
                uint16_t from = r.get<uint16_t>(), sq = r.get<uint16_t>();
                float range = r.get<float>();
                std::vector<uint8_t> d = r.bytes();
                if (r.ok) core.onFrom(from, sq, range, d.data(), d.size(), now);
            } else if (buf[2] == voice::kVoiceAck) {
                uint16_t sq = r.get<uint16_t>(), heardBy = r.get<uint16_t>();
                uint8_t flags = r.get<uint8_t>();
                if (r.ok) core.onAck(sq, heardBy, flags, now ? now : 1);
            }
        }
    }
    void hello() {
        Writer w(HELLO);
        w.put<uint16_t>(kVersion);
        w.str(std::string("voice") + label);
        send(w.b);
    }
    void state(int32_t channel) {
        Writer w(voice::kVoiceState);
        w.put<int32_t>(channel);
        w.put<uint8_t>(0);
        send(w.b);
    }
    void at(float x) {
        Writer w(MOVE);
        w.put<uint16_t>(static_cast<uint16_t>(id));
        w.put<uint32_t>(++seq);
        w.put<uint32_t>(0);
        Pose p{};
        p.pos[0] = x;
        p.pos[1] = -5531.f;
        p.pos[2] = 7.f;
        w.pose(p);
        send(w.b);
    }
};

Client A{"A"}, B{"B"};
uint64_t g_now = 0;

// A talks the tone for `frames` x 20 ms; B's output, left channel. Returns zero crossings per second.
double talk(int frames, const voice::Route& route, double& level) {
    A.core.setRoute(route);
    std::vector<int16_t> heard;
    int16_t tone[voice::kFrame], out[voice::kFrame * 2];
    static double phase = 0;
    for (int f = 0; f < frames + 15; ++f) {
        g_now += 20;
        if (f < frames) {
            for (int i = 0; i < voice::kFrame; ++i) {
                tone[i] = static_cast<int16_t>(9000 * std::sin(phase));
                phase += 2 * 3.14159265358979 * 440.0 / voice::kRate;
            }
            A.core.transmitFor(g_now, 40);
            A.core.capture(tone, g_now);
        }
        Sleep(20);
        A.receive(g_now);
        B.receive(g_now);
        B.core.mix(out, g_now);
        for (int i = 0; i < voice::kFrame; ++i) heard.push_back(out[2 * i]);
    }
    // Over the 20 ms blocks that have sound in them (the line starts late and ends early).
    int crossings = 0;
    double sum = 0, loud = 0;
    for (size_t b = 0; b + voice::kFrame <= heard.size(); b += voice::kFrame) {
        double e = 0;
        int c = 0;
        for (size_t i = b; i < b + voice::kFrame; ++i) {
            e += static_cast<double>(heard[i]) * heard[i];
            if (i > b && (heard[i - 1] < 0) != (heard[i] < 0)) ++c;
        }
        sum += e;
        if (std::sqrt(e / voice::kFrame) > 500) {
            crossings += c;
            loud += 1;
        }
    }
    level = std::sqrt(sum / heard.size());
    if (loud < 10) return 0;
    return crossings / (loud * voice::kFrame / voice::kRate) / 2.0;  // Hz
}

int fails = 0;
void check(const char* what, bool ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++fails;
}

}  // namespace

int talkBot(int seconds, const char* where) {
    float pos[3] = {0, 0, 0};
    bool placed = where && sscanf(where, "%f,%f,%f", &pos[0], &pos[1], &pos[2]) == 3;
    A.open();
    for (int i = 0; i < 100 && A.id < 0; ++i) {
        A.hello();
        Sleep(50);
        A.receive(0);
    }
    if (A.id < 0) return 2;
    printf("talking as %d for %d s\n", A.id, seconds);
    voice::Route all;
    all.flags = 0;
    for (uint16_t id = 0; id < 64; ++id)
        if (id != A.id) all.players.push_back(id);
    A.core.setRoute(all);
    int16_t tone[voice::kFrame], out[voice::kFrame * 2];
    double phase = 0;
    uint64_t start = GetTickCount64(), next = start, lastPing = 0, lastReport = start;
    while (GetTickCount64() - start < static_cast<uint64_t>(seconds) * 1000) {
        uint64_t now = GetTickCount64();
        if (now < next) {
            Sleep(1);
            continue;
        }
        next += 20;
        double hz = ((now - start) / 1000) % 2 ? 660.0 : 440.0;  // two notes, a second each
        for (int i = 0; i < voice::kFrame; ++i) {
            tone[i] = static_cast<int16_t>(6000 * std::sin(phase));
            phase += 2 * 3.14159265358979 * hz / voice::kRate;
        }
        A.core.transmitFor(now, 40);
        A.core.capture(tone, now);
        A.receive(now);
        A.core.mix(out, now);
        if (now - lastPing > 1000) {
            Writer w(PING);
            w.put<uint64_t>(now);
            A.send(w.b);
            lastPing = now;
        }
        if (placed && (now / 20) % 5 == 0) {  // our pose, 10 times a second
            Writer w(MOVE);
            w.put<uint16_t>(static_cast<uint16_t>(A.id));
            w.put<uint32_t>(++A.seq);
            w.put<uint32_t>(0);
            Pose p{};
            p.pos[0] = pos[0];
            p.pos[1] = pos[1];
            p.pos[2] = pos[2];
            w.pose(p);
            A.send(w.b);
        }
        if (now - lastReport >= 5000) {
            lastReport = now;
            std::string who;
            for (auto& [id, range] : A.core.speakers()) who += " " + std::to_string(id) + (A.core.talking(id, now) ? "(talking)" : "");
            printf("t=%llus sent %u, heard %u frames (%u made up) from:%s\n", (unsigned long long)((now - start) / 1000),
                   A.core.framesSent.load(), A.core.framesPlayed.load(), A.core.framesLost.load(), who.empty() ? " nobody" : who.c_str());
            fflush(stdout);
        }
    }
    Writer bye(BYE);
    A.send(bye.b);
    return 0;
}

int main(int argc, char** argv) {
    bool talkMode = argc > 1 && std::string(argv[1]) == "--talk";
    if (talkMode) {
        ++argv;
        --argc;
    }
    std::string addr = argc > 1 ? argv[1] : "127.0.0.1:7799";
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    size_t colon = addr.find(':');
    g_server.sin_family = AF_INET;
    g_server.sin_port = htons(static_cast<u_short>(atoi(addr.c_str() + colon + 1)));
    inet_pton(AF_INET, addr.substr(0, colon).c_str(), &g_server.sin_addr);
    if (talkMode) return talkBot(argc > 2 ? atoi(argv[2]) : 60, argc > 3 ? argv[3] : nullptr);
    {
        // No server: hearing yourself plays the microphone back, the chime plays and ends.
        voice::Core c;
        int16_t mic[voice::kFrame], out[voice::kFrame * 2];
        for (int i = 0; i < voice::kFrame; ++i) mic[i] = static_cast<int16_t>(8000 * std::sin(i * 0.0576));
        c.capture(mic, 1);
        c.mix(out, 1);
        bool silent = std::all_of(out, out + voice::kFrame * 2, [](int16_t x) { return x == 0; });
        check("the microphone is not played back unless asked", silent);
        c.monitor = true;
        c.capture(mic, 2);
        c.mix(out, 2);
        check("hear yourself: the microphone plays back", out[200] == mic[100] && out[201] == mic[100]);
        c.monitor = false;
        c.testSound();
        int frames = 0, loud = 0;
        while (c.testSoundPlaying() && frames < 100) {
            c.mix(out, 3);
            ++frames;
            loud = std::max<int>(loud, *std::max_element(out, out + voice::kFrame * 2));
        }
        printf("  chime: %d frames, peak %d\n", frames, loud);
        check("the test chime plays for about 0.65 s and stops", frames >= 30 && frames <= 36 && loud > 8000);
    }
    A.open();
    B.open();
    for (int i = 0; i < 100 && (A.id < 0 || B.id < 0); ++i) {
        if (A.id < 0) A.hello();
        if (B.id < 0) B.hello();
        Sleep(50);
        A.receive(0);
        B.receive(0);
    }
    if (A.id < 0 || B.id < 0) {
        printf("no welcome from %s\n", addr.c_str());
        return 2;
    }
    printf("A is %d, B is %d\n", A.id, B.id);
    B.state(5);
    A.state(4);
    A.at(0);
    B.at(5);
    Sleep(200);

    double level = 0, hz = 0;
    voice::Route byChannel;
    byChannel.flags = 0;
    byChannel.channels = {5};
    uint32_t played = B.core.framesPlayed;
    hz = talk(100, byChannel, level);
    printf("  by channel: %.0f Hz, level %.0f, %u frames played\n", hz, level, B.core.framesPlayed - played);
    check("by channel: B hears a 440 Hz tone", hz > 400 && hz < 480 && level > 1000);
    check("B saw A talking", B.core.talking(static_cast<uint16_t>(A.id), g_now - 300) || B.core.framesPlayed - played > 80);
    {
        voice::Core::Ack a = A.core.ack();
        printf("  A's ack: heard by %u, seq %u\n", a.heardBy, a.seq);
        check("A is told its voice reaches one player (VOICE_ACK)", a.at != 0 && a.heardBy == 1 && !a.muted);
    }

    voice::Route other;
    other.flags = 0;
    other.channels = {9};
    hz = talk(50, other, level);
    check("to another channel: B hears nothing", level < 50);
    check("A is told nobody hears it", A.core.ack().heardBy == 0);

    voice::Route nearby;
    nearby.flags = voice::kProximity;
    nearby.range = 10;
    hz = talk(60, nearby, level);
    printf("  in range: %.0f Hz, level %.0f\n", hz, level);
    check("by distance, 5 m away, range 10 m: B hears it", hz > 400 && hz < 480 && level > 1000);
    nearby.range = 3;
    hz = talk(50, nearby, level);
    check("by distance, 5 m away, range 3 m: B hears nothing", level < 50);

    voice::Route byName;
    byName.flags = 0;
    byName.players = {static_cast<uint16_t>(B.id)};
    hz = talk(60, byName, level);
    check("to B by name: B hears it", hz > 400 && hz < 480 && level > 1000);

    B.loss = 0.2;
    uint32_t lost = B.core.framesLost;
    hz = talk(150, byChannel, level);
    printf("  with 20%% loss: %.0f Hz, level %.0f, %u frames made up\n", hz, level, B.core.framesLost - lost);
    check("20% loss: B still hears the tone, gaps filled", hz > 400 && hz < 480 && level > 1000 && B.core.framesLost > lost);

    Writer bye(BYE);
    A.send(bye.b);
    B.send(bye.b);
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
