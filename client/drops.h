// Weapons dropped and picked up between players (weapon_drop_sync=1, the default; docs/PROTOCOL.md, "Weapons on the
// ground"). The server holds the list and decides who gets a weapon (server/src/drops.rs); this side says what we
// drop, shows what lies on the ground, asks for one, and gives it to our ped when the server says it is ours.
//
// - After WELCOME we send blob HELLO_DROPS; a server that takes part answers the same and sends what lies on the
//   ground. Until then (an older server, or vimp_weapon_drops off) nothing here runs.
// - Dropping. weapon_drop_on_death=1: when our ped dies, the weapon it last held (not fists or a melee weapon) is
//   dropped where it fell. weapon_drop_key (none by default): the weapon in hand is let go with the game's
//   MAKE_PED_DROP_WEAPON; only when the game really took it out of our inventory (HAS_PED_GOT_WEAPON says no) is the
//   drop sent, and the object the game made for it here is deleted (the server's list is the one everybody sees).
// - On the ground: each weapon within 60 m shows as a tag at its place (its name, and "E: pick up" within reach), as
//   the player tags do. There is no 3D weapon on the ground: no native this build is known to take for making a
//   pickup or a weapon object of a hash (CREATE_PICKUP's arguments are not known).
// - Picking up: weapon_pickup_key (E) within 1.5 m, on foot and alive, asks the server; the first to ask gets it and
//   everyone else sees it go. Ours: given to our ped with the inventory's own add (as GiveWeaponToPed does), and the
//   game's give-weapon steps as a second way (weapon_give_internal).
//
// What the game does not let us do (logged once): a weapon given away on death stays in our own inventory too (no
// native or function is known that takes one weapon out of it), so a death drop is a copy of it, and the weapon is not
// taken back when it respawns. MAKE_PED_DROP_WEAPON is RDR2's signature, called under a guard: if it faults or the
// weapon stays, weapon_drop_key does nothing and says so.
//
// Included by vimp.cpp inside its namespace, after ui.h. Log lines start "drops:". VI:MP's own.
#pragma once

namespace drops {

constexpr uint8_t KIND_HELLO_DROPS = 20, KIND_DROP = 21, KIND_DROPPED = 22, KIND_PICKUP = 23, KIND_PICKED = 24;
constexpr float kShowM = 60.0f, kReachM = 1.5f;
constexpr uint64_t kMakePedDropWeapon = 0x1AFD2C98310B39A2ull, kHasPedGotWeapon = 0x770BD74372134FD0ull;
constexpr uint64_t kDeleteEntity = 0xAE3CBE5BF394C9C9ull;

struct Ground {
    uint32_t id = 0;
    uint16_t by = 0;
    uint64_t weapon = 0;
    uint16_t ammo = 0;
    float pos[3] = {};
    uint64_t asked = 0;  // when we last asked for it (0: not)
};

bool g_srv = false;                   // the server answered HELLO_DROPS
std::map<uint32_t, Ground> g_ground;
uint64_t g_held = 0;                  // the weapon our ped last held (item hash; not fists or melee), while alive
bool g_wasDead = false;
bool g_keyDown = false, g_dropKeyDown = false;
int g_dropNative = -1;                // MAKE_PED_DROP_WEAPON: -1 not looked up, 0 off, 1 on
struct Counts { uint32_t sent = 0, seen = 0, picked = 0, given = 0, refused = 0, gone = 0; } g_n;

std::string nameOf(uint64_t weapon) {
    if (const speclists::Spec* s = speclists::weaponOfItem(static_cast<uint32_t>(weapon))) return s->label;
    char b[24];
    std::snprintf(b, sizeof b, "Weapon %08X", static_cast<uint32_t>(weapon));
    return b;
}

void reset() {
    g_srv = false;
    g_ground.clear();
    g_held = 0;
    g_wasDead = false;
}

void hello() {
    reset();
    if (g_cfg.weaponDropSync) sendBlob(KIND_HELLO_DROPS, {});
}

void sendDrop(uint64_t weapon, uint16_t ammo, const Vector3& at, const char* why) {
    std::vector<uint8_t> b(22);
    std::memcpy(b.data(), &weapon, 8);
    std::memcpy(b.data() + 8, &ammo, 2);
    float p[3] = {at.x, at.y, at.z};
    std::memcpy(b.data() + 10, p, 12);
    sendBlob(KIND_DROP, b);
    ++g_n.sent;
    logf("drops: we dropped %s (0x%08X) at %.1f %.1f %.1f (%s; %u so far)", nameOf(weapon).c_str(), static_cast<uint32_t>(weapon),
         at.x, at.y, at.z, why, g_n.sent);
}

// Our ped gets the weapon: the inventory's own add (what GiveWeaponToPed uses), then the game's give steps.
void give(const Ground& g) {
    Ped me = PLAYER::PLAYER_PED_ID();
    uint32_t item = static_cast<uint32_t>(g.weapon);
    uint32_t ammo = g.ammo ? g.ammo : arm::kAmmo;
    bool ok = false;
    const char* how = "not given";
    if (me.valid() && wsync::on() && wsync::weaponExists(item)) {
        uint64_t inv = wsync::inventoryOf(pedId(me));
        if (inv && wsync::addWeaponItem(inv, item, ammo)) ok = true, how = "inventory add";
        if (!ok && wsync::giveInternalAny(me, item, nullptr) > 0) ok = true, how = "the game's give steps";
    } else if (me.valid()) {
        how = !wsync::on() ? "weapon_give is off or not this build" : "this game has no such weapon";
    }
    if (ok) ++g_n.given;
    logf("drops: picked up #%u, %s (0x%08X, %u rounds): %s", g.id, nameOf(g.weapon).c_str(), item, ammo, how);
    if (ok) ui::notice("Picked up", nameOf(g.weapon), kit::kSun);
}

// Blobs 20, 22 and 24; false: not one of these.
bool onBlob(uint8_t kind, const std::vector<uint8_t>& b, uint64_t now) {
    (void)now;
    if (kind == KIND_HELLO_DROPS) {
        g_srv = true;
        logf("drops: the server keeps weapons on the ground (weapon_drop_on_death %d, weapon_drop_key %s, weapon_pickup_key %s)",
             (int)g_cfg.weaponDropOnDeath, g_cfg.weaponDropKey ? "set" : "none", g_cfg.weaponPickupKey ? "set" : "none");
        return true;
    }
    if (kind == KIND_DROPPED) {
        if (b.size() < 28) return true;
        Ground g;
        std::memcpy(&g.id, b.data(), 4);
        std::memcpy(&g.by, b.data() + 4, 2);
        std::memcpy(&g.weapon, b.data() + 6, 8);
        std::memcpy(&g.ammo, b.data() + 14, 2);
        std::memcpy(g.pos, b.data() + 16, 12);
        if (!std::isfinite(g.pos[0]) || !std::isfinite(g.pos[1]) || !std::isfinite(g.pos[2])) return true;
        g_ground[g.id] = g;
        if (++g_n.seen <= 8 || (g_n.seen & (g_n.seen - 1)) == 0)
            logf("drops: #%u %s on the ground at %.1f %.1f %.1f, dropped by player %u (%u seen so far)", g.id, nameOf(g.weapon).c_str(),
                 g.pos[0], g.pos[1], g.pos[2], g.by, g_n.seen);
        return true;
    }
    if (kind == KIND_PICKED) {
        if (b.size() < 6) return true;
        uint32_t id;
        uint16_t by;
        std::memcpy(&id, b.data(), 4);
        std::memcpy(&by, b.data() + 4, 2);
        auto f = g_ground.find(id);
        if (f == g_ground.end()) return true;
        Ground g = f->second;
        g_ground.erase(f);
        if (by && g_myId >= 0 && by == static_cast<uint16_t>(g_myId)) {
            ++g_n.picked;
            give(g);
        } else {
            ++g_n.gone;
            if (g.asked) logf("drops: #%u went to %s before us", id, by ? ("player " + std::to_string(by)).c_str() : "no one (gone)");
        }
        return true;
    }
    return false;
}

bool guardedDropWeapon(Ped me, Entity& out) {
    __try {
        out = vh::invoke<Entity>(kMakePedDropWeapon, me, FALSE, 0, TRUE, TRUE);  // MAKE_PED_DROP_WEAPON
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool guardedHasWeapon(Ped me, uint32_t item, bool& out) {
    __try {
        out = vh::invoke<BOOL>(kHasPedGotWeapon, me, item, 0, FALSE) != 0;  // HAS_PED_GOT_WEAPON
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void deleteObject(Entity e) {
    if (!e.valid() || !ENTITY::DOES_ENTITY_EXIST(e)) return;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    Entity ref = e;
    __try {
        vh::invoke<void>(kDeleteEntity, reinterpret_cast<Any>(&ref));  // DELETE_ENTITY
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// weapon_drop_key: let the weapon in hand go, if the game really takes it out of our inventory.
void dropHeld(Ped me) {
    uint32_t item = static_cast<uint32_t>(wsync::sendable(me, currentWeapon(me)));
    if (!item || combat::isMelee(arm::normalize(item))) {
        ui::notice("", "Nothing to drop (fists or a melee weapon)", kit::kMist);
        return;
    }
    if (g_dropNative < 0) {
        g_dropNative = nativeExists(kMakePedDropWeapon) && nativeExists(kHasPedGotWeapon) ? 1 : 0;
        if (!g_dropNative) logf("drops: MAKE_PED_DROP_WEAPON or HAS_PED_GOT_WEAPON is not in this game: weapon_drop_key does nothing");
    }
    if (g_dropNative != 1) return;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    Entity obj{};
    if (!guardedDropWeapon(me, obj)) {
        g_dropNative = 0;
        logf("drops: MAKE_PED_DROP_WEAPON faulted (guarded): weapon_drop_key does nothing from now on");
        return;
    }
    bool still = true;
    if (!guardedHasWeapon(me, item, still) || still) {
        logf("drops: MAKE_PED_DROP_WEAPON left %s (0x%08X) in our inventory: not dropped for the others", nameOf(item).c_str(), item);
        ui::notice("", "The game would not let go of " + nameOf(item), kit::kMist);
        return;
    }
    deleteObject(obj);
    sendDrop(item, 0, at, "weapon_drop_key");
}

// Once a frame (from tick()): what we hold, our death, the keys.
void draw(Vector3 mePos, const ui::Cam& cam, uint64_t now);

void step(Ped me, uint64_t now) {
    static bool said = false;
    ui::g_extraTags = draw;
    if (!g_srv || !g_cfg.weaponDropSync || g_myId < 0 || !me.valid()) return;
    bool dead = ENTITY::IS_ENTITY_DEAD(me) != 0;
    static uint64_t lastLook = 0;
    if (!dead && now - lastLook >= 250) {
        lastLook = now;
        uint64_t held = wsync::sendable(me, currentWeapon(me));
        if (held && !combat::isMelee(arm::normalize(held))) g_held = held;
    }
    if (dead && !g_wasDead) {
        if (g_cfg.weaponDropOnDeath && g_held) {
            if (!said) {
                said = true;
                logf("drops: a weapon dropped on death stays in our own inventory too (no way known to take it out)");
            }
            sendDrop(g_held, 0, ENTITY::GET_ENTITY_COORDS(me, FALSE), "we died");
        }
        g_held = 0;
    }
    g_wasDead = dead;
    if (dead) return;
    bool mayKey = gameInFront() && !ui::g_typing && !ui::g_menuOpen && !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE);
    if (g_cfg.weaponDropKey) {
        bool down = mayKey && (GetAsyncKeyState(g_cfg.weaponDropKey) & 0x8000);
        if (down && !g_dropKeyDown) dropHeld(me);
        g_dropKeyDown = down;
    }
    if (g_cfg.weaponPickupKey) {
        bool down = mayKey && (GetAsyncKeyState(g_cfg.weaponPickupKey) & 0x8000);
        if (down && !g_keyDown) {
            Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            Ground* best = nullptr;
            float bestD = kReachM * kReachM;
            for (auto& [id, g] : g_ground) {
                float dx = g.pos[0] - c.x, dy = g.pos[1] - c.y, dz = g.pos[2] - c.z;
                float d2 = dx * dx + dy * dy;
                if (d2 <= bestD && std::fabs(dz) < 2.0f && (!g.asked || now - g.asked > 1000)) best = &g, bestD = d2;
            }
            if (best) {
                best->asked = now;
                std::vector<uint8_t> b(4);
                std::memcpy(b.data(), &best->id, 4);
                sendBlob(KIND_PICKUP, b);
                logf("drops: we ask for #%u, %s", best->id, nameOf(best->weapon).c_str());
            }
        }
        g_keyDown = down;
    }
}

// ui::g_extraTags, from ui::draw (kit::begin done): a tag at each weapon on the ground near us.
void draw(Vector3 mePos, const ui::Cam& cam, uint64_t now) {
    (void)now;
    if (!g_srv || !g_cfg.weaponDropSync || g_ground.empty()) return;
    for (auto& [id, g] : g_ground) {
        float dx = g.pos[0] - mePos.x, dy = g.pos[1] - mePos.y, dz = g.pos[2] - mePos.z;
        float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (dist > kShowM) continue;
        float sx, sy;
        if (!projectWith(ui::reading(), vec(g.pos[0], g.pos[1], g.pos[2] + 0.3f), cam.pos, cam.rot, cam.fov, sx, sy) || sx < -0.1f ||
            sx > 1.1f || sy < -0.1f || sy > 1.1f)
            continue;
        kit::TagView v;
        v.name = nameOf(g.weapon);
        bool reach = dx * dx + dy * dy <= kReachM * kReachM && std::fabs(dz) < 2.0f;
        v.state = reach && g_cfg.weaponPickupKey ? "E: pick up" : "on the ground";
        v.accent = reach ? kit::kSun : kit::kMist;
        v.dist = dist;
        v.sx = sx * kit::W;
        v.sy = sy * kit::H;
        v.k = 0.7f;
        v.fade = std::clamp((kShowM - dist) / (kShowM * 0.4f), 0.0f, 1.0f);
        kit::tag(v);
    }
}

}  // namespace drops
