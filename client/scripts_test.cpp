// scripts_test: the client scripts (scripts.cpp) against a real vimp-server, with no game.
//
//   vimp-server --bind 127.0.0.1:7799 --cfg <server.cfg>
//   scripts_test [127.0.0.1:7799] [seconds 12]
//
//   scripts_test --prompts   (no server: the interaction prompts API, checked here; exit code 0 when it holds)
//
// One client: joins, says HELLO_SCRIPTS, gets the resources and runs their client scripts here,
// with natives answered by stubs (zeros; PlayerPedId a ped, GetEntityCoords a fixed place).
// Prints what the scripts log. Exit code 0 when resources started and no script error happened.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cstdio>
#include <cstring>

#include "main.h"
#include "scripts.h"
#include "voice.h"
#include "wire.h"

#pragma comment(lib, "ws2_32.lib")

using namespace wire;

// ---- native stubs (what ViceHook.dll gives in the game) ----
namespace {
uint64_t g_nativeId = 0;
uint64_t g_cells[16];
int g_nativeCalls = 0;
}  // namespace

VH_API void nativeInit(uint64_t id) {
    g_nativeId = id;
    ++g_nativeCalls;
}
VH_API void nativePush64(uint64_t) {}
VH_API uint64_t* nativeCall() {
    memset(g_cells, 0, sizeof g_cells);
    if (g_nativeId == 0x6471F11FF69D8A77ull) {  // PLAYER_PED_ID
        g_cells[0] = 0x1111;
        g_cells[1] = 0x2222;
    } else if (g_nativeId == 0x6C660BB25792A0F9ull) {  // GET_ENTITY_COORDS
        float v[4] = {-2349.1f, -5531.3f, 7.0f, 0};
        memcpy(g_cells, v, sizeof v);
    }
    return g_cells;
}
VH_API BOOL nativeExists(uint64_t) { return TRUE; }

namespace {

SOCKET g_s = INVALID_SOCKET;
sockaddr_in g_server{};
int g_id = -1;
RelSend g_tx;
RelRecv g_rx;
std::vector<uint8_t> g_blob;
uint8_t g_blobKind = 0;
int g_errors = 0;
int g_blobs[8] = {};
int g_rels = 0;

void send(const Writer& w) {
    sendto(g_s, reinterpret_cast<const char*>(w.b.data()), static_cast<int>(w.b.size()), 0,
           reinterpret_cast<const sockaddr*>(&g_server), sizeof g_server);
}

void sendBlob(uint8_t kind, const std::vector<uint8_t>& body) {
    size_t off = 0;
    do {
        size_t n = std::min(kMaxData, body.size() - off);
        Item it;
        it.kind = ITEM_BLOB;
        it.blobKind = kind;
        it.more = off + n < body.size() ? 1 : 0;
        it.data.assign(body.begin() + off, body.begin() + off + n);
        g_tx.push(it);
        off += n;
    } while (off < body.size());
}

void receive() {
    uint8_t buf[1500];
    for (;;) {
        int n = recv(g_s, reinterpret_cast<char*>(buf), sizeof buf, 0);
        if (n < 3) break;
        Reader r{buf + 3, static_cast<size_t>(n - 3)};
        switch (buf[2]) {
        case WELCOME: {
            uint16_t got = r.get<uint16_t>();
            if (r.ok && g_id < 0) {
                g_id = got;
                printf("welcome, id %d\n", g_id);
                sendBlob(1, {});  // HELLO_SCRIPTS
            }
            break;
        }
        case REFUSE:
            printf("refused: %s\n", r.str().c_str());
            exit(2);
        case REL: {
            uint32_t sq = r.get<uint32_t>();
            Item it = r.item();
            ++g_rels;
            if (!r.ok) { printf("bad REL item kind %u\n", it.kind); break; }
            for (const Item& got : g_rx.onRel(sq, std::move(it))) {
                if (got.kind != ITEM_BLOB) continue;
                if (g_blobKind != got.blobKind) {
                    g_blob.clear();
                    g_blobKind = got.blobKind;
                }
                g_blob.insert(g_blob.end(), got.data.begin(), got.data.end());
                if (!got.more) {
                    std::vector<uint8_t> body;
                    body.swap(g_blob);
                    g_blobKind = 0;
                    ++g_blobs[got.blobKind];
                    scripts::onBlob(got.blobKind, body);
                }
            }
            break;
        }
        case ACK: {
            uint32_t upto = r.get<uint32_t>(), mask = r.get<uint32_t>();
            if (r.ok) g_tx.onAck(upto, mask);
            break;
        }
        default: break;
        }
    }
}

// ---- --prompts: AddInteractionPrompt and friends, without a server ---------------------------------------
std::vector<std::string> g_lines;

std::vector<uint8_t> blobStr(const std::string& s) {
    std::vector<uint8_t> b{static_cast<uint8_t>(s.size() & 0xFF), static_cast<uint8_t>(s.size() >> 8)};
    b.insert(b.end(), s.begin(), s.end());
    return b;
}

void startLocal(const std::string& res, const std::string& file, const std::string& src) {
    std::vector<uint8_t> f = blobStr(res), p = blobStr(file);
    f.insert(f.end(), p.begin(), p.end());
    f.insert(f.end(), src.begin(), src.end());
    scripts::onBlob(3, f);  // FILE
    std::vector<uint8_t> s = blobStr(res);
    s.insert(s.end(), p.begin(), p.end());
    scripts::onBlob(4, s);  // START
}

int count(const std::string& needle) {
    int n = 0;
    for (auto& l : g_lines) n += l.find(needle) != std::string::npos;
    return n;
}

int promptTests() {
    scripts::Env env;
    env.log = [](const char* line) { printf("%s\n", line); g_lines.push_back(line); };
    env.myServerId = []() { return 1; };
    env.myName = []() { return std::string("scripts_test"); };
    env.remotes = []() { return std::vector<scripts::Env::Remote>{}; };
    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    scripts::init(env, tmp);
    const char* src = R"(
        local a = AddInteractionPrompt({ coords = vector3(1.0, 2.0, 3.0), key = 'F', text = 'Examine',
            onPress = function(id) print('onPress ' .. id) end })
        local b = AddInteractionPrompt({ entity = PlayerPedId(), offset = vector3(0.0, 0.0, 1.0), key = 'e', text = 'Wave',
            distance = 3.0, range = 20.0 })
        local p = AddInteractionPrompt({ player = 1, offset = { 0, 0, 2 }, text = 'Me' })
        SetInteractionPromptText(b, 'Wave back')
        local c = AddInteractionPrompt({ coords = { x = 0, y = 0, z = 0 }, text = 'Gone' })
        RemoveInteractionPrompt(c)
        print('bad key', pcall(AddInteractionPrompt, { coords = vector3(0, 0, 0), key = 'NOPE' }))
        print('no place', pcall(AddInteractionPrompt, { text = 'x' }))
        AddEventHandler('vimp:promptPressed', function(id) print('event ' .. id) end)
        print('ids ' .. a .. ' ' .. b .. ' ' .. p)
        CreateThread(function()
            while true do
                DrawText3D(5.0, 6.0, 7.0, 'hello')
                DrawPrompt3D(vector3(8.0, 9.0, 10.0), 'G', 'Grab')
                if IsInteractionPromptJustPressed(a) then print('just ' .. a) end
                Wait(0)
            end
        end)
    )";
    int fails = 0;
    auto check = [&](bool ok, const char* what) {
        printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
        fails += !ok;
    };
    startLocal("ptest", "c.lua", src);
    scripts::tick();
    std::vector<scripts::Prompt> ps = scripts::prompts();
    check(count("ids 1 2 3") == 1, "AddInteractionPrompt returns ids");
    check(count("bad key false") == 1 && count("unknown key NOPE") == 1, "an unknown key is an error");
    check(count("no place false") == 1, "a prompt needs coords, entity or player");
    check(ps.size() == 5, "three prompts and two things drawn this frame");
    auto find = [&](int id) -> const scripts::Prompt* {
        for (auto& p : ps) if (p.id == id) return &p;
        return nullptr;
    };
    const scripts::Prompt* a = find(1);
    const scripts::Prompt* b = find(2);
    const scripts::Prompt* me = find(3);
    check(a && a->pos.x == 1 && a->pos.y == 2 && a->pos.z == 3 && a->key == "F" && a->vk == 'F' && a->text == "Examine" &&
              a->distance == 2.0f && a->range == 10.0f, "a prompt at a place, with the defaults");
    check(b && std::fabs(b->pos.z - 8.0f) < 0.01f && b->pos.x == -2349.1f && b->text == "Wave back" && b->vk == 'E' &&
              b->distance == 3.0f && b->range == 20.0f, "a prompt on an entity, its offset and new text");
    check(me && std::fabs(me->pos.z - 9.0f) < 0.01f, "a prompt on a player (ourselves), offset as a table");
    int text3d = 0, prompt3d = 0;
    for (auto& p : ps) {
        if (p.id == 0 && p.key.empty() && p.text == "hello" && p.pos.z == 7) ++text3d;
        if (p.id == 0 && p.key == "G" && p.text == "Grab" && p.pos.x == 8) ++prompt3d;
    }
    check(text3d == 1 && prompt3d == 1, "DrawText3D and DrawPrompt3D, vector or numbers");
    scripts::tick();
    check(scripts::prompts().size() == 5, "what is drawn every frame does not pile up");
    scripts::promptPressed(1);
    scripts::promptPressed(99);  // no such prompt: ignored
    for (int i = 0; i < 4; ++i) scripts::tick();
    check(count("onPress 1") == 1, "a press runs onPress once");
    check(count("event 1") == 1, "a press raises vimp:promptPressed once");
    check(count("just 1") == 1, "IsInteractionPromptJustPressed is true for one tick");
    scripts::onBlob(5, std::vector<uint8_t>{'p', 't', 'e', 's', 't'});  // STOP
    check(scripts::prompts().empty(), "stopping the resource takes its prompts away");
    startLocal("ptest", "c.lua", src);
    scripts::tick();
    check(scripts::prompts().size() == 5, "started again, it has its prompts again");
    startLocal("ptest", "c.lua", "print('second version')");
    scripts::tick();
    check(scripts::prompts().empty(), "a restart (START over a running resource) drops the old version's prompts");
    printf("prompts: %d failed\n", fails);
    return fails ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--prompts") == 0) return promptTests();
    std::string addr = argc > 1 ? argv[1] : "127.0.0.1:7799";
    int seconds = argc > 2 ? atoi(argv[2]) : 12;
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    g_s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nb = 1;
    ioctlsocket(g_s, FIONBIO, &nb);
    g_server.sin_family = AF_INET;
    size_t colon = addr.find(':');
    g_server.sin_port = htons(static_cast<u_short>(atoi(addr.c_str() + colon + 1)));
    inet_pton(AF_INET, addr.substr(0, colon).c_str(), &g_server.sin_addr);

    scripts::Env env;
    env.sendBlob = [](uint8_t kind, const std::vector<uint8_t>& body) { sendBlob(kind, body); };
    env.log = [](const char* line) {
        printf("%s\n", line);
        if (strstr(line, "script error")) ++g_errors;
    };
    env.myServerId = []() { return g_id; };
    env.myName = []() { return std::string("scripts_test"); };
    env.remotes = []() { return std::vector<scripts::Env::Remote>{}; };
    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    scripts::init(env, tmp);

    uint64_t start = GetTickCount64(), lastHello = 0, lastPing = 0;
    while (GetTickCount64() - start < static_cast<uint64_t>(seconds) * 1000) {
        uint64_t now = GetTickCount64();
        receive();
        if (g_id < 0 && now - lastHello >= 300) {
            Writer w(HELLO);
            w.put<uint16_t>(kVersion);
            w.str("scripts_test");
            send(w);
            lastHello = now;
        }
        if (now - lastPing >= 1000) {
            Writer w(PING);
            w.put<uint64_t>(now);
            send(w);
            lastPing = now;
        }
        scripts::tick();
        if (g_id >= 0) g_tx.due(now, 32, [](const Writer& w) { send(w); });
        if (g_rx.ackDue) {
            send(g_rx.ack());
            g_rx.ackDue = false;
        }
        static uint64_t lastStat = 0;
        if (now - lastStat >= 1000) {
            lastStat = now;
            printf("t=%llus rel=%d blobs: event %d file %d start %d state %d convar %d\n", (unsigned long long)((now - start) / 1000), g_rels,
                   g_blobs[2], g_blobs[3], g_blobs[4], g_blobs[6], g_blobs[7]);
        }
        Sleep(16);
    }
    {
        const voice::Scripted& v = voice::scripted();
        printf("voice from scripts: %s, channel %d, %zu listened, target %s (%zu channels, %zu players), heard at %.1f m\n",
               v.active ? "set" : "not set", v.channel, v.listens.size(), v.hasTarget ? "set" : "none",
               v.targetChannels.size(), v.targetPlayers.size(), v.proximity);
    }
    send(Writer(BYE));
    printf("resources running: %zu, natives called: %d, script errors: %d\n", scripts::running(), g_nativeCalls, g_errors);
    return scripts::running() > 0 && g_errors == 0 ? 0 : 1;
}
