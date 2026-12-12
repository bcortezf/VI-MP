// ui_preview: draws VI:MP's in-game interface (ui_kit.h) on a picture, without the game.
//
//   ui_preview <background.jpg> <out.png> [width height] [scene]
//
// It stands in for ViceHook's overlay: rectangles, Segoe UI text and images, painted with GDI+ in the same
// order. Scenes: 0 everything (every part with sample players), 1 joining, 2 no answer, 4 the settings menu,
// 5 voice (we talk, two others talk), 6 the menu's voice rows, 7 voice problems (no reply, silent microphone),
// 8 waiting on playerConnecting, 9 refused with a long reason, 10 the menu's debug page (more rows than fit: scrolled).
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

void drawRect(float x, float y, float w, float h, uint32_t rgba);
void drawText(const char* utf8, float x, float y, float size, uint32_t rgba, int align);
int createTexture(const char* utf8Path);
void drawImage(int texture, float x, float y, float w, float h, float opacity);

#include "ui_kit.h"

namespace {
Gdiplus::Graphics* g_out = nullptr;
int g_w = 1920, g_h = 1080;
std::vector<Gdiplus::Bitmap*> g_tex;
Gdiplus::Color colour(uint32_t c) { return Gdiplus::Color(c & 0xFF, (c >> 24) & 0xFF, (c >> 16) & 0xFF, (c >> 8) & 0xFF); }
}  // namespace

void drawRect(float x, float y, float w, float h, uint32_t rgba) {
    Gdiplus::SolidBrush b(colour(rgba));
    g_out->FillRectangle(&b, x * g_w, y * g_h, w * g_w, h * g_h);
}
void drawText(const char* utf8, float x, float y, float size, uint32_t rgba, int) {
    Gdiplus::Font f(L"Segoe UI", size * g_h, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush b(colour(rgba));
    std::wstring w = kit::wide(utf8);
    g_out->DrawString(w.c_str(), -1, &f, Gdiplus::PointF(x * g_w, y * g_h), &b);
}
int createTexture(const char* utf8Path) {
    g_tex.push_back(Gdiplus::Bitmap::FromFile(kit::wide(utf8Path).c_str()));
    return static_cast<int>(g_tex.size()) - 1;
}
void drawImage(int t, float x, float y, float w, float h, float opacity) {
    if (t < 0 || t >= static_cast<int>(g_tex.size())) return;
    Gdiplus::ColorMatrix m = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, opacity, 0}, {0, 0, 0, 0, 1}}};
    Gdiplus::ImageAttributes at;
    at.SetColorMatrix(&m);
    Gdiplus::Bitmap* b = g_tex[t];
    g_out->DrawImage(b, Gdiplus::RectF(x * g_w, y * g_h, w * g_w, h * g_h), 0, 0, static_cast<Gdiplus::REAL>(b->GetWidth()),
                     static_cast<Gdiplus::REAL>(b->GetHeight()), Gdiplus::UnitPixel, &at);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { fwprintf(stderr, L"ui_preview <background> <out.png> [width height] [scene]\n"); return 2; }
    if (argc >= 5) { g_w = _wtoi(argv[3]); g_h = _wtoi(argv[4]); }
    int scene = argc >= 6 ? _wtoi(argv[5]) : 0;
    kit::g_log = [](const char* s) { fprintf(stderr, "%s\n", s); };
    if (!kit::init()) return 1;
    Gdiplus::Bitmap canvas(g_w, g_h, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&canvas);
    g_out = &g;
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    {
        Gdiplus::Bitmap back(argv[1]);
        if (back.GetLastStatus() == Gdiplus::Ok) g.DrawImage(&back, 0, 0, g_w, g_h);
        else g.Clear(Gdiplus::Color(255, 60, 90, 120));
    }
    g.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

    using namespace kit;
    // Two passes: the first one renders the textures (a few per frame), as the first frames of a game would.
    for (int pass = 0; pass < 12; ++pass) {
        if (pass) {
            Gdiplus::Bitmap back(argv[1]);
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            if (back.GetLastStatus() == Gdiplus::Ok) g.DrawImage(&back, 0, 0, g_w, g_h);
            else g.Clear(Gdiplus::Color(255, 60, 90, 120));
            g.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
        }
        begin(g_w, g_h, 1.0f, 100000);
        float sx = g_w / 1920.f, sy = g_h / 1080.f;
        if (scene == 0) {
            TagView c{"Sofia", "down", kDanger, true, 0, 62, 1240 * sx, 545 * sy, 0.78f, 0.85f};
            TagView a{"Lucia", "", kSand, false, 0.82f, 4, 606 * sx, 262 * sy, 1, 1};
            TagView b{"Mateo", "armed", kSunset, false, 0.46f, 5, 700 * sx, 156 * sy, 1, 1};
            tag(c); tag(a); tag(b);
            std::vector<RowView> rows = {
                {"Alex", "you", kSun, false, true, 1.0f, -1}, {"Lucia", "", kOk, false, false, 0.82f, 4},
                {"Mateo", "armed", kSunset, false, false, 0.46f, 5}, {"Tomas R.", "driving", kOk, false, false, 1.0f, 38},
                {"Sofia", "down", kDanger, true, false, 0, 62}, {"TheLongestPlayerNameInLeonida", "passenger", kOk, false, false, 0.64f, 1200}};
            playerList(rows, 42, "PLAYERS", "5 near", "F3");
            if (pass == 0) {
                g_notices.clear(); g_chat.clear();
                notify("Vale", "left", kMist);
                notify("", "Unstable connection · 212 ms", kWarn);
                notify("Tomas R.", "is near", kAqua);
                for (auto& n : g_notices) n.born = g_now - 1000;
                chatLine("", "Tomas R. joined the server", kMist);
                chatLine("Lucia", "heading to the port, race at 10", kAqua);
                chatLine("Mateo", "coming, can someone pick me up", kSunset);
                chatLine("Tomas R.", "on my way, I am in Ocean Beach", kFlamingo);
            }
            notices();
            chat(true, "give me 2 min");
            badge({1, "Leonida Roleplay", "Alex", "", 38});
        } else if (scene == 4) {
            // The settings menu (settings.h) over the badge and the list.
            playerList({{"Alex", "you", kSun, false, true, 1.0f, -1}}, 0, "PLAYERS", "0 near", "F3");
            badge({1, "Leonida Roleplay", "Alex", "", 38});
            MenuView v;
            v.keyName = "F2";
            v.sel = 1;
            v.status = "Saved";
            v.rows = {{"Interface", "Debug panel", "", "The network and sync panel, top left, and the world marks.", 0},
                      {"Interface", "Name tags", "", "Names, health and state over other players.", 1},
                      {"Interface", "Name tag distance", "150 m", "", -1, 0.5f},
                      {"Interface", "Player list", "", "", 1},
                      {"Interface", "Notices", "", "", 1},
                      {"Interface", "Text chat", "", "", 1},
                      {"Interface", "Interface size", "100%", "", -1, 0.4f},
                      {"Voice", "Voice chat", "", "", 1},
                      {"Voice", "Talk", "Push to talk", ""},
                      {"Voice", "Voice volume", "100%", "", -1, 4 / 7.f},
                      {"Voice", "Microphone gain", "100%", "", -1, 0.4f}};
            menu(v);
        } else if (scene == 5 || scene == 7) {
            TagView a{"Lucia", "", kSand, false, 0.82f, 4, 606 * sx, 262 * sy, 1, 1};
            a.talking = scene == 5;
            TagView b{"Mateo", "armed", kSunset, false, 0.46f, 9, 1100 * sx, 300 * sy, 0.9f, 1};
            b.talking = scene == 5;
            tag(a); tag(b);
            std::vector<RowView> rows = {{"Alex", "you", kSun, false, true, 1.0f, -1}, {"Lucia", "", kOk, false, false, 0.82f, 4},
                                         {"Mateo", "armed", kSunset, false, false, 0.46f, 9}};
            rows[0].talking = true;
            rows[1].talking = rows[2].talking = scene == 5;
            playerList(rows, 0, "PLAYERS", "2 near", "F3");
            badge({1, "Leonida Roleplay", "Alex", "", 38});
            VoiceView v;
            v.talking = true;
            v.level = scene == 5 ? 0.12f : 0.0f;
            if (scene == 5) {
                v.status = "HEARD BY 2 PLAYERS";
                v.talkers = {"Lucia", "Mateo"};
            } else {
                v.status = "NO REPLY FROM THE SERVER";
                v.statusColour = kDanger;
                v.warn = "THE MICROPHONE HEARS NOTHING";
            }
            voiceHud(v);
        } else if (scene == 6) {
            badge({1, "Leonida Roleplay", "Alex", "", 38});
            VoiceView idle;
            idle.idle = "PUSH N TO TALK";
            idle.warn = "YOU HEAR YOURSELF (SETTINGS)";
            voiceHud(idle);
            MenuView v;
            v.keyName = "F2";
            v.sel = 6;
            v.rows = {{"Voice", "Voice chat", "", "", 1},
                      {"Voice", "Talk", "Push to talk", ""},
                      {"Voice", "Voice volume", "100%", "", -1, 4 / 7.f},
                      {"Voice", "Microphone gain", "100%", "", -1, 0.4f},
                      {"Microphone and speakers", "Microphone", "Headset Microphone (Arctis 7 Chat)", ""},
                      {"Microphone and speakers", "Speakers or headphones", "Default: Speakers (Realtek(R) Audio)", ""},
                      {"Microphone and speakers", "Microphone level", "", "Speak: the bar moves. The tick is where the open microphone starts.", -1, -1, 0.62f, 0.45f},
                      {"Microphone and speakers", "Hear yourself", "", "", 1},
                      {"Microphone and speakers", "Test the speakers", "Play", "", -1, -1, -1, -1, true}};
            menu(v);
        } else if (scene == 10) {
            badge({1, "Leonida Roleplay", "Alex", "", 38});
            MenuView v;
            v.title = "DEBUG · TESTS";
            v.pages = "TAB SETTINGS";
            v.keyName = "F2";
            v.status = "Saved: restart the game";
            const char* P = "Players and world"; const char* C = "Combat"; const char* W = "Weapons";
            const char* V = "Vehicles"; const char* O = "Outfits"; const char* N = "Connection";
            v.rows = {{P, "Player blips", "", "", 1}, {P, "Players only", "", "", 1}, {P, "Empty world", "", "", 1},
                      {P, "Interpolation", "Hermite", ""}, {P, "Adaptive delay", "", "", 1},
                      {C, "Damage by me", "1: record or shot", ""}, {C, "Damage sync", "", "", 1}, {C, "Melee sync", "", "", 1},
                      {C, "Melee blame", "", "", 1}, {C, "Melee react", "", "", 1}, {C, "Hurt apply", "1: game damage", ""},
                      {C, "Copy hit guard", "", "", 1}, {C, "Shot sync", "", "", 1}, {C, "Drive-by shots", "", "", 1},
                      {C, "Aim sync", "", "", 1}, {C, "Shot task", "", "", 0}, {C, "Death sync", "", "", 1},
                      {W, "Weapon give", "", "", 1}, {W, "Weapon give, second way", "", "", 1}, {W, "Weapon drops", "", "", 1},
                      {W, "Drop on death", "", "", 1}, {W, "Drop key", "None", ""}, {W, "Pick up key", "E", ""},
                      {V, "Sirens", "", "", 0}, {V, "Vehicle damage", "", "", 1}, {V, "Burnouts", "", "", 1},
                      {O, "Outfit mode", "0: pool", "How copies are dressed; changing it dresses them again."},
                      {O, "Outfit sync (restart)", "", "", 1}, {O, "Outfit body (restart)", "1", ""},
                      {O, "Outfit allowed bodies (restart)", "", "", 1},
                      {N, "Connection lost after", "3 s", "", -1, 2 / 6.f}, {N, "Countdown", "15 s", "", -1, 2 / 5.f},
                      {N, "Close the game", "", "", 0}};
            v.sel = 26;
            menu(v);
        } else if (scene == 8) {
            badge({0, "Leonida Roleplay", "Alex", "queue: You are number 3 of 12 in the queue.\nallowlist: Checking your account...", 0});
        } else if (scene == 9) {
            badge({3, "Leonida Roleplay", "Alex",
                   "You are not on the allow list of this server. Ask for a place on our community page, with the name you play "
                   "with and the license identifier shown in the log, and come back once someone answers you.", 0});
        } else {
            playerList({}, 0, "PLAYERS", "0 near", "F3");
            badge({scene == 1 ? 0 : (scene == 2 ? 2 : 3), "190.12.44.7:7788", "Alex", "server full", 0});
        }
    }
    CLSID png = kit::g_png;
    bool ok = canvas.Save(argv[2], &png, nullptr) == Gdiplus::Ok;
    printf("%s: %d textures\n", ok ? "saved" : "could not save", kit::g_textures);
    return ok ? 0 : 1;
}
