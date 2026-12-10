// ui.h: what VI:MP shows on screen while playing (not the F11 debug panel).
//
// - Name tags over each remote player: a dark plate with a slanted edge, the name, a health bar, and under it
//   the state and the distance; it shrinks and fades with distance, the edge turns orange for an armed
//   player and red for one that is down.
// - The connection badge, bottom left: the VI:MP wordmark, a dot (green connected, amber joining, red no
//   answer), the server, our name and the ping.
// - The player list, top right (players_key, F3 by default, shows and hides it), with ourselves first.
// - Notices, top left, when a player comes near or leaves, and when the link drops.
//
// This file turns the game's players into plain views; ui_kit.h draws them (the look, the typeface, the
// colours), and ui_preview.cpp draws the same views without the game.
//
// Included by vimp.cpp inside its anonymous namespace, after the remotes, the settings and worldToScreen;
// ui_kit.h is included at the top of vimp.cpp.
#pragma once

namespace ui {

// ---- settings (read once, from vimp.ini or VIMP_*) --------------------------------------------------
struct UiSettings {
    bool list = true;            // players_list=0: no list
    int listKey = VK_F3;         // players_key=F3
    float tagRange = 150.0f;     // tag_range: no tag past this many metres
    bool notices = true;         // notices=0: no toasts
    float scale = 1.0f;          // ui_scale: everything bigger or smaller
} s;

void load() {
    s.list = iniString("players_list", "1") != "0";
    s.notices = iniString("notices", "1") != "0";
    s.tagRange = static_cast<float>(std::atof(iniString("tag_range", "150").c_str()));
    s.scale = static_cast<float>(std::atof(iniString("ui_scale", "1").c_str()));
    if (s.scale < 0.5f || s.scale > 3.0f) s.scale = 1.0f;
    std::string k = iniString("players_key", "F3");
    int fnum = (k.size() > 1 && (k[0] == 'F' || k[0] == 'f')) ? std::atoi(k.c_str() + 1) : 0;
    if (fnum >= 1 && fnum <= 24) s.listKey = VK_F1 + fnum - 1;
    logf("ui: list %d (key F%d), tag range %.0f m, notices %d, scale %.2f", (int)s.list, s.listKey - VK_F1 + 1,
         s.tagRange, (int)s.notices, s.scale);
}

// ---- the game window and text width ---------------------------------------------------------------
HWND g_game = nullptr;
int g_w = 1920, g_h = 1080;
uint64_t g_lastLook = 0;

BOOL CALLBACK findGame(HWND w, LPARAM best) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(w)) return TRUE;
    wchar_t cls[64] = {};
    GetClassNameW(w, cls, 64);
    if (wcscmp(cls, L"ViceHookOverlay") == 0 || wcscmp(cls, L"ConsoleWindowClass") == 0) return TRUE;
    RECT r;
    GetClientRect(w, &r);
    auto* b = reinterpret_cast<std::pair<HWND, long>*>(best);
    long area = (r.right - r.left) * (r.bottom - r.top);
    if (area > b->second) *b = {w, area};
    return TRUE;
}

void lookAtWindow(uint64_t now) {
    if (now - g_lastLook < 2000 && g_game) return;
    g_lastLook = now;
    std::pair<HWND, long> best{nullptr, 0};
    EnumWindows(findGame, reinterpret_cast<LPARAM>(&best));
    if (!best.first) return;
    g_game = best.first;
    RECT r;
    GetClientRect(g_game, &r);
    if (r.right > 100 && r.bottom > 100) { g_w = r.right; g_h = r.bottom; }
}

// ---- state ------------------------------------------------------------------------------------------
bool g_listShown = true;
int g_maxHealth = 100;  // the largest health seen (ours or anyone's): the full bar
std::map<uint16_t, std::string> g_near;  // players we told the player about
int g_link = 0;  // 0 joining, 1 connected, 2 no answer, 3 refused (for the notices)
uint64_t g_linkSince = 0;

// A notice: `strong` (a name) then the rest, with the colour of its slanted edge. Also in vimp.log.
void notice(const std::string& strong, const std::string& rest, uint32_t colour) {
    if (s.notices) kit::notify(strong, rest, colour);
    logf("ui: %s%s%s", strong.c_str(), strong.empty() ? "" : " ", rest.c_str());
}

uint64_t g_now = 0;

// What a player is doing, for the tag and the list (gender-neutral words), and its colour (0: none).
std::string stateText(const Remote& rm, uint64_t now, uint32_t& colour) {
    colour = 0;
    if (rm.haveHealth && rm.dead) { colour = kit::kDanger; return "down"; }
    if (now - rm.lastShot < 400) { colour = kit::kSunset; return "shooting"; }
    if (rm.aiming) { colour = kit::kSunset; return "aiming"; }
    if (rm.vehNet) return rm.seat < 0 ? "driving" : "passenger";
    if (rm.weapon) { colour = kit::kSunset; return "armed"; }
    return "";
}

float healthOf(const Remote& rm) {
    if (!rm.haveHealth) return -1;
    if (rm.dead) return 0;
    return std::clamp(static_cast<float>(rm.health) / static_cast<float>(g_maxHealth), 0.0f, 1.0f);
}

// ---- name tags --------------------------------------------------------------------------------------
void tag(uint16_t id, const Remote& rm, Vector3 mePos, uint64_t now) {
    Vector3 pp = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
    float dx = pp.x - mePos.x, dy = pp.y - mePos.y, dz = pp.z - mePos.z;
    float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (dist > s.tagRange) return;
    Vector3 head = pp;
    head.z += g_cfg.tagHeight;
    float sx, sy;
    if (!worldToScreen(head, sx, sy) || sx < -0.1f || sx > 1.1f || sy < -0.1f || sy > 1.1f) return;

    kit::TagView v;
    v.name = rm.name.empty() ? "#" + std::to_string(id) : rm.name;
    uint32_t c = 0;
    v.state = stateText(rm, now, c);
    v.accent = c ? c : kit::kSand;
    v.down = rm.haveHealth && rm.dead;
    v.health = healthOf(rm);
    v.dist = dist;
    v.sx = sx * kit::W;
    v.sy = sy * kit::H;
    // Closer is bigger; past 60% of the range it fades out.
    v.k = 0.75f + 0.25f * std::clamp(1.0f - (dist - 5.0f) / 60.0f, 0.0f, 1.0f);
    v.fade = std::clamp((s.tagRange - dist) / (s.tagRange * 0.4f), 0.0f, 1.0f);
    v.talking = g_voiceOn && g_voice.talking(id, now);
    kit::tag(v);
}

// ---- connection badge (bottom left) -------------------------------------------------------------------
void badge(uint64_t now) {
    int link = !g_refused.empty() ? 3 : (g_myId < 0 ? 0 : (g_lastPong && now - g_lastPong > 6000 ? 2 : 1));
    if (link != g_link) {
        if (link == 1 && g_link != 1) notice("", "Connected to " + g_cfg.server, kit::kOk);
        if (link == 2) notice("", "Lost the connection to the server", kit::kDanger);
        if (link == 3) notice("", "The server refused the connection", kit::kDanger);
        g_link = link;
        g_linkSince = now;
    }
    kit::BadgeView v;
    v.link = link;
    v.server = g_cfg.server;
    v.name = g_cfg.name;
    v.reason = g_refused;
    v.ping = g_clock.rttMs;
    kit::badge(v);
}

// ---- player list (top right) ----------------------------------------------------------------------------
struct Row { uint16_t id; std::string name; float dist; const Remote* rm; };

void playerList(const std::vector<Row>& rows, bool meValid) {
    if (!s.list || !g_listShown) return;
    std::vector<kit::RowView> out;
    if (meValid && g_myId >= 0) {
        kit::RowView me;
        me.name = g_cfg.name;
        me.state = "you";
        me.colour = kit::kSun;
        me.me = true;
        me.talking = g_voiceOn && g_voice.selfTalking(g_now);
        if (g_sentHealth != INT32_MIN) {
            bool dead = (g_sentHealth >> 16) & 1;
            me.health = dead ? 0 : std::clamp(static_cast<float>(static_cast<int16_t>(g_sentHealth & 0xFFFF)) / static_cast<float>(g_maxHealth), 0.0f, 1.0f);
        }
        out.push_back(me);
    }
    size_t n = std::min<size_t>(rows.size(), 12);
    for (size_t i = 0; i < n; ++i) {
        const Remote& rm = *rows[i].rm;
        kit::RowView r;
        r.name = rows[i].name;
        uint32_t c = 0;
        r.state = stateText(rm, g_now, c);
        r.colour = c ? c : kit::kOk;
        r.down = rm.haveHealth && rm.dead;
        r.health = healthOf(rm);
        r.dist = rows[i].dist;
        r.talking = g_voiceOn && g_voice.talking(rows[i].id, g_now);
        out.push_back(r);
    }
    char sum[48], key[8];
    snprintf(sum, sizeof sum, "%zu near", rows.size());
    snprintf(key, sizeof key, "F%d", s.listKey - VK_F1 + 1);
    kit::playerList(out, rows.size() - n, "PLAYERS", sum, key);
}

// ---- text chat ------------------------------------------------------------------------------------------
// T opens the entry line, Enter sends, Esc closes. While it is open the game gets no keyboard. Lines go to
// the server as a KIND_CHAT blob; what comes back (ours too) is shown by onChat. See docs/PROTOCOL.md.
constexpr size_t kMaxChatChars = 150;  // the server cuts longer lines (proto blob::MAX_CHAT_CHARS)
bool g_typing = false;
std::string g_entry;                   // UTF-8
wchar_t g_dead = 0;                    // a dead key (´ ¨ ` ^ ~) waiting for its letter
int g_chatKey = 'T';                   // chat_key=T (a letter or F1-F24)
bool g_chatOn = true;                  // chat=0: no chat at all (the settings menu turns it on and off)
bool g_menuOpen = false;               // the settings menu (settings.h) has the keyboard

size_t utf8Count(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

void popChar(std::string& s) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
}

// A dead key and a letter as one character (´ + a = á), as Windows would compose them.
std::wstring compose(wchar_t dead, wchar_t c) {
    wchar_t mark = dead == 0x00B4 || dead == L'\'' ? 0x0301 : dead == 0x00A8 || dead == L'"' ? 0x0308
                 : dead == L'`' ? 0x0300 : dead == L'^' ? 0x0302 : dead == L'~' ? 0x0303 : 0;
    if (!mark) return std::wstring(1, dead) + c;
    wchar_t pair[3] = {c, mark, 0}, out[8] = {};
    int n = NormalizeString(NormalizationC, pair, 2, out, 8);
    if (n == 1) return std::wstring(1, out[0]);
    return c == L' ' ? std::wstring(1, dead) : std::wstring(1, dead) + c;
}

// The characters a key makes with the keyboard layout of the game's window and the modifiers held now.
std::wstring keyChars(DWORD vk, BYTE scan, bool& dead) {
    BYTE st[256] = {};
    for (int k : {VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU})
        if (GetAsyncKeyState(k) & 0x8000) st[k] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) st[VK_CAPITAL] = 1;
    // Ctrl alone makes control characters; AltGr (Ctrl+Alt) makes @, # and the like.
    if ((st[VK_CONTROL] & 0x80) && !(st[VK_MENU] & 0x80)) return L"";
    HKL layout = GetKeyboardLayout(g_game ? GetWindowThreadProcessId(g_game, nullptr) : 0);
    wchar_t buf[8] = {};
    // Flag 4: leave the system's own dead-key state alone (the game's window keeps its own).
    int n = ToUnicodeEx(vk, scan, st, buf, 8, 4, layout);
    dead = n < 0;
    if (n < 0) return std::wstring(1, buf[0]);
    return n > 0 ? std::wstring(buf, n) : L"";
}

void sendChat(const std::string& line);  // vimp.cpp

void onKey(DWORD key, WORD, BYTE scan, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (!g_chatOn || isUp || g_menuOpen) return;
    if (!g_typing) {
        // Only once in the world and joined, and only on a fresh press (not the key repeating).
        if (static_cast<int>(key) == g_chatKey && !wasDown && g_myId >= 0) {
            g_typing = true;
            g_entry.clear();
            g_dead = 0;
        }
        return;
    }
    if (key == VK_RETURN) {
        if (!g_entry.empty()) sendChat(g_entry);
        g_typing = false;
        return;
    }
    if (key == VK_ESCAPE) { g_typing = false; return; }
    if (key == VK_BACK) { popChar(g_entry); g_dead = 0; return; }
    bool dead = false;
    std::wstring w = keyChars(key, scan, dead);
    if (w.empty()) return;
    if (dead) { g_dead = w[0]; return; }
    if (g_dead) { w = compose(g_dead, w[0]) + w.substr(1); g_dead = 0; }
    for (wchar_t c : w) {
        if (c < 0x20 || c == 0x7F || utf8Count(g_entry) >= kMaxChatChars) continue;
        g_entry += kit::narrow(std::wstring(1, c));
    }
}

void chatLoad() {
    g_chatOn = iniString("chat", "1") != "0";
    std::string k = iniString("chat_key", "T");
    if (k.size() == 1 && std::isalnum(static_cast<unsigned char>(k[0]))) g_chatKey = std::toupper(static_cast<unsigned char>(k[0]));
    else if (k.size() > 1 && (k[0] == 'F' || k[0] == 'f') && std::atoi(k.c_str() + 1) >= 1 && std::atoi(k.c_str() + 1) <= 24)
        g_chatKey = VK_F1 + std::atoi(k.c_str() + 1) - 1;
    keyboardHandlerRegister(onKey);  // always: the settings menu may turn the chat on later
    logf("ui: chat %d (key %s)", (int)g_chatOn, k.c_str());
}

// A KIND_CHAT blob from the server: u16 sender (0: the server), string name, string line (u16 lengths).
void onChat(const std::vector<uint8_t>& b) {
    auto str = [&](size_t& at, std::string& out) {
        if (at + 2 > b.size()) return false;
        size_t n = b[at] | (b[at + 1] << 8);
        if (at + 2 + n > b.size()) return false;
        out.assign(reinterpret_cast<const char*>(b.data() + at + 2), n);
        at += 2 + n;
        return true;
    };
    if (b.size() < 2) return;
    uint16_t from = static_cast<uint16_t>(b[0] | (b[1] << 8));
    size_t at = 2;
    std::string name, line;
    if (!str(at, name) || !str(at, line)) return;
    logf("chat: %s%s%s", name.empty() ? "(server)" : name.c_str(), ": ", line.c_str());
    if (!g_chatOn) return;
    kit::chatLine(from ? name : "", line, from == static_cast<uint16_t>(g_myId) ? kit::kSun : kit::nameColour(from));
}

// ---- every frame ---------------------------------------------------------------------------------------
// Draws the tags, the list and the badge; returns how many players are near (shown as peds).
int draw(Ped me, bool meValid, uint64_t now) {
    static bool loaded = false;
    if (!loaded) { load(); chatLoad(); loaded = true; }
    g_now = now;
    lookAtWindow(now);
    if (!kit::g_log) kit::g_log = [](const char* m) { logf("%s", m); };
    kit::begin(g_w, g_h, s.scale, now);
    if ((GetAsyncKeyState(s.listKey) & 1) && !g_menuOpen) g_listShown = !g_listShown;
    if (g_sentHealth != INT32_MIN) g_maxHealth = std::max<int>(g_maxHealth, static_cast<int16_t>(g_sentHealth & 0xFFFF));

    Vector3 mePos = meValid ? ENTITY::GET_ENTITY_COORDS(me, FALSE) : vec(0, 0, 0);
    std::vector<Row> rows;
    std::map<uint16_t, std::string> seen;
    for (auto& [id, rm] : g_remotes) {
        if (rm.kind != ENTITY_PLAYER || id == kMirrorId) continue;
        if (rm.haveHealth) g_maxHealth = std::max<int>(g_maxHealth, rm.health);
        std::string name = rm.name.empty() ? "#" + std::to_string(id) : rm.name;
        seen[id] = name;
        float dist = -1;
        if (rm.spawned && meValid) {
            Vector3 pp = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
            float dx = pp.x - mePos.x, dy = pp.y - mePos.y, dz = pp.z - mePos.z;
            dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        rows.push_back({id, name, dist, &rm});
    }
    // The mirror (mirror=1) is a remote too: it gets a tag, but no list row nor notices.
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if ((a.dist < 0) != (b.dist < 0)) return a.dist >= 0;
        return a.dist < b.dist;
    });

    // Notices: someone came near or left. Names arrive a moment after the entity: wait for one.
    for (auto& [id, name] : seen) {
        if (g_near.count(id)) continue;
        const Remote& rm = g_remotes[id];
        if (rm.name.empty() && now - rm.firstSeen < 3000) continue;
        g_near[id] = name;
        notice(name, "is near", kit::kAqua);
    }
    for (auto it = g_near.begin(); it != g_near.end();) {
        if (!seen.count(it->first)) { notice(it->second, "left", kit::kMist); it = g_near.erase(it); }
        else ++it;
    }

    int shown = 0;
    // Far ones first, so the near tags are on top.
    std::vector<std::pair<float, uint16_t>> order;
    for (auto& [id, rm] : g_remotes) {
        if (!rm.spawned || rm.kind != ENTITY_PLAYER) continue;
        if (id != kMirrorId) ++shown;
        Vector3 pp = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        float dx = pp.x - mePos.x, dy = pp.y - mePos.y;
        order.push_back({dx * dx + dy * dy, id});
    }
    std::sort(order.rbegin(), order.rend());
    if (g_cfg.tags && meValid)
        for (auto& [d2, id] : order) tag(id, g_remotes[id], mePos, now);

    playerList(rows, meValid);
    kit::notices();
    if (g_typing) {
        if (!g_chatOn) g_typing = false;
        // Closed when we leave the server or the world; the game gets no keys while it is open.
        if (g_myId < 0 || !meValid) g_typing = false;
        else blockGameInput(VH_BLOCK_KEYBOARD);
    }
    kit::chat(g_typing, g_entry);
    badge(now);
    return shown;
}

}  // namespace ui
