// wire_test: the client's C++ protocol (wire.h) against a real vimp-server, with no game.
//
//   vimp-server --bind 127.0.0.1:7799        (and, optionally, vimp-bot --server 127.0.0.1:7799 ...)
//   wire_test [127.0.0.1:7799] [loss 0.3]
//
// Two clients, A and B, in this process, each on its own socket, and datagrams dropped at random
// both ways (`loss`). A says its model, walks and jumps 10 times; B must learn A's name and model,
// get A's poses on the shared clock and all 10 jumps, once each and in order. Then A leaves and B
// must be told. Exit code 0 when everything held.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cstdio>
#include <random>
#include <set>

#include "wire.h"
#include "anim.h"
#include "latent.h"
#include "vehstate.h"
#include "outfit.h"

#pragma comment(lib, "ws2_32.lib")

using namespace wire;

namespace {

std::mt19937 g_rng(12345);
double g_loss = 0.3;
bool lose() { return std::uniform_real_distribution<double>(0, 1)(g_rng) < g_loss; }
uint64_t nowMs() { return GetTickCount64(); }

struct Remote {
    std::string name;
    uint8_t kind = 0;
    uint16_t owner = 0;
    uint16_t vehNet = 0;
    int8_t seat = 0;
    uint64_t model = 0;
    std::deque<std::pair<uint32_t, Pose>> samples;
    std::vector<std::pair<uint32_t, uint8_t>> events;  // the jumps: when, and their number
    std::vector<anim::Melee> melee;                    // EVENT_MELEE (animation sync)
    anim::MotionNode motion;
    bool haveMotion = false;
};

struct Client {
    const char* label;
    SOCKET s = INVALID_SOCKET;
    sockaddr_in server{};
    int id = -1;
    RelSend tx;
    RelRecv rx;
    ClockSync clock;
    std::map<uint16_t, Remote> remotes;
    std::set<uint16_t> gone;
    uint32_t seq = 0;
    uint16_t car = 0;  // the network id of our claimed car (A)
    // Vehicles the server hands over (blob kinds 10 HELLO_VEHICLES, 11 OWNER, 13 SEAT): only with a server that
    // answers; an older one ignores our HELLO_VEHICLES and the rest of the test runs as before.
    bool vehicles = false;
    std::map<uint16_t, std::pair<uint16_t, uint16_t>> owners;  // net -> (owner, epoch)
    std::map<std::pair<uint16_t, int>, uint16_t> seats;         // (net, seat) -> player
    std::vector<std::pair<int, int>> refused;                    // (seat, result)
    std::map<uint16_t, std::pair<uint16_t, vehstate::State>> veh;  // VEHSTATE: net -> (version, state)
    std::map<uint16_t, outfit::Assembler> outfitParts;              // OUTFIT: player -> its parts as they arrive
    std::map<uint16_t, outfit::List> outfits;                       // and its last whole list
    uint16_t outfitVersion = 0;
    // PvP (blob kinds 16 HELLO_COMBAT, 17 HIT, 18 HURT; docs/PROTOCOL.md): the server's rule, and the hurts we got.
    bool combat = false;
    uint8_t pvpRule = 0xFF;
    struct Hurt { uint16_t from, damage; uint64_t weapon; };
    std::vector<Hurt> hurts;
    void hit(uint16_t target, uint16_t damage, uint64_t weapon) {
        std::vector<uint8_t> b(12);
        std::memcpy(b.data(), &target, 2);
        std::memcpy(b.data() + 2, &damage, 2);
        std::memcpy(b.data() + 4, &weapon, 8);
        blob(17, b);
    }

    // Our OUTFIT (as client/outfitsync.h sends it): every part, each a newer version of its node.
    void sendOutfit(const outfit::List& l) {
        auto parts = outfit::pack(l);
        for (size_t i = 0; i < parts.size(); ++i) {
            Item it;
            it.kind = ITEM_NODE;
            it.net = static_cast<uint16_t>(id);
            it.node = static_cast<uint8_t>(outfit::NODE_OUTFIT + i);
            it.version = ++outfitVersion;
            it.data = parts[i];
            tx.push(it);
        }
    }

    // VEHSTATE of vehicle `net`, newer than the last one seen of it (as client/vehsync.h sends it).
    void sendState(uint16_t net, const vehstate::State& st) {
        auto& k = veh[net];
        k.second = st;
        Item it;
        it.kind = ITEM_NODE;
        it.net = net;
        it.node = vehstate::NODE_VEHSTATE;
        it.version = ++k.first;
        it.data = vehstate::data(st);
        tx.push(it);
    }

    void blob(uint8_t kind, const std::vector<uint8_t>& b) {
        Item it;
        it.kind = ITEM_BLOB;
        it.blobKind = kind;
        it.data = b;
        tx.push(it);
    }
    uint16_t epochOf(uint16_t net) const {
        auto f = owners.find(net);
        return f == owners.end() ? 0 : f->second.second;
    }

    void send(const Writer& w) {
        if (lose()) return;
        sendto(s, reinterpret_cast<const char*>(w.b.data()), static_cast<int>(w.b.size()), 0,
               reinterpret_cast<const sockaddr*>(&server), sizeof server);
    }

    void onItem(const Item& it) {
        switch (it.kind) {
        case ITEM_ENTITY:
            if (it.owner == id && it.local == 1) car = it.net;
            else if (it.net != id) {
                remotes[it.net].kind = it.entityKind;
                remotes[it.net].owner = it.owner;
            }
            break;
        case ITEM_GONE:
            remotes.erase(it.net);
            gone.insert(it.net);
            break;
        case ITEM_NODE: {
            vehstate::State st;
            if (it.node == vehstate::NODE_VEHSTATE && vehstate::read(it.data, st)) veh[it.net] = {it.version, st};
            outfit::List whole;
            if (outfit::isNode(it.node) && outfitParts[it.net].feed(it.node, it.data, whole)) outfits[it.net] = whole;
            auto f = remotes.find(it.net);
            if (f == remotes.end()) break;
            if (it.node == NODE_IDENTITY) f->second.name.assign(it.data.begin(), it.data.end());
            if (it.node == NODE_APPEARANCE && it.data.size() >= 8) std::memcpy(&f->second.model, it.data.data(), 8);
            if (it.node == anim::NODE_MOTION) f->second.haveMotion = anim::readMotion(it.data, f->second.motion);
            if (it.node == NODE_VEHICLE && it.data.size() >= 3) {
                std::memcpy(&f->second.vehNet, it.data.data(), 2);
                f->second.seat = static_cast<int8_t>(it.data[2]);
            }
            break;
        }
        case ITEM_EVENT: {
            auto f = remotes.find(it.net);
            anim::Melee m;
            if (f != remotes.end() && it.event == anim::EVENT_MELEE && anim::readMelee(it.data, m)) f->second.melee.push_back(m);
            else if (f != remotes.end() && it.event == EVENT_JUMP)
                f->second.events.push_back({it.t, static_cast<uint8_t>(it.data.empty() ? 0 : it.data[0])});
            break;
        }
        case ITEM_BLOB: {  // the vehicle blobs are one piece each
            const auto& d = it.data;
            auto u16 = [&](size_t at) { return static_cast<uint16_t>(d[at] | d[at + 1] << 8); };
            if (it.blobKind == 10) vehicles = true;
            if (it.blobKind == 16) {
                combat = true;
                pvpRule = d.empty() ? 0xFF : d[0];
            }
            if (it.blobKind == 18 && d.size() >= 12) {
                Hurt h{u16(0), u16(2), 0};
                std::memcpy(&h.weapon, d.data() + 4, 8);
                hurts.push_back(h);
            }
            if (it.blobKind == 11 && d.size() >= 7) {
                owners[u16(0)] = {u16(2), u16(4)};
                if (u16(2) == id) remotes.erase(u16(0));  // ours to drive now: no longer someone else's
            }
            if (it.blobKind == 13 && d.size() >= 6) {
                if (d[5]) refused.push_back({static_cast<int8_t>(d[2]), d[5]});
                else if (u16(3)) seats[{u16(0), static_cast<int8_t>(d[2])}] = u16(3);
                else seats.erase({u16(0), static_cast<int8_t>(d[2])});
            }
            break;
        }
        }
    }

    void receive(uint64_t now) {
        uint8_t buf[1500];
        for (;;) {
            int n = recv(s, reinterpret_cast<char*>(buf), sizeof buf, 0);
            if (n <= 0) break;
            if (lose() || n < 3) continue;
            Reader r{buf + 3, static_cast<size_t>(n - 3)};
            switch (buf[2]) {
            case WELCOME: {
                uint16_t got = r.get<uint16_t>();
                r.get<uint16_t>();
                uint64_t sm = r.get<uint64_t>();
                if (r.ok && id < 0) {
                    id = got;
                    if (!clock.have) {
                        clock.offset = static_cast<int64_t>(sm) - static_cast<int64_t>(now);
                        clock.have = true;
                    }
                    printf("%s: welcome, id %d\n", label, id);
                }
                break;
            }
            case REFUSE:
                printf("%s: refused: %s\n", label, r.str().c_str());
                exit(2);
            case PONG: {
                uint64_t t = r.get<uint64_t>(), sm = r.get<uint64_t>();
                if (r.ok) clock.onPong(t, sm, now);
                break;
            }
            case SNAPSHOT: {
                r.get<uint32_t>();
                uint8_t count = r.get<uint8_t>();
                for (int i = 0; i < count && r.ok; ++i) {
                    uint16_t net = r.get<uint16_t>();
                    uint32_t t = r.get<uint32_t>();
                    Pose p = r.pose();
                    auto f = remotes.find(net);
                    if (r.ok && f != remotes.end()) {
                        f->second.samples.push_back({t, p});
                        if (f->second.samples.size() > 64) f->second.samples.pop_front();
                    }
                }
                break;
            }
            case REL: {
                uint32_t sq = r.get<uint32_t>();
                Item it = r.item();
                if (r.ok)
                    for (const Item& got : rx.onRel(sq, std::move(it))) onItem(got);
                break;
            }
            case ACK: {
                uint32_t upto = r.get<uint32_t>(), mask = r.get<uint32_t>();
                if (r.ok) tx.onAck(upto, mask);
                break;
            }
            }
        }
    }

    void tick(uint64_t now) {
        static uint64_t lastHello[3] = {0, 0, 0}, lastPing[3] = {0, 0, 0};
        int k = label[0] - 'A';
        if (id < 0 && now - lastHello[k] >= 300) {
            Writer w(HELLO);
            w.put<uint16_t>(kVersion);
            w.str(std::string("cpp") + label);
            send(w);
            lastHello[k] = now;
        }
        if (now - lastPing[k] >= 250) {
            Writer w(PING);
            w.put<uint64_t>(now);
            send(w);
            lastPing[k] = now;
        }
        if (id >= 0) tx.due(now, 32, [this](const Writer& w) { send(w); });
        if (rx.ackDue) {
            send(rx.ack());
            rx.ackDue = false;
        }
    }

    void move(const Pose& p, uint64_t now, int net = -1) {
        if (id < 0) return;
        Writer w(MOVE);
        w.put<uint16_t>(static_cast<uint16_t>(net >= 0 ? net : id));
        w.put<uint32_t>(++seq);
        w.put<uint32_t>(clock.serverNow(now));
        w.pose(p);
        if (net >= 0 && vehicles) w.put<uint16_t>(epochOf(static_cast<uint16_t>(net)));
        send(w);
    }
};

bool open(Client& c, const char* host, const char* port) {
    c.s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nb = 1;
    ioctlsocket(c.s, FIONBIO, &nb);
    BOOL off = FALSE;
    DWORD ret = 0;
    WSAIoctl(c.s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, nullptr, 0, &ret, nullptr, nullptr);
    c.server.sin_family = AF_INET;
    c.server.sin_port = htons(static_cast<u_short>(atoi(port)));
    return inet_pton(AF_INET, host, &c.server.sin_addr) == 1;
}

int fails = 0;
void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++fails;
}

// vehstate.h alone: the node's bytes, what is worth sending and when only a repair will do.
void vehStateChecks() {
    vehstate::State a, b;
    a.parts[vehstate::kWindows] = 0xC0;
    a.flags = vehstate::kBurnout;
    a.preset = 0x01020304u;
    std::vector<uint8_t> d = vehstate::data(a);
    check(d.size() == vehstate::kSize && d[7] == 4 && d[10] == 1 && vehstate::read(d, b) && a == b, "veh state: 11 bytes both ways");
    check(!vehstate::read(std::vector<uint8_t>(10), b), "veh state: short data refused");
    vehstate::State whole, hurt;
    check(vehstate::intact(whole) && !vehstate::intact(a), "veh state: intact");
    vehstate::State lit, back;
    lit.flags = vehstate::kLightsKnown | vehstate::kLights | vehstate::kHighBeams;
    check(vehstate::data(lit)[6] == 0x46 && vehstate::read(vehstate::data(lit), back) && back == lit, "veh state: the lights bits");
    check(vehstate::differs(whole, lit) && vehstate::intact(lit), "veh state: lights are sent and leave a car intact");
    hurt.parts[vehstate::kBody] = 243;
    check(!vehstate::differs(whole, hurt), "veh state: health under 8 off is not sent");
    hurt.parts[vehstate::kBody] = 242;
    check(vehstate::differs(whole, hurt), "veh state: health 8 off is");
    check(vehstate::needsRepair(hurt.parts, whole.parts) && !vehstate::needsRepair(whole.parts, hurt.parts),
          "veh state: only a repair gives health back");
    check(vehstate::needsRepair(a.parts, whole.parts) && !vehstate::needsRepair(a.parts, a.parts),
          "veh state: a window back is a repair, one missing on both sides is not");
    check(vehstate::health(1.f) == 250 && vehstate::health(0.f) == 0 && vehstate::health(0.5f) == 125 && vehstate::health(1000.f) == 250,
          "veh state: health 0..1 to 0..250");
}

// latent.h alone (the same cases as proto/src/latent.rs): whole, at the rate, and bad pieces dropped.
void latentChecks() {
    latent::Outbox out;
    latent::Inbox in;
    std::vector<uint8_t> big(50000), got, small(700, 7);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint8_t>(i * 7);
    check(out.push(big, 10000) && out.push(small, 1000000), "latent: two events queued");
    std::vector<std::vector<uint8_t>> whole;
    uint64_t t = 1000;
    for (; !out.empty() && t < 100000; t += 50)
        for (const auto& piece : out.pump(t, 0))
            if (in.push(piece, got)) whole.push_back(got);
    check(whole.size() == 2 && whole[0] == small && whole[1] == big, "latent: both arrive whole, the small one first");
    check(t - 1000 >= 4800 && t - 1000 <= 5300, "latent: 50 000 bytes at 10 000/s take 5 s");
    check(!out.push({}, 0) && !out.push(std::vector<uint8_t>(latent::kMaxBlob + 1), 0), "latent: empty and too big refused");
    check(out.push(big, 1000000), "latent: queued again");
    check(out.pump(0, latent::kWindow).empty(), "latent: waits while the lane is full");
    auto p = out.pump(10, 0);
    check(p.size() > 2 && !in.push(p[0], got) && !in.push(p[2], got) && !in.push(p[1], got), "latent: a gap drops the transfer");
}

}  // namespace

constexpr uint64_t kPistol = 0x1B06D571;

int main(int argc, char** argv) {
    std::string addr = argc > 1 ? argv[1] : "127.0.0.1:7799";
    if (argc > 2) g_loss = atof(argv[2]);
    std::string host = addr.substr(0, addr.find(':')), port = addr.substr(addr.find(':') + 1);
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    Client a{"A"}, b{"B"}, joiner{"C"};  // C joins at 10 s
    if (!open(a, host.c_str(), port.c_str()) || !open(b, host.c_str(), port.c_str()) || !open(joiner, host.c_str(), port.c_str())) return 2;
    printf("wire_test against %s, %.0f %% loss each way\n", addr.c_str(), g_loss * 100);
    latentChecks();
    vehStateChecks();

    const uint64_t model = 0xFBF1DAE41545B75Dull;
    uint64_t start = nowMs(), lastMove = 0;
    int jumps = 0;
    bool modelSet = false;
    std::vector<uint32_t> jumpTimes;
    while (nowMs() - start < 15000) {
        uint64_t now = nowMs();
        a.receive(now);
        b.receive(now);
        if (a.id >= 0 && !modelSet) {
            Item it;
            it.kind = ITEM_NODE;
            it.net = static_cast<uint16_t>(a.id);
            it.node = NODE_APPEARANCE;
            it.version = 1;
            it.data.resize(16, 0);
            std::memcpy(it.data.data(), &model, 8);
            a.tx.push(it);
            Item claim;  // and a car of A's
            claim.kind = ITEM_CLAIM;
            claim.local = 1;
            claim.entityKind = ENTITY_VEHICLE;
            a.tx.push(claim);
            modelSet = true;
        }
        static bool helloV[2] = {false, false};
        if (a.id >= 0 && !helloV[0]) { a.blob(10, {}); a.blob(16, {}); helloV[0] = true; }
        if (b.id >= 0 && !helloV[1]) { b.blob(10, {}); b.blob(16, {}); helloV[1] = true; }
        // PvP (only with a server that answered HELLO_COMBAT): at 11 s A hits B twice (the second over the cap),
        // itself, and C (who never said HELLO_COMBAT).
        static bool hitsSent = false;
        if (!hitsSent && a.combat && b.combat && now - start > 11000) {
            a.hit(static_cast<uint16_t>(b.id), 30, kPistol);
            a.hit(static_cast<uint16_t>(a.id), 30, kPistol);
            a.hit(static_cast<uint16_t>(b.id), 900, kPistol);
            if (joiner.id >= 0) a.hit(static_cast<uint16_t>(joiner.id), 30, kPistol);
            hitsSent = true;
        }
        // Vehicles handed over (only with a server that answered): at 5 s B asks for the wheel of A's car (A drives:
        // refused) and for seat 0 (given); at 8 s A gets out and B gets up and asks for the wheel (given: B drives it).
        auto seatAsk = [](Client& c, uint16_t net, int seat, uint8_t take) {
            c.blob(12, {static_cast<uint8_t>(net & 0xFF), static_cast<uint8_t>(net >> 8), static_cast<uint8_t>(static_cast<int8_t>(seat)), take});
        };
        static int stage = 0;
        static uint64_t lastWheelAsk = 0;
        uint64_t el = now - start;
        if (b.vehicles && a.car && stage == 0 && el > 5000) {
            seatAsk(b, a.car, -1, 1);
            seatAsk(b, a.car, 0, 1);
            stage = 1;
        }
        if (b.vehicles && a.car && stage == 1 && el > 8000) {
            Item out;  // A gets out
            out.kind = ITEM_NODE;
            out.net = static_cast<uint16_t>(a.id);
            out.node = NODE_VEHICLE;
            out.version = 3;
            out.data = {0, 0, 0};
            a.tx.push(out);
            seatAsk(b, a.car, 0, 0);  // B leaves seat 0 and asks for the wheel
            seatAsk(b, a.car, -1, 1);
            stage = 2;
            lastWheelAsk = now;
        }
        // B's request and A's "got out" travel on different connections, so under loss the request can reach the
        // server first and be refused. A game asks again (seatStep); so does B, until it drives the car.
        if (stage == 2 && !(b.owners.count(a.car) && b.owners[a.car].first == b.id) && now - lastWheelAsk > 700) {
            seatAsk(b, a.car, -1, 1);
            lastWheelAsk = now;
        }
        static bool inCar = false;
        if (a.car && !inCar) {  // A drives its car: the VEHICLE node says so
            Item it;
            it.kind = ITEM_NODE;
            it.net = static_cast<uint16_t>(a.id);
            it.node = NODE_VEHICLE;
            it.version = 2;
            it.data = {static_cast<uint8_t>(a.car & 0xFF), static_cast<uint8_t>(a.car >> 8), 0xFF};
            a.tx.push(it);
            inCar = true;
        }
        if (now - lastMove >= 50) {
            float t = static_cast<float>(now - start) / 1000.0f;
            Pose p;
            p.pos[0] = -2023.0f + t;
            p.pos[1] = -5686.0f;
            p.pos[2] = 3.0f;
            p.vel[0] = 1.0f;
            p.flags = 1;
            a.move(p, now);
            bool bDrives = a.car && b.owners.count(a.car) && b.owners[a.car].first == b.id;
            if (a.car && !bDrives) {
                Pose c = p;
                c.rot[0] = 2.5f;
                c.rot[1] = -1.25f;
                a.move(c, now, a.car);
            }
            if (bDrives) {  // B's game simulates it now: it reports it, with the epoch the server gave
                Pose c = p;
                c.pos[0] += 100.0f;
                b.move(c, now, a.car);
            }
            Pose q = p;
            q.pos[0] += 5.0f;
            b.move(q, now);
            lastMove = now;
        }
        // Ten jumps, one every 400 ms, from second 3.
        if (a.id >= 0 && now - start > 3000 && jumps < 10 && now - start > 3000 + static_cast<uint64_t>(jumps) * 400) {
            Item it;
            it.kind = ITEM_EVENT;
            it.net = static_cast<uint16_t>(a.id);
            it.t = a.clock.serverNow(now);
            it.event = EVENT_JUMP;
            it.data = {static_cast<uint8_t>(jumps + 1)};
            a.tx.push(it);
            jumpTimes.push_back(it.t);
            ++jumps;
        }
        // Animation sync at 6 s: A gets into its car (MOTION node) and punches B (EVENT_MELEE start and end).
        static bool animSent = false;
        if (a.id >= 0 && b.id >= 0 && a.car && !animSent && now - start > 11000) {
            anim::MotionNode m;
            m.motion = anim::M_RUN;
            m.bits = anim::MB_ENTERING;
            m.enterNet = a.car;
            m.enterSeat = -1;
            Item it;
            it.kind = ITEM_NODE;
            it.net = static_cast<uint16_t>(a.id);
            it.node = anim::NODE_MOTION;
            it.version = 1;
            it.data = anim::motionData(m);
            a.tx.push(it);
            for (uint8_t phase : {uint8_t{1}, uint8_t{0}}) {
                anim::Melee me;
                me.phase = phase;
                me.target = static_cast<uint16_t>(b.id);
                me.weapon = 0xA2719263ull;
                Item ev;
                ev.kind = ITEM_EVENT;
                ev.net = static_cast<uint16_t>(a.id);
                ev.t = a.clock.serverNow(now);
                ev.event = anim::EVENT_MELEE;
                ev.data = anim::meleeData(me);
                a.tx.push(ev);
            }
            animSent = true;
        }
        // VEHSTATE: A says its car's state once it has it; B, once it drives it, says its own.
        static int vehSent = 0;
        if (a.car && vehSent == 0 && now - start > 2000) {
            vehstate::State st;
            st.parts[vehstate::kDoorsOpen] = 1;
            st.parts[vehstate::kBody] = 200;
            st.preset = 0xCAFE1234u;
            a.sendState(a.car, st);
            vehSent = 1;
        }
        if (vehSent == 1 && b.owners.count(a.car) && b.owners[a.car].first == b.id && b.veh.count(a.car)) {
            vehstate::State st = b.veh[a.car].second;
            st.parts[vehstate::kTyres] = 2;
            st.flags = vehstate::kBurnout;
            b.sendState(a.car, st);
            vehSent = 2;
        }
        // OUTFIT: A says what it wears (40 items, two nodes) once it has an id, and 5 s in, a list of 3 (one node).
        static int outfitSent = 0;
        if (a.id >= 0 && outfitSent == 0 && now - start > 1500) {
            outfit::List l;
            for (uint32_t i = 0; i < 40; ++i) l.push_back({0xC0DE0000u + i, i % 4});
            a.sendOutfit(l);
            outfitSent = 1;
        }
        if (outfitSent == 1 && now - start > 5000) {
            a.sendOutfit({{0xBEEF0001u, 0}, {0xBEEF0002u, 1}, {0xBEEF0003u, 2}});
            outfitSent = 2;
        }
        a.tick(now);
        b.tick(now);
        if (now - start > 10000) {
            joiner.receive(now);
            joiner.tick(now);
        }
        Sleep(5);
    }

    printf("results:\n");
    if (b.vehicles) {
        uint16_t car = a.car;
        check(a.vehicles, "both are told the server hands vehicles over");
        bool takenRefused = false;
        for (auto& r : b.refused) takenRefused |= r.first == -1 && r.second == 1;
        check(takenRefused, "B is refused the wheel while A drives");
        check(b.owners.count(car) && b.owners[car].first == b.id && b.owners[car].second == 1, "B drives A's car after A got out (epoch 1)");
        check(a.owners.count(car) && a.owners[car].first == b.id, "A is told B drives it");
        check(a.seats.count({car, -1}) && a.seats[{car, -1}] == b.id, "A is told B sits at the wheel");
        auto c = a.remotes.find(car);
        check(c != a.remotes.end() && !c->second.samples.empty() && c->second.samples.back().second.pos[0] > -2023.0f + 50.0f,
              "A sees the poses B sends of it");
    } else {
        printf("  (the server does not hand vehicles over: those checks skipped)\n");
    }
    check(a.id >= 0 && b.id >= 0, "both welcomed");
    auto f = b.remotes.find(static_cast<uint16_t>(a.id));
    check(f != b.remotes.end(), "B knows A");
    if (f != b.remotes.end()) {
        const Remote& r = f->second;
        check(r.name == "cppA", "B has A's name");
        check(r.model == model, "B has A's model");
        check(r.samples.size() > 20, "B gets A's poses");
        check(a.car != 0, "A got a network id for its car");
        // With a server that hands vehicles over, B drives A's car by the end (checked below).
        if (!b.vehicles) {
            auto c = b.remotes.find(a.car);
            check(c != b.remotes.end() && c->second.kind == ENTITY_VEHICLE && c->second.owner == a.id, "B knows A's car, A's");
            check(c != b.remotes.end() && !c->second.samples.empty() && c->second.samples.back().second.rot[0] == 2.5f &&
                      c->second.samples.back().second.rot[1] == -1.25f,
                  "the car's pitch and roll arrive");
            check(r.vehNet == a.car && r.seat == -1, "B knows A drives it");
        }
        bool ordered = r.events.size() == 10;
        for (size_t i = 0; ordered && i < r.events.size(); ++i) ordered = r.events[i].second == i + 1;
        check(ordered, "B got the 10 jumps once each, in order");
        check(r.haveMotion && r.motion.motion == anim::M_RUN && (r.motion.bits & anim::MB_ENTERING) && r.motion.enterNet == a.car &&
                  r.motion.enterSeat == -1,
              "B knows A gets into its car (MOTION node)");
        check(r.melee.size() == 2 && r.melee[0].phase == 1 && r.melee[1].phase == 0 && r.melee[0].target == b.id &&
                  r.melee[0].weapon == 0xA2719263ull,
              "B got A's punch, start and end (EVENT_MELEE)");
        int32_t worst = 0;
        for (size_t i = 0; i < r.events.size() && i < jumpTimes.size(); ++i)
            worst = std::max(worst, std::abs(tdiff(r.events[i].first, jumpTimes[i])));
        check(worst == 0, "each jump keeps the moment it happened");
        if (!r.samples.empty()) {
            int32_t lag = tdiff(b.clock.serverNow(nowMs()), r.samples.back().first);
            printf("        newest pose of A is %d ms old on B's clock (rtt %d ms)\n", lag, b.clock.rttMs);
            check(lag >= -20 && lag < 400, "A's poses are on B's clock");
        }
    }
    check(a.tx.pending.empty(), "everything A sent was acked");
    if (b.combat) {
        check(a.combat && b.pvpRule == 2, "both are told the server takes hits, rule on");
        bool ok = b.hurts.size() == 2 && b.hurts[0].from == a.id && b.hurts[0].damage == 30 && b.hurts[0].weapon == kPistol &&
                  b.hurts[1].damage == 250;
        check(ok, "B is hurt by A's two hits, once each, the second cut to 250");
        check(a.hurts.empty() && joiner.hurts.empty() && !joiner.combat, "a hit on oneself, or on a client that never said HELLO_COMBAT, goes nowhere");
    } else {
        printf("  (the server does not take hits: the PvP checks skipped)\n");
    }
    {
        auto seen = b.veh.find(a.car);
        check(seen != b.veh.end() && seen->second.second.preset == 0xCAFE1234u && seen->second.second.parts[vehstate::kDoorsOpen] == 1 &&
                  seen->second.second.parts[vehstate::kBody] == 200,
              "B gets A's VEHSTATE of its car");
        auto late = joiner.veh.find(a.car);
        check(joiner.id >= 0 && late != joiner.veh.end() && late->second.second.preset == 0xCAFE1234u,
              "C, who joined later, gets the car's VEHSTATE");
        if (b.vehicles) {
            check(late != joiner.veh.end() && late->second.first == 2 && late->second.second.parts[vehstate::kTyres] == 2 &&
                      late->second.second.flags == vehstate::kBurnout,
                  "C gets the newest one, sent by B after the hand-over");
            auto back = a.veh.find(a.car);
            check(back != a.veh.end() && back->second.first == 2, "A is told the state B sends");
        }
        auto worn = b.outfits.find(static_cast<uint16_t>(a.id));
        check(worn != b.outfits.end() && worn->second.size() == 3 && worn->second[2].hash == 0xBEEF0003u && worn->second[2].variant == 2,
              "B gets A's OUTFIT, the newest list");
        auto lateWorn = joiner.outfits.find(static_cast<uint16_t>(a.id));
        check(lateWorn != joiner.outfits.end() && lateWorn->second.size() == 3 && lateWorn->second[0].hash == 0xBEEF0001u,
              "C, who joined later, gets A's OUTFIT (its stale second part set apart)");
        Writer quit(BYE);
        sendto(joiner.s, reinterpret_cast<const char*>(quit.b.data()), static_cast<int>(quit.b.size()), 0,
               reinterpret_cast<const sockaddr*>(&joiner.server), sizeof joiner.server);
    }

    // A leaves (BYE three times: it may be lost): B is told.
    for (int i = 0; i < 3; ++i) {
        Writer w(BYE);
        sendto(a.s, reinterpret_cast<const char*>(w.b.data()), static_cast<int>(w.b.size()), 0,
               reinterpret_cast<const sockaddr*>(&a.server), sizeof a.server);
    }
    uint64_t t0 = nowMs();
    while (nowMs() - t0 < 4000 && !b.gone.count(static_cast<uint16_t>(a.id))) {
        b.receive(nowMs());
        b.tick(nowMs());
        Sleep(5);
    }
    check(b.gone.count(static_cast<uint16_t>(a.id)) == 1, "B is told A left");
    for (auto& [net, r] : b.remotes)
        printf("        B also sees %u '%s' model 0x%016llX, %zu poses\n", net, r.name.c_str(), (unsigned long long)r.model,
               r.samples.size());
    Writer bye(BYE);
    sendto(b.s, reinterpret_cast<const char*>(bye.b.data()), static_cast<int>(bye.b.size()), 0,
           reinterpret_cast<const sockaddr*>(&b.server), sizeof b.server);
    printf(fails ? "wire_test: %d FAILED\n" : "wire_test: all ok\n", fails);
    return fails ? 1 : 0;
}
