// The sync report: what this client sent and what it drew of the others, said to the server every 5 s
// (KIND_SYNC_REPORT, proto/src/blob.rs) and to the log every 30 s when something changed (lines start "sync:").
// The server compares it with what it relayed and with every player's weapon node, and logs what does not match
// (server/src/sync.rs): a shot lost on the way, a shot that arrived and was not shown, a copy holding another weapon
// than its player, a copy that does not aim while its player does. An older server ignores the report.
// Included by vimp.cpp inside its namespace, after combatsync.h.
#pragma once

namespace syncrep {

constexpr uint8_t KIND_SYNC_REPORT = 19, kVersion = 1;
constexpr uint8_t kSpawned = 1, kComparable = 2, kWeaponFailed = 4, kPlayerAims = 8, kAimOn = 16, kGunTaskMiss = 32;
constexpr uint64_t kEveryMs = 5000, kSummaryMs = 30000;

uint64_t g_reportAt = 0, g_summaryAt = 0, g_ownSaid = 0;
uint32_t g_reports = 0;

template <typename T> void put(std::vector<uint8_t>& b, T v) {
    size_t at = b.size();
    b.resize(at + sizeof v);
    std::memcpy(b.data() + at, &v, sizeof v);
}
uint16_t clamp16(uint32_t v) { return v > 0xFFFF ? 0xFFFF : static_cast<uint16_t>(v); }

bool counted(uint16_t id, const Remote& rm) { return id != kMirrorId && static_cast<int>(id) != g_myId && rm.kind == ENTITY_PLAYER && !rm.left; }

// Whether the copy's hand can be compared with its player's weapon now: on foot, alive, armed by weaponsync and
// nothing on its way.
bool comparable(const Remote& rm) {
    return rm.spawned && !rm.vehNet && !rm.dead && !rm.guardBlocked && wsync::g_on == 1 && rm.armPed == rm.ped && !rm.arm.arming &&
           !rm.arm.checkAt;
}

void report(uint64_t now) {
    std::vector<uint8_t> b;
    b.push_back(kVersion);
    put<uint32_t>(b, g_ownShots.sentNew);
    size_t countAt = b.size();
    put<uint16_t>(b, 0);
    uint16_t n = 0;
    for (auto& [id, rm] : g_remotes) {
        if (!counted(id, rm) || n == 0xFFFF) continue;
        SyncCounts& s = rm.sync;
        uint8_t flags = 0;
        s.compared = comparable(rm);
        s.held = s.compared ? wsync::heldItem(rm.ped) : 0;
        if (rm.spawned) flags |= kSpawned;
        if (s.compared) flags |= kComparable;
        if (rm.armPed == rm.ped && rm.arm.wrong()) flags |= kWeaponFailed;
        {
            aim::Input ain;
            aim::inputFrom(arm::normalize(rm.weapon) != 0, rm.aiming, rm.aimAt, rm.aimAtWhen, rm.shotAt, rm.shotAtWhen, ain);
            float dummy[3];
            if (aim::wants(ain, now, dummy)) flags |= kPlayerAims;
        }
        if (rm.aimState.on && rm.aimPed == rm.ped) flags |= kAimOn;
        if (s.gunMiss) flags |= kGunTaskMiss;
        put<uint16_t>(b, id);
        put<uint16_t>(b, clamp16(s.gotNew));
        put<uint16_t>(b, clamp16(s.shownNew));
        put<uint16_t>(b, clamp16(s.skippedNew));
        put<uint32_t>(b, s.held);
        b.push_back(flags);
        b.push_back(static_cast<uint8_t>(s.aimFailedNew > 255 ? 255 : s.aimFailedNew));
        s.gotNew = s.shownNew = s.skippedNew = s.aimFailedNew = 0;
        s.gunMiss = false;
        ++n;
    }
    std::memcpy(b.data() + countAt, &n, 2);
    g_ownShots.sentNew = 0;
    sendBlob(KIND_SYNC_REPORT, b);
    if (++g_reports == 1) logf("sync: on: every 5 s the server is told what we sent and what we drew of the others (%u players now); it logs what does not match", n);
}

// One line for us and one per player whose counts changed since the last summary.
void summary() {
    uint64_t own = (static_cast<uint64_t>(g_ownShots.sent) << 40) ^ (static_cast<uint64_t>(g_ownShots.capped) << 20) ^ g_ownAim.blips;
    if (own != g_ownSaid) {
        g_ownSaid = own;
        logf("sync: ours: %u shots sent, %u more fired under 120 ms after one and not sent (at most 8 a second go out); aim flag: %u drops of the "
             "game's held over (not sent)", g_ownShots.sent, g_ownShots.capped, g_ownAim.blips);
    }
    for (auto& [id, rm] : g_remotes) {
        if (!counted(id, rm)) continue;
        SyncCounts& s = rm.sync;
        uint32_t want = arm::normalize(rm.weapon);
        bool wrongWeapon = s.compared && s.held != want;
        uint64_t sig = (static_cast<uint64_t>(s.got) << 44) ^ (static_cast<uint64_t>(s.shown) << 28) ^ (static_cast<uint64_t>(s.skipped) << 16) ^
                       (static_cast<uint64_t>(s.aimOrders) << 36) ^ (static_cast<uint64_t>(s.aimFailed + s.gunMisses) << 8) ^
                       (static_cast<uint64_t>(want) * 31u) ^ s.held ^ (wrongWeapon ? 1ull << 63 : 0) ^ (rm.arm.wrong() ? 1ull << 62 : 0);
        if (sig == s.said) continue;
        s.said = sig;
        std::string why;
        for (int i = 0; i < SKIP_N; ++i)
            if (s.skipWhy[i]) why += (why.empty() ? " (" : ", ") + std::to_string(s.skipWhy[i]) + " " + kShotSkipName[i];
        if (!why.empty()) why += ")";
        uint32_t queued = 0;
        for (auto& ev : rm.events)
            if (ev.kind == EVENT_SHOOT) ++queued;
        char weapon[160];
        if (!s.compared)
            std::snprintf(weapon, sizeof weapon, "its player holds 0x%08X, copy not compared (%s)", want,
                          !rm.spawned ? "no copy" : rm.vehNet ? "in a vehicle" : rm.dead ? "dead" : "being armed");
        else if (s.outfitWant && s.outfitMiss)
            std::snprintf(weapon, sizeof weapon,
                          "its player holds 0x%08X, its copy 0x%08X: %s; outfit %u/%u items (%u missing)", want, s.held,
                          !wrongWeapon ? "ok" : rm.arm.wrong() ? "WRONG (could not be given or drawn)" : "WRONG", s.outfitHave, s.outfitWant,
                          s.outfitMiss);
        else
            std::snprintf(weapon, sizeof weapon, "its player holds 0x%08X, its copy 0x%08X: %s", want, s.held,
                          !wrongWeapon ? "ok" : rm.arm.wrong() ? "WRONG (could not be given or drawn)" : "WRONG");
        logf("sync: player %u (%s): shots %u arrived, %u shown (%u from the gun hand), %u NOT shown%s, %u waiting; weapon: %s; aim: %u orders, "
             "%u refused, %u times not aiming with an order (given again), %u ends",
             id, rm.name.c_str(), s.got, s.shown, s.fromHand, s.skipped, why.c_str(), queued, weapon, s.aimOrders, s.aimFailed, s.gunMisses,
             s.aimEnds);
    }
}

void frame(uint64_t now, bool connected) {
    if (!connected) return;
    if (now - g_reportAt >= kEveryMs) {
        g_reportAt = now;
        report(now);
    }
    if (now - g_summaryAt >= kSummaryMs) {
        g_summaryAt = now;
        summary();
    }
}

}  // namespace syncrep
