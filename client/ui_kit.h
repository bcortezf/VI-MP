// ui_kit.h: how VI:MP's in-game interface looks (the identity in docs/IDENTITY.md, design/brand.html).
//
// ViceHook's overlay draws rectangles, Segoe UI text and PNG images, nothing else. The identity needs its own
// typeface (Barlow Condensed) and slanted shapes, so this file renders each string and each shape once with
// GDI+ into a small PNG in %TEMP%\vimp-ui and hands it to ViceHook as a texture (createTexture / drawImage).
// A string is rendered the first time it is drawn; until its texture exists (a few per frame at most) it is
// drawn with ViceHook's own text. The fonts are inside the module (ui_fonts.rc), nothing to install.
//
// It knows nothing about the game: ui.h turns players into the plain *View structs below, and
// ui_preview.cpp draws the same structs on a picture, without the game.
//
// Include at file scope, after the declarations of drawRect, drawText, drawImage and createTexture.
// Everything is in pixels of the game window; `U` is one pixel of the 1080p design.
#pragma once
#include <objidl.h>
namespace Gdiplus { using std::max; using std::min; }
#pragma warning(push)
#pragma warning(disable : 4458)
#include <gdiplus.h>
#pragma warning(pop)
#pragma comment(lib, "gdiplus.lib")

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace kit {

// ---- the palette (design/vimp.css), 0xRRGGBB ---------------------------------------------------------
constexpr uint32_t kNight0 = 0x0B0914, kNight2 = 0x1C1730, kFlamingo = 0xFF4F8B, kSunset = 0xFF9A4D,
                   kAqua = 0x27D3C3, kSun = 0xFFD166, kSand = 0xFFF3E4, kMist = 0xA99FC2, kMist2 = 0x6F668C,
                   kOk = 0x3EE0A1, kWarn = 0xFFC247, kDanger = 0xFF5A3C;

inline uint32_t rgba(uint32_t rgb, float a) {
    return (rgb << 8) | static_cast<uint32_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
}
inline uint32_t healthColour(float f) { return f > 0.6f ? kOk : (f > 0.3f ? kWarn : kDanger); }
inline uint32_t pingColour(int ms) { return ms < 80 ? kOk : (ms < 160 ? kWarn : kDanger); }

enum Font { SEMI, BOLD, XBOLD, BLACK_IT, kFonts };

// ---- the frame --------------------------------------------------------------------------------------
inline int W = 1920, H = 1080;
inline float U = 1.0f;       // one design pixel (1080p) in window pixels, times ui_scale
inline int g_made = 0;       // textures rendered this frame
inline uint64_t g_now = 0;
constexpr int kPerFrame = 24, kMaxTextures = 6000;

inline float u(float v) { return std::round(v * U); }

inline void rect(float x, float y, float w, float h, uint32_t rgb, float a = 1.0f) {
    if (w <= 0 || h <= 0 || a <= 0.003f) return;
    drawRect(x / W, y / H, w / W, h / H, rgba(rgb, a));
}

// ---- GDI+ and the fonts -------------------------------------------------------------------------------
inline bool g_ready = false, g_failed = false;
inline Gdiplus::PrivateFontCollection* g_fonts = nullptr;
inline Gdiplus::FontFamily* g_family[kFonts] = {};
inline int g_style[kFonts] = {};
inline Gdiplus::Bitmap* g_scratch = nullptr;
inline Gdiplus::Graphics* g_measure = nullptr;
inline std::wstring g_tmp;
inline CLSID g_png{};
inline int g_textures = 0;
inline void (*g_log)(const char*) = nullptr;  // optional: one line per problem

inline void say(const std::string& s) { if (g_log) g_log(s.c_str()); }

inline std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
inline std::string narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
inline std::string upper(const std::string& s) {
    std::wstring w = wide(s);
    if (!w.empty()) CharUpperBuffW(w.data(), static_cast<DWORD>(w.size()));
    return narrow(w);
}

// The fonts are RCDATA 101.. in this module (ui_fonts.rc), in this order.
inline bool init() {
    if (g_ready || g_failed) return g_ready;
    g_failed = true;
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &in, nullptr) != Gdiplus::Ok) { say("ui: GDI+ did not start"); return false; }
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&init), &self);
    g_fonts = new Gdiplus::PrivateFontCollection();
    for (int id = 101; id <= 104; ++id) {
        HRSRC r = FindResourceW(self, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
        HGLOBAL g = r ? LoadResource(self, r) : nullptr;
        if (!g) { say("ui: font resource missing"); return false; }
        g_fonts->AddMemoryFont(LockResource(g), static_cast<INT>(SizeofResource(self, r)));
    }
    // GDI+ names a family by the font's own family name: each weight is a family, except Bold and Italic.
    struct Want { const wchar_t* family; int style; } want[kFonts] = {
        {L"Barlow Condensed SemiBold", Gdiplus::FontStyleRegular},
        {L"Barlow Condensed", Gdiplus::FontStyleBold},
        {L"Barlow Condensed ExtraBold", Gdiplus::FontStyleRegular},
        {L"Barlow Condensed Black", Gdiplus::FontStyleItalic},
    };
    for (int i = 0; i < kFonts; ++i) {
        auto* f = new Gdiplus::FontFamily(want[i].family, g_fonts);
        if (f->GetLastStatus() != Gdiplus::Ok || !f->IsStyleAvailable(want[i].style)) {
            say("ui: font family not found: " + narrow(want[i].family));
            return false;
        }
        g_family[i] = f;
        g_style[i] = want[i].style;
    }
    UINT n = 0, bytes = 0;
    Gdiplus::GetImageEncodersSize(&n, &bytes);
    std::vector<BYTE> buf(bytes);
    auto* enc = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    Gdiplus::GetImageEncoders(n, bytes, enc);
    for (UINT i = 0; i < n; ++i)
        if (wcscmp(enc[i].MimeType, L"image/png") == 0) g_png = enc[i].Clsid;
    // A folder of our own for the textures; what an earlier game left there goes away.
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    g_tmp = std::wstring(tmp) + L"vimp-ui";
    CreateDirectoryW(g_tmp.c_str(), nullptr);
    g_tmp += L"\\" + std::to_wstring(GetCurrentProcessId());
    WIN32_FIND_DATAW fd;
    std::wstring root = std::wstring(tmp) + L"vimp-ui\\";
    HANDLE h = FindFirstFileW((root + L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            std::wstring dir = root + fd.cFileName;
            WIN32_FIND_DATAW f2;
            HANDLE h2 = FindFirstFileW((dir + L"\\*.png").c_str(), &f2);
            if (h2 != INVALID_HANDLE_VALUE) {
                do DeleteFileW((dir + L"\\" + f2.cFileName).c_str()); while (FindNextFileW(h2, &f2));
                FindClose(h2);
            }
            RemoveDirectoryW(dir.c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    CreateDirectoryW(g_tmp.c_str(), nullptr);
    g_scratch = new Gdiplus::Bitmap(8, 8, PixelFormat32bppPARGB);
    g_measure = new Gdiplus::Graphics(g_scratch);
    g_failed = false;
    g_ready = true;
    return true;
}

struct Tex { int id = -1, w = 0, h = 0, pad = 0; float adv = 0; };

// Saves `bmp` and makes it a ViceHook texture.
inline int publish(Gdiplus::Bitmap& bmp) {
    std::wstring path = g_tmp + L"\\" + std::to_wstring(g_textures) + L".png";
    if (bmp.Save(path.c_str(), &g_png, nullptr) != Gdiplus::Ok) return -1;
    ++g_textures;
    ++g_made;
    return createTexture(narrow(path).c_str());
}

inline bool mayRender() { return g_made < kPerFrame && g_textures < kMaxTextures; }

// ---- text ---------------------------------------------------------------------------------------------
// The advance of each character (with `track`, extra space after each, in thousandths of the size).
inline float layout(const std::wstring& w, Font f, int px, int track, std::vector<float>* xs) {
    Gdiplus::Font font(g_family[f], static_cast<Gdiplus::REAL>(px), g_style[f], Gdiplus::UnitPixel);
    Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
    fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
    Gdiplus::RectF box;
    if (!track) {
        g_measure->MeasureString(w.c_str(), static_cast<INT>(w.size()), &font, Gdiplus::PointF(0, 0), &fmt, &box);
        return box.Width;
    }
    float x = 0, extra = px * track / 1000.0f;
    for (wchar_t c : w) {
        if (xs) xs->push_back(x);
        g_measure->MeasureString(&c, 1, &font, Gdiplus::PointF(0, 0), &fmt, &box);
        x += box.Width + extra;
    }
    return w.empty() ? 0 : x - extra;
}

inline std::map<std::string, float> g_adv;
inline std::map<std::string, Tex> g_tex;

inline std::string key(const std::string& s, Font f, int px, int track) {
    return s + '\x1f' + std::to_string(f) + '.' + std::to_string(px) + '.' + std::to_string(track);
}

// The width of `s` at `size` pixels.
inline float measure(const std::string& s, float size, Font f, int track = 0) {
    int px = std::max(6, static_cast<int>(size + 0.5f));
    if (s.empty()) return 0;
    if (!init()) return 0.46f * px * static_cast<float>(wide(s).size());
    std::string k = key(s, f, px, track);
    auto it = g_adv.find(k);
    if (it != g_adv.end()) return it->second;
    if (g_adv.size() > 20000) g_adv.clear();
    float a = std::ceil(layout(wide(s), f, px, track, nullptr));
    g_adv[k] = a;
    return a;
}

inline const Tex* textTex(const std::string& s, Font f, int px, int track, uint32_t rgb, bool shadow) {
    std::string k = key(s, f, px, track) + '.' + std::to_string(rgb) + (shadow ? 's' : 'n');
    auto it = g_tex.find(k);
    if (it != g_tex.end()) return &it->second;
    if (!mayRender()) return nullptr;
    std::wstring w = wide(s);
    std::vector<float> xs;
    Tex t;
    t.adv = std::ceil(layout(w, f, px, track, &xs));
    t.pad = px / 4 + 2;
    t.w = static_cast<int>(t.adv) + 2 * t.pad;
    t.h = static_cast<int>(std::ceil(px * 1.2f)) + t.pad;
    Gdiplus::Bitmap bmp(t.w, t.h, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
    Gdiplus::GraphicsPath path;
    auto em = static_cast<Gdiplus::REAL>(px);
    if (!track) {
        path.AddString(w.c_str(), static_cast<INT>(w.size()), g_family[f], g_style[f], em,
                       Gdiplus::PointF(static_cast<Gdiplus::REAL>(t.pad), 0), &fmt);
    } else {
        for (size_t i = 0; i < w.size(); ++i)
            path.AddString(&w[i], 1, g_family[f], g_style[f], em, Gdiplus::PointF(t.pad + xs[i], 0), &fmt);
    }
    if (shadow) {
        // A hard edge one step down and a soft halo, as in the design's text-shadow.
        float o = std::max(1.0f, px / 18.0f);
        Gdiplus::Pen halo(Gdiplus::Color(70, 0, 0, 0), o * 3.0f);
        halo.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&halo, &path);
        Gdiplus::Matrix m;
        m.Translate(0, o);
        Gdiplus::GraphicsPath* low = path.Clone();
        low->Transform(&m);
        Gdiplus::SolidBrush dark(Gdiplus::Color(190, 0, 0, 0));
        g.FillPath(&dark, low);
        delete low;
    }
    Gdiplus::SolidBrush ink(Gdiplus::Color(255, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
    g.FillPath(&ink, &path);
    t.id = publish(bmp);
    return &(g_tex[k] = t);
}

// Draws `s` with its line box's top left at (x, y) (align 1: centred on x; 2: ending at x). Returns its width.
inline float text(const std::string& s, float x, float y, float size, Font f, uint32_t rgb, float a = 1.0f, int align = 0,
                  bool shadow = true, int track = 0) {
    if (s.empty()) return 0;
    int px = std::max(6, static_cast<int>(size + 0.5f));
    float adv = measure(s, static_cast<float>(px), f, track);
    float left = align == 1 ? x - adv / 2 : (align == 2 ? x - adv : x);
    left = std::round(left);
    y = std::round(y);
    const Tex* t = g_ready ? textTex(s, f, px, track, rgb, shadow) : nullptr;
    if (t && t->id >= 0) {
        drawImage(t->id, (left - t->pad) / W, y / H, static_cast<float>(t->w) / W, static_cast<float>(t->h) / H, a);
    } else {
        // Not rendered yet (or GDI+ is missing): ViceHook's own text, about the same size.
        drawText(s.c_str(), left / W, (y + px * 0.08f) / H, px * 0.82f / H, rgba(rgb, a), 0);
    }
    return adv;
}

// ---- shapes ---------------------------------------------------------------------------------------------
// Every slanted edge leans 12 degrees, like the italic of the wordmark.
inline float lean(float h) { return std::round(h * 0.2126f); }

inline std::map<uint64_t, int> g_shapes;

// kind 0: a parallelogram w x h. kind 1: the slanted right end of a plate (a triangle lean(h) wide).
inline int shapeTex(int kind, int w, int h, uint32_t rgb) {
    uint64_t k = (static_cast<uint64_t>(kind) << 60) | (static_cast<uint64_t>(w & 0xFFFF) << 40) |
                 (static_cast<uint64_t>(h & 0xFFFF) << 24) | rgb;
    auto it = g_shapes.find(k);
    if (it != g_shapes.end()) return it->second;
    if (!init() || !mayRender() || w <= 0 || h <= 0) return -1;
    Gdiplus::Bitmap bmp(w, h, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    Gdiplus::SolidBrush ink(Gdiplus::Color(255, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
    auto l = static_cast<Gdiplus::REAL>(lean(static_cast<float>(h)));
    auto fw = static_cast<Gdiplus::REAL>(w), fh = static_cast<Gdiplus::REAL>(h);
    if (kind == 0) {
        Gdiplus::PointF p[4] = {{l, 0}, {fw, 0}, {fw - l, fh}, {0, fh}};
        g.FillPolygon(&ink, p, 4);
    } else {
        Gdiplus::PointF p[3] = {{0, 0}, {fw, 0}, {0, fh}};
        g.FillPolygon(&ink, p, 3);
    }
    return g_shapes[k] = publish(bmp);
}

// A parallelogram whose box is (x, y, w, h).
inline void slant(float x, float y, float w, float h, uint32_t rgb, float a = 1.0f) {
    int iw = static_cast<int>(std::round(w)), ih = static_cast<int>(std::round(h));
    int id = shapeTex(0, iw, ih, rgb);
    x = std::round(x); y = std::round(y);
    if (id >= 0) drawImage(id, x / W, y / H, static_cast<float>(iw) / W, static_cast<float>(ih) / H, a);
    else rect(x, y, static_cast<float>(iw), static_cast<float>(ih), rgb, a);
}

// A dark plate whose right end is slanted; `w` includes the slant.
inline void plate(float x, float y, float w, float h, uint32_t rgb, float a) {
    x = std::round(x); y = std::round(y); w = std::round(w); h = std::round(h);
    float l = lean(h);
    int id = shapeTex(1, static_cast<int>(l), static_cast<int>(h), rgb);
    if (id < 0) { rect(x, y, w, h, rgb, a); return; }
    rect(x, y, w - l, h, rgb, a);
    drawImage(id, (x + w - l) / W, y / H, l / W, h / H, a);
}

// The brand's stripe: three slanted bands, flamingo, sunset and aqua (5 : 2 : 1).
inline void stripe(float x, float y, float w, float h, float a = 1.0f) {
    float gap = u(3), unit = (w - 2 * gap) / 8.0f;
    float w1 = std::round(unit * 5), w2 = std::round(unit * 2), w3 = w - w1 - w2 - 2 * gap;
    slant(x, y, w1, h, kFlamingo, a);
    slant(x + w1 + gap, y, w2, h, kSunset, a);
    slant(x + w1 + w2 + 2 * gap, y, w3, h, kAqua, a);
}

// A small slanted square: the dot of a state.
inline void dot(float cx, float cy, float d, uint32_t rgb, float a = 1.0f) {
    slant(cx - d / 2 - lean(d) / 2, cy - d / 2, d + lean(d), d, rgb, a);
}

// ---- the wordmark: VI:MP ----------------------------------------------------------------------------------
inline std::map<uint64_t, Tex> g_logos;

// `size` is the type size; returns the width drawn. The colon is flamingo over aqua unless `mono`.
inline float logo(float x, float y, float size, uint32_t rgb, bool mono, float a = 1.0f) {
    int px = std::max(8, static_cast<int>(size + 0.5f));
    if (!init()) return text("VI:MP", x, y, size, BLACK_IT, rgb, a, 0, false);
    uint64_t k = (static_cast<uint64_t>(px) << 32) | (rgb << 1) | (mono ? 1 : 0);
    auto it = g_logos.find(k);
    if (it == g_logos.end()) {
        if (!mayRender()) return px * 1.9f;
        float vi = layout(L"VI", BLACK_IT, px, 0, nullptr), mp = layout(L"MP", BLACK_IT, px, 0, nullptr);
        float d = std::round(px * 0.17f), gapL = px * 0.07f, gapR = px * 0.09f, sk = lean(d);
        Tex t;
        t.pad = px / 4 + 2;
        t.adv = std::ceil(vi + gapL + d + sk + gapR + mp);
        t.w = static_cast<int>(t.adv) + 2 * t.pad;
        t.h = static_cast<int>(std::ceil(px * 1.2f)) + 2;
        Gdiplus::Bitmap bmp(t.w, t.h, PixelFormat32bppARGB);
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        Gdiplus::GraphicsPath path;
        auto em = static_cast<Gdiplus::REAL>(px);
        float ox = static_cast<float>(t.pad);
        path.AddString(L"VI", 2, g_family[BLACK_IT], g_style[BLACK_IT], em, Gdiplus::PointF(ox, 0), &fmt);
        float dx = ox + vi + gapL;
        path.AddString(L"MP", 2, g_family[BLACK_IT], g_style[BLACK_IT], em, Gdiplus::PointF(dx + d + sk + gapR, 0), &fmt);
        auto col = [](uint32_t c) { return Gdiplus::Color(255, (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF); };
        Gdiplus::SolidBrush ink(col(rgb)), top(col(mono ? rgb : kFlamingo)), low(col(mono ? rgb : kAqua));
        g.FillPath(&ink, &path);
        // The capitals sit between about 0.26 and 0.96 of the size; the two squares are centred there.
        float mid = px * 0.61f, gap = px * 0.15f;
        float y1 = std::round(mid - gap / 2 - d), y2 = std::round(mid + gap / 2);
        Gdiplus::PointF a1[4] = {{dx + sk + sk * 0.6f, y1}, {dx + sk + sk * 0.6f + d, y1}, {dx + sk * 0.6f + d, y1 + d}, {dx + sk * 0.6f, y1 + d}};
        Gdiplus::PointF a2[4] = {{dx + sk, y2}, {dx + sk + d, y2}, {dx + d, y2 + d}, {dx, y2 + d}};
        g.FillPolygon(&top, a1, 4);
        g.FillPolygon(&low, a2, 4);
        t.id = publish(bmp);
        it = g_logos.emplace(k, t).first;
    }
    const Tex& t = it->second;
    if (t.id >= 0) drawImage(t.id, (std::round(x) - t.pad) / W, std::round(y) / H, static_cast<float>(t.w) / W, static_cast<float>(t.h) / H, a);
    return t.adv;
}

inline float logoWidth(float size) {
    int px = std::max(8, static_cast<int>(size + 0.5f));
    if (!init()) return measure("VI:MP", size, BLACK_IT);
    return std::ceil(measure("VI", static_cast<float>(px), BLACK_IT) + measure("MP", static_cast<float>(px), BLACK_IT) + px * 0.37f);
}

// ---- what the interface shows -------------------------------------------------------------------------------
constexpr float kPlateA = 0.78f;

inline void begin(int w, int h, float scale, uint64_t now) {
    W = std::max(320, w);
    H = std::max(200, h);
    U = static_cast<float>(H) / 1080.0f * scale;
    g_made = 0;
    g_now = now;
}

inline std::string metres(float m) {
    char b[32];
    if (m < 1000) snprintf(b, sizeof b, "%.0f m", m);
    else snprintf(b, sizeof b, "%.1f km", m / 1000);
    return b;
}

// A name tag: the plate's bottom centre goes at (sx, sy).
struct TagView {
    std::string name, state;     // state: "" or a word ("armed")
    uint32_t accent = kSand;    // the slanted edge and the state's colour
    bool down = false;           // without life: the name in red
    float health = -1;           // 0..1, or -1 unknown
    float dist = 0;
    float sx = 0, sy = 0;
    float k = 1, fade = 1;       // size (near 1, far 0.75) and opacity
    bool talking = false;        // their voice is coming in: an aqua edge and moving bars
};

// Three bars that move while someone talks, `h` tall with their middle at cy, from x. Returns the width.
inline float voiceBars(float x, float cy, float h, uint32_t rgb, float a, uint32_t seed) {
    float bw = std::max(2.0f, std::round(h * 0.2f)), gap = std::max(1.0f, std::round(h * 0.13f));
    for (int i = 0; i < 3; ++i) {
        float ph = static_cast<float>((g_now + seed * 97 + i * 211) % 700) / 700.0f * 6.2831853f;
        float bh = std::round(h * (0.35f + 0.65f * std::fabs(std::sin(ph + i))));
        rect(x + i * (bw + gap), std::round(cy - bh / 2), bw, bh, rgb, a);
    }
    return 3 * bw + 2 * gap;
}

inline void tag(const TagView& v) {
    float k = v.k, a = v.fade;
    // Sizes go in steps of two pixels, so a player walking away does not need a texture per pixel.
    auto step = [](float s) { return std::max(8.0f, std::round(s / 2.0f) * 2.0f); };
    float nameSize = step(25 * U * k), subSize = step(15 * U * k);
    float ph = std::round(nameSize * 1.36f), padX = std::round(nameSize * 0.56f), edge = std::max(3.0f, std::round(nameSize * 0.24f));
    float nameW = measure(v.name, nameSize, BOLD);
    float pw = nameW + 2 * padX + lean(ph);
    float barH = v.health >= 0 ? std::max(2.0f, std::round(4 * U * k)) : 0, gap = std::max(1.0f, std::round(2 * U * k));
    std::string st = upper(v.state), d = metres(v.dist);
    int track = 110;
    float stW = st.empty() ? 0 : measure(st, subSize, BOLD, track), sepW = st.empty() ? 0 : measure(" · ", subSize, BOLD);
    float dW = measure(d, subSize, BOLD, 40);
    float subPad = std::round(subSize * 0.5f), subH = std::round(subSize * 1.3f), subW = stW + sepW + dW + 2 * subPad;
    float total = ph + (barH > 0 ? gap + barH : 0) + gap + subH;
    float x = std::round(v.sx - pw / 2), y = std::round(v.sy - total);

    plate(x + edge * 0.5f, y, pw - edge * 0.5f, ph, kNight0, kPlateA * a);
    slant(x - lean(ph) * 0.5f, y, edge + lean(ph), ph, v.talking ? kAqua : v.accent, a);
    if (v.talking) {
        // Bars before the plate, as a speaker would show them.
        float bh = std::round(ph * 0.62f), bw = 3 * std::max(2.0f, std::round(bh * 0.2f)) + 2 * std::max(1.0f, std::round(bh * 0.13f));
        voiceBars(x - lean(ph) * 0.5f - u(8) * k - bw, y + ph / 2, bh, kAqua, a, static_cast<uint32_t>(v.name.size()));
    }
    text(v.name, x + edge + padX, y + (ph - nameSize * 1.2f) / 2, nameSize, BOLD, v.down ? kDanger : kSand, a, 0, true);
    float yy = y + ph;
    if (barH > 0) {
        yy += gap;
        float bw = pw - lean(ph);
        rect(x, yy, bw, barH, 0xFFFFFF, 0.24f * a);
        rect(x, yy, std::round(bw * std::clamp(v.health, 0.0f, 1.0f)), barH, healthColour(v.health), a);
        yy += barH;
    }
    yy += gap;
    float sx0 = std::round(v.sx - subW / 2);
    rect(sx0, yy, subW, subH, kNight0, 0.62f * a);
    float tx = sx0 + subPad, ty = yy + (subH - subSize * 1.2f) / 2;
    if (!st.empty()) {
        tx += text(st, tx, ty, subSize, BOLD, v.accent == kSand ? kSand : v.accent, a, 0, false, track);
        tx += text(" · ", tx, ty, subSize, BOLD, kMist, a, 0, false);
    }
    text(d, tx, ty, subSize, BOLD, kSand, a, 0, false, 40);
}

// The player list, top right.
struct RowView {
    std::string name, state;
    uint32_t colour = kOk;       // the dot; the state takes it too unless it is the plain one
    bool down = false, me = false;
    float health = -1, dist = -1;
    bool talking = false;        // moving bars instead of the dot
};

inline void playerList(const std::vector<RowView>& rows, size_t more, const std::string& title, const std::string& summary,
                       const std::string& keyName) {
    float w = u(430), pad = u(14), rowH = u(31), x = W - u(24) - w, y = u(40);
    float band = u(4), headH = u(46);
    float footH = more ? u(30) : u(8);
    float h = band + headH + (rows.empty() ? rowH : rows.size() * rowH) + footH;
    rect(x, y, w, h, kNight0, kPlateA);
    stripe(x, y, w, band);
    float ty = y + band;
    text(title, x + pad, ty + u(7), u(26), BLACK_IT, kSand, 1, 0, false);
    // The key, as a small chip at the right end, and the count before it.
    float right = x + w - pad;
    if (!keyName.empty()) {
        float kw = measure(keyName, u(15), BOLD, 60) + u(10);
        rect(right - kw, ty + u(14), kw, u(19), kMist, 1);
        text(keyName, right - kw / 2, ty + u(14), u(15), BOLD, kNight0, 1, 1, false, 60);
        right -= kw + u(8);
    }
    text(upper(summary), right, ty + u(13), u(16), SEMI, kMist, 1, 2, false, 80);
    float ry = ty + headH;
    if (rows.empty()) {
        text("Nobody near yet", x + pad, ry + u(4), u(18), SEMI, kMist, 1, 0, false);
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        const RowView& r = rows[i];
        if (i % 2 == 1) rect(x, ry, w, rowH, 0xFFFFFF, 0.04f);
        float cy = ry + rowH / 2;
        if (r.talking) voiceBars(x + pad - u(1), cy, u(14), kAqua, 1, static_cast<uint32_t>(i));
        else dot(x + pad + u(4), cy, u(8), r.colour);
        float colDist = u(58), colBar = u(62), g = u(10);
        float rx = x + w - pad;
        if (r.dist >= 0) text(metres(r.dist), rx, cy - u(17) * 0.62f, u(17), SEMI, kMist, 1, 2, false, 20);
        rx -= colDist;
        if (r.health >= 0) {
            rect(rx - colBar, cy - u(2), colBar, u(4), 0xFFFFFF, 0.18f);
            rect(rx - colBar, cy - u(2), std::round(colBar * std::clamp(r.health, 0.0f, 1.0f)), u(4), healthColour(r.health), 1);
        }
        rx -= colBar + g;
        float stW = 0;
        if (!r.state.empty()) {
            std::string st = upper(r.state);
            uint32_t c = (r.colour == kOk || r.colour == kSun) ? kMist : r.colour;
            stW = text(st, rx, cy - u(14) * 0.62f, u(14), BOLD, c, 1, 2, false, 100) + g;
        }
        // The name, cut to what is left.
        float nx = x + pad + u(24), maxW = rx - stW - nx;
        std::wstring name = wide(r.name);
        bool cut = false;
        while (name.size() > 2 && measure(narrow(name) + (cut ? "…" : ""), u(20), SEMI) > maxW) { name.pop_back(); cut = true; }
        text(narrow(name) + (cut ? "…" : ""), nx, cy - u(20) * 0.62f, u(20), SEMI, r.down ? kDanger : (r.me ? kSun : kSand), 1, 0, false);
        ry += rowH;
    }
    if (more) {
        char b[48];
        snprintf(b, sizeof b, "AND %zu MORE", more);
        text(b, x + pad, ry + u(5), u(15), SEMI, kMist2, 1, 0, false, 80);
    }
}

// A text cut into lines no wider than `max` (at its newlines, else between words, else anywhere), at most
// `most` of them: what does not fit ends the last one with "...".
inline std::vector<std::string> wrap(const std::string& s, float size, Font f, float max, size_t most) {
    std::vector<std::string> out;
    std::string line;
    size_t i = 0;
    auto fits = [&](const std::string& t) { return measure(t, size, f, 20) <= max; };
    while (i < s.size() && out.size() <= most) {
        if (s[i] == '\n') {
            out.push_back(line);
            line.clear();
            ++i;
            continue;
        }
        size_t end = s.find_first_of(" \n", i + 1);
        if (end == std::string::npos) end = s.size();
        std::string word = s.substr(i, end - i);
        if (fits(line + word)) {
            line += word;
            i = end;
        } else if (!line.empty()) {
            out.push_back(line);
            line.clear();
            if (s[i] == ' ') ++i;
        } else {  // one word wider than a line: its first characters, whole (UTF-8)
            size_t n = 0;
            while (n < word.size()) {
                size_t next = n + 1;
                while (next < word.size() && (static_cast<unsigned char>(word[next]) & 0xC0) == 0x80) ++next;
                if (n && !fits(word.substr(0, next))) break;
                n = next;
            }
            out.push_back(word.substr(0, n));
            i += n;
        }
    }
    if (!line.empty()) out.push_back(line);
    if (out.size() > most) {
        out.resize(most);
        out.back() += "...";
    }
    return out;
}

// The connection badge, bottom left: the wordmark on a light block, then the server.
struct BadgeView {
    int link = 1;                // 0 joining, 1 connected, 2 no answer, 3 refused, 4 left (the server stopped answering)
    std::string server, name, reason;
    int ping = 0;
    std::string ver;             // "v0.2.7": this client's, plus the server's when it differs
    bool verWarn = false;        // the server runs another version
};

inline void badge(const BadgeView& v) {
    float h = u(40), x = u(24), y = H - u(24) - h, size = u(19);
    float lw = logoWidth(u(26));
    float logoBox = u(11) + lw + u(10) + lean(h);
    uint32_t c = v.link == 1 ? kOk : (v.link == 0 ? kWarn : kDanger);
    float pulse = v.link == 1 ? 1.0f : 0.5f + 0.5f * std::fabs(std::sin(static_cast<float>(g_now % 1600) / 1600.f * 3.14159f));
    std::string main, extra, ping;
    switch (v.link) {
        case 0: main = "Connecting to " + v.server; break;
        case 2: main = "No answer from " + v.server; break;
        case 3: main = "Refused: " + v.reason; break;
        case 4: main = "Disconnected from " + v.server; break;
        default: main = v.server; extra = v.name; ping = std::to_string(v.ping) + " ms";
    }
    // What the server says while it decides (link 0), and a refusal too long for the badge, go above it.
    const float room = std::min(u(760), W - 2 * x - u(28));
    std::vector<std::string> said;
    if (v.link == 0 && !v.reason.empty()) said = wrap(v.reason, u(19), SEMI, room, 8);
    if (v.link == 3 && (v.reason.find('\n') != std::string::npos || measure(main, size, SEMI, 20) > room)) {
        main = "Refused by " + v.server;
        said = wrap(v.reason, u(19), SEMI, room, 8);
    }
    if (!said.empty()) {
        const float lineH = u(27), pad = u(14);
        float wide = 0;
        for (const auto& l : said) wide = std::max(wide, measure(l, u(19), SEMI, 20));
        const float tall = said.size() * lineH + u(12), top = y - u(6) - tall;
        plate(x, top, wide + 2 * pad, tall, kNight0, 0.86f);
        float ly = top + u(6) + (lineH - u(19) * 1.2f) / 2;
        for (const auto& l : said) {
            text(l, x + pad, ly, u(19), SEMI, kSand, 1, 0, false, 20);
            ly += lineH;
        }
    }
    float g = u(14), dotD = u(9);
    float wMain = measure(main, size, SEMI, 20), wExtra = extra.empty() ? 0 : measure(extra, size, SEMI, 20) + g;
    float wPing = ping.empty() ? 0 : measure(ping, size, BOLD, 20) + g;
    float wVer = v.ver.empty() ? 0 : measure(v.ver, u(15), SEMI, 20) + g;
    float datW = lean(h) + u(12) + dotD + g + wMain + wExtra + wPing + wVer + u(16);
    rect(x + logoBox - lean(h), y, datW, h, kNight0, 0.86f);
    plate(x, y, logoBox, h, kSand, 1);
    logo(x + u(11), y + (h - u(26) * 1.2f) / 2, u(26), kNight0, true);
    float tx = x + logoBox + u(12), ty = y + (h - size * 1.2f) / 2;
    dot(tx + dotD / 2, y + h / 2, dotD, c, pulse);
    tx += dotD + g;
    tx += text(main, tx, ty, size, SEMI, kSand, 1, 0, false, 20);
    if (!extra.empty()) tx += g + text(extra, tx + g, ty, size, SEMI, kMist, 1, 0, false, 20);
    if (!ping.empty()) tx += g + text(ping, tx + g, ty, size, BOLD, pingColour(v.ping), 1, 0, false, 20);
    if (!v.ver.empty()) text(v.ver, tx + g, ty + u(2), u(15), SEMI, v.verWarn ? kWarn : kMist, 1, 0, false, 20);
}

// The connection-lost box, centred in the upper third (netlost.h): the server stopped answering, and we leave in
// `left` seconds unless it answers again; `dropped`: we left. A bar under the text runs down with the time.
struct LostView {
    std::string server;
    int left = 0;            // whole seconds to go
    float frac = 1.0f;       // the time left, 1 to 0 (the bar)
    bool dropped = false;    // the countdown ran out: disconnected
    bool quitting = false;   // conn_lost_quit=1: the game closes at 0
};

inline void lostBox(const LostView& v) {
    const std::string title = v.dropped ? "DISCONNECTED" : "CONNECTION LOST";
    const std::string line = v.dropped
        ? v.server + " stopped answering. Join again from the launcher."
        : "No answer from " + v.server + ". " + (v.quitting ? "The game closes" : "Disconnecting") + " in " +
              std::to_string(v.left) + " s unless it comes back.";
    const float tSize = u(30), lSize = u(21), pad = u(26), edge = u(8);
    const float wide = std::max(measure(title, tSize, XBOLD, 40), measure(line, lSize, SEMI, 15)) + 2 * pad + edge;
    const float h = u(132), x = std::round((W - wide) / 2), y = std::round(H * 0.22f);
    plate(x, y, wide, h, kNight0, 0.9f);
    slant(x - lean(h) * 0.5f, y, edge + lean(h), h, kDanger, 1);
    float tx = x + edge + pad;
    text(title, tx, y + u(20), tSize, XBOLD, kSand, 1, 0, false, 40);
    text(line, tx, y + u(66), lSize, SEMI, kSand, 1, 0, false, 15);
    if (!v.dropped) {
        const float bw = wide - edge - 2 * pad - lean(h), by = y + h - u(22);
        rect(tx, by, bw, u(5), kMist2, 0.6f);
        rect(tx, by, std::round(bw * std::clamp(v.frac, 0.0f, 1.0f)), u(5), kDanger, 1);
    }
}

// Notices, top left: a slanted coloured edge and a dark plate. `strong` (a name) goes first, heavier.
struct Notice { std::string strong, rest; uint32_t colour; uint64_t born; };
inline std::deque<Notice> g_notices;
constexpr uint64_t kNoticeMs = 5000, kNoticeFade = 400;

inline void notify(const std::string& strong, const std::string& rest, uint32_t colour) {
    if (g_notices.size() >= 5) g_notices.pop_front();
    g_notices.push_back({strong, rest, colour, g_now});
}

inline void notices() {
    while (!g_notices.empty() && g_now - g_notices.front().born > kNoticeMs) g_notices.pop_front();
    float x = u(24), y = u(40), h = u(38), size = u(21), edge = u(7);
    for (auto it = g_notices.rbegin(); it != g_notices.rend(); ++it) {  // the newest on top
        uint64_t age = g_now - it->born;
        float a = age < 150 ? age / 150.0f : (age > kNoticeMs - kNoticeFade ? (kNoticeMs - age) / static_cast<float>(kNoticeFade) : 1.0f);
        if (it != g_notices.rbegin()) a *= 0.8f;
        float wS = it->strong.empty() ? 0 : measure(it->strong, size, XBOLD, 15) + measure(" ", size, SEMI);
        float wR = measure(it->rest, size, SEMI, 15);
        float w = edge + u(13) + wS + wR + u(16) + lean(h);
        plate(x + edge * 0.5f, y, w - edge * 0.5f, h, kNight0, 0.84f * a);
        slant(x - lean(h) * 0.5f, y, edge + lean(h), h, it->colour, a);
        float tx = x + edge + u(13), ty = y + (h - size * 1.2f) / 2;
        if (!it->strong.empty()) { text(it->strong, tx, ty, size, XBOLD, kSand, a, 0, false, 15); tx += wS; }
        text(it->rest, tx, ty, size, SEMI, kSand, a, 0, false, 15);
        y += h + u(6);
    }
}

// The chat, bottom left above the badge: the last lines, each on a faint plate. With `typing`, the entry line.
struct ChatLine { std::string name, body; uint32_t colour; uint64_t born; };  // name "": a system line
inline std::deque<ChatLine> g_chat;
constexpr uint64_t kChatMs = 14000;

inline uint32_t nameColour(uint32_t id) {
    static const uint32_t c[] = {kAqua, kSunset, kFlamingo, kSun};
    return c[id % 4];
}

inline void chatLine(const std::string& name, const std::string& body, uint32_t colour) {
    if (g_chat.size() >= 40) g_chat.pop_front();
    g_chat.push_back({name, body, colour, g_now});
}

// Text in ViceHook's own face (Segoe UI SemiBold), for what players type: every new string drawn with `text`
// costs a texture that is never freed, and a chat or its entry line makes new strings all the time.
inline std::map<std::string, float> g_plainAdv;
inline Gdiplus::FontFamily* g_segoe = nullptr;

inline float plainMeasure(const std::string& s, float size) {
    if (s.empty()) return 0;
    int px = std::max(6, static_cast<int>(size + 0.5f));
    std::string k = s + '\x1f' + std::to_string(px);
    auto it = g_plainAdv.find(k);
    if (it != g_plainAdv.end()) return it->second;
    float a = 0.5f * px * static_cast<float>(wide(s).size());
    if (init()) {
        if (!g_segoe) g_segoe = new Gdiplus::FontFamily(L"Segoe UI Semibold");
        if (g_segoe->IsAvailable()) {
            Gdiplus::Font font(g_segoe, static_cast<Gdiplus::REAL>(px), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
            Gdiplus::RectF box;
            std::wstring w = wide(s);
            g_measure->MeasureString(w.c_str(), static_cast<INT>(w.size()), &font, Gdiplus::PointF(0, 0), &fmt, &box);
            a = std::ceil(box.Width);
        }
    }
    if (g_plainAdv.size() > 4000) g_plainAdv.clear();
    g_plainAdv[k] = a;
    return a;
}

// Draws `s` with its line box's top left at (x, y), with a dark edge one pixel down. Returns its width.
inline float plain(const std::string& s, float x, float y, float size, uint32_t rgb, float a = 1.0f) {
    if (s.empty()) return 0;
    float px = std::max(6.0f, std::round(size));
    drawText(s.c_str(), (x + 1) / W, (y + 1) / H, px / H, rgba(0x000000, 0.75f * a), 0);
    drawText(s.c_str(), x / W, y / H, px / H, rgba(rgb, a), 0);
    return plainMeasure(s, px);
}

inline void chat(bool typing, const std::string& entry) {
    float x = u(24), size = u(21), lineH = u(29), bottom = H - u(24) - u(40) - u(20);
    float w = u(560);
    if (typing) {
        float h = u(38), y = bottom - h;
        rect(x, y, w, h, kNight0, 0.84f);
        rect(x, y + h - u(3), w, u(3), kFlamingo, 1);
        float tx = x + u(12), ty = y + (h - u(3) - size * 1.2f) / 2;
        tx += text("SAY", tx, ty + u(3), u(16), XBOLD, kFlamingo, 1, 0, false, 100) + u(10);
        tx += plain(entry, tx, ty + u(1), std::round(size * 0.86f), kSand, 1);
        if ((g_now / 500) % 2 == 0) rect(tx + u(5), y + u(8), u(2), u(20), kSand, 1);
        text("ENTER SEND · ESC CLOSE", x + w - u(12), ty + u(4), u(14), SEMI, kMist2, 1, 2, false, 100);
        bottom = y - u(8);
    }
    int shown = 0;
    float y = bottom - lineH;
    for (auto it = g_chat.rbegin(); it != g_chat.rend() && shown < 7; ++it, ++shown) {
        uint64_t age = g_now - it->born;
        if (!typing && age > kChatMs) break;
        float a = typing || age < kChatMs - 1000 ? 1.0f : (kChatMs - age) / 1000.0f;
        bool sys = it->name.empty();
        float wN = sys ? 0 : measure(it->name, size, XBOLD, 15) + measure(" ", size, SEMI);
        float bodySize = std::round(size * 0.86f);
        float wB = sys ? measure(it->body, size, BLACK_IT, 0) : plainMeasure(it->body, bodySize);
        rect(x, y, u(10) + wN + wB + u(10), lineH - u(2), kNight0, 0.5f * a);
        float tx = x + u(10), ty = y + (lineH - u(2) - size * 1.2f) / 2;
        if (!sys) { text(it->name, tx, ty, size, XBOLD, it->colour, a, 0, true, 15); tx += wN; }
        if (sys) text(it->body, tx, ty, size, BLACK_IT, kMist, a, 0, true, 0);
        else plain(it->body, tx, ty + u(1), bodySize, kSand, a);
        y -= lineH;
    }
}

// A level meter, segments lit from the left: green, then amber, then red; `mark` is a tick (-1: none).
inline void meterBar(float x, float y, float w, float h, float level, float mark = -1, float a = 1) {
    int n = std::max(6, static_cast<int>(w / std::max(1.0f, u(9))));
    float gap = std::max(1.0f, u(2)), sw = (w - gap * (n - 1)) / n;
    int lit = static_cast<int>(std::round(std::clamp(level, 0.0f, 1.0f) * n));
    for (int i = 0; i < n; ++i) {
        float f = static_cast<float>(i) / n;
        uint32_t c = f < 0.65f ? kOk : (f < 0.85f ? kWarn : kDanger);
        float sx = x + i * (sw + gap);
        if (i < lit) rect(sx, y, sw, h, c, a);
        else rect(sx, y, sw, h, 0xFFFFFF, 0.14f * a);
    }
    if (mark >= 0) rect(std::round(x + w * std::clamp(mark, 0.0f, 1.0f)) - u(1), y - u(4), u(2), h + u(8), kSand, a);
}

// The microphone's loudness (RMS 0..1) as a meter's 0..1: -54 dB (nothing) to -6 dB (shouting).
inline float micMeter(float rms) {
    if (rms <= 0.0f) return 0;
    return std::clamp((20.0f * std::log10(rms) + 54.0f) / 48.0f, 0.0f, 1.0f);
}

// A small microphone: its body centred on (cx, cy), `s` tall.
inline void micIcon(float cx, float cy, float s, uint32_t rgb, float a = 1) {
    float bw = std::round(s * 0.36f), bh = std::round(s * 0.56f), t = std::max(1.0f, std::round(s * 0.09f));
    float top = std::round(cy - s / 2);
    rect(std::round(cx - bw / 2), top, bw, bh, rgb, a);
    float cw = std::round(s * 0.62f), cl = std::round(cx - cw / 2), cTop = top + std::round(bh * 0.55f), cBot = top + std::round(s * 0.74f);
    rect(cl, cTop, t, cBot - cTop, rgb, a);
    rect(cl + cw - t, cTop, t, cBot - cTop, rgb, a);
    rect(cl, cBot - t, cw, t, rgb, a);
    rect(std::round(cx - t / 2), cBot, t, std::round(s * 0.16f), rgb, a);
    rect(std::round(cx - bw / 2), top + std::round(s * 0.9f), bw, t, rgb, a);
}

// Voice chat, on the right above the bottom corner: whether we talk and whether the server passes our voice on,
// and above it who else is talking. The bottom right corner itself is the game's: its prompts ("Examinar  E",
// doors, ATMs, and the ones resources make with UiPrompt*) stack up from there.
struct VoiceView {
    int mic = 1;                     // 1 open, -1 no microphone, 0 not yet
    bool talking = false;            // our voice is going out now
    float level = 0;                 // our microphone, RMS 0..1
    std::string idle;                // what the chip says while we are quiet ("PUSH N TO TALK")
    std::string status;              // under it, while talking ("HEARD BY 2")
    uint32_t statusColour = kOk;
    std::string warn;                // a problem, in amber ("THE MICROPHONE HEARS NOTHING")
    std::vector<std::string> talkers;  // the others talking now
};

inline void voiceHud(const VoiceView& v) {
    float right = W - u(24), bottom = H - u(24) - u(140);  // room for three of the game's prompts under it
    // Ourselves.
    bool problem = v.mic < 0;
    float h = v.talking ? u(58) : u(36), edge = u(6);
    float y = bottom - h;
    std::string head = problem ? "NO MICROPHONE" : (v.talking ? "TALKING" : v.idle);
    uint32_t c = problem ? kDanger : (v.talking ? kAqua : kMist);
    float headSize = v.talking ? u(22) : u(16);
    float wHead = measure(head, headSize, v.talking ? XBOLD : BOLD, v.talking ? 60 : 100);
    float meterW = u(120);
    float wStatus = v.talking && !v.status.empty() ? measure(v.status, u(14), BOLD, 100) : 0;
    float wWarn = !v.warn.empty() ? measure(v.warn, u(14), BOLD, 100) : 0;
    float inner = v.talking ? std::max(wHead + u(14) + meterW, std::max(wStatus, wWarn)) : std::max(wHead, wWarn);
    float w = edge + u(12) + u(22) + u(10) + inner + u(16);
    if (!v.warn.empty()) h += u(20), y -= u(20);
    float x = right - w;
    rect(x, y, w, h, kNight0, v.talking || problem ? 0.86f : 0.6f);
    slant(x - lean(h) * 0.5f, y, edge + lean(h), h, c, v.talking || problem ? 1 : 0.7f);
    float ix = x + edge + u(12);
    float rowY = y + (v.talking ? u(19) : h / 2);
    if (!v.warn.empty() && !v.talking) rowY = y + u(18);
    micIcon(ix + u(11), rowY, u(22), c, problem ? 1 : (v.talking ? 1 : 0.8f));
    float tx = ix + u(32);
    text(head, tx, rowY - headSize * 0.62f, headSize, v.talking ? XBOLD : BOLD, v.talking ? kSand : c, 1, 0, false, v.talking ? 60 : 100);
    if (v.talking) {
        meterBar(tx + wHead + u(14), rowY - u(6), meterW, u(12), micMeter(v.level));
        if (!v.status.empty()) text(v.status, tx, y + u(34), u(14), BOLD, v.statusColour, 1, 0, false, 100);
    }
    if (!v.warn.empty()) text(v.warn, tx, y + h - u(22), u(14), BOLD, kWarn, 1, 0, false, 100);

    // The others, newest at the bottom, just above.
    float ry = y - u(8);
    size_t n = std::min<size_t>(v.talkers.size(), 6);
    for (size_t i = 0; i < n; ++i) {
        const std::string& name = v.talkers[i];
        float rh = u(30), size = u(19);
        float wn = measure(name, size, BOLD, 15);
        float rw = edge + u(10) + u(20) + u(8) + wn + u(14);
        ry -= rh;
        float rx = right - rw;
        rect(rx, ry, rw, rh, kNight0, 0.78f);
        slant(rx - lean(rh) * 0.5f, ry, edge + lean(rh), rh, kAqua, 1);
        voiceBars(rx + edge + u(10), ry + rh / 2, u(16), kAqua, 1, static_cast<uint32_t>(i * 7 + name.size()));
        text(name, rx + edge + u(38), ry + (rh - size * 1.2f) / 2, size, BOLD, kSand, 1, 0, false, 15);
        ry -= u(4);
    }
}

// The settings menu, in the middle of the screen: groups of rows, each a label and its value; the chosen
// row has a flamingo edge and arrows around its value. Every string here is one of a few, so `text` is fine.
struct MenuRow {
    std::string group;           // a heading before this row when it differs from the row above's
    std::string label, value, hint;
    int toggle = -1;             // -1: a choice; 0 off, 1 on: drawn as a switch
    float level = -1;            // 0..1: a bar under the value (sizes, volumes)
    float meter = -1;            // 0..1: a live meter instead of the value (the microphone)
    float mark = -1;             // 0..1: a tick on the meter (where the open microphone starts talking)
    bool button = false;         // the value is a button ("Play"): Enter presses it
};
struct MenuView {
    std::string title = "SETTINGS", keyName, status;
    std::string pages;           // "" or the other pages' keys and names, in the footer ("TAB DEBUG · TESTS")
    std::vector<MenuRow> rows;
    int sel = 0;
};

inline void menu(const MenuView& v) {
    rect(0, 0, static_cast<float>(W), static_cast<float>(H), 0x000000, 0.35f);
    float w = u(620), pad = u(22), rowH = u(42), groupH = u(36), band = u(5), headH = u(62), footH = u(54);
    // Rows first..end are shown: all when they fit the screen, else a window around the chosen row (scrolling).
    const int n = static_cast<int>(v.rows.size());
    const float room = static_cast<float>(H) - u(60) - (band + headH + footH + u(6));
    auto span = [&](int a, int b) {  // the height of rows a..b-1, a group heading before a and at each change
        float t = 0;
        for (int i = a; i < b; ++i) t += rowH + ((i == a || v.rows[i].group != v.rows[i - 1].group) ? groupH : 0);
        return t;
    };
    int first = 0, end = n;
    if (span(0, n) > room) {
        int sel = std::clamp(v.sel, 0, std::max(0, n - 1));
        first = sel;
        end = sel + 1;
        while (true) {  // grow the window both ways, the row before the chosen one first
            bool grew = false;
            if (first > 0 && span(first - 1, end) <= room) { --first; grew = true; }
            if (end < n && span(first, end + 1) <= room) { ++end; grew = true; }
            if (!grew) break;
        }
    }
    float h = band + headH + footH + u(6) + span(first, end);
    std::string last;
    float x = std::round((W - w) / 2), y = std::round((H - h) / 2);
    rect(x, y, w, h, kNight0, 0.92f);
    stripe(x, y, w, band);
    float ty = y + band;
    text(v.title, x + pad, ty + u(12), u(34), BLACK_IT, kSand, 1, 0, false);
    float right = x + w - pad;
    if (!v.keyName.empty()) {
        float kw = measure(v.keyName, u(15), BOLD, 60) + u(10);
        rect(right - kw, ty + u(22), kw, u(19), kMist, 1);
        text(v.keyName, right - kw / 2, ty + u(22), u(15), BOLD, kNight0, 1, 1, false, 60);
        right -= kw + u(8);
    }
    logo(right - logoWidth(u(20)), ty + u(20), u(20), kMist2, true);
    float ry = ty + headH;
    last.clear();
    if (first > 0) text("↑ MORE", x + w / 2, ty + headH - u(18), u(14), BOLD, kMist, 1, 1, false);
    for (int i = first; i < end; ++i) {
        const MenuRow& r = v.rows[i];
        if (i == first || r.group != last) {
            last = r.group;
            text(upper(r.group), x + pad, ry + u(12), u(15), BOLD, kMist, 1, 0, false, 140);
            rect(x + pad, ry + groupH - u(5), w - 2 * pad, u(1), kMist2, 0.5f);
            ry += groupH;
        }
        bool on = i == v.sel;
        float cy = ry + rowH / 2;
        if (on) {
            plate(x + u(8), ry + u(2), w - u(16), rowH - u(4), 0xFFFFFF, 0.08f);
            slant(x + u(8) - lean(rowH - u(4)) * 0.5f, ry + u(2), u(6) + lean(rowH - u(4)), rowH - u(4), kFlamingo, 1);
        }
        text(r.label, x + pad + u(8), cy - u(21) * 0.62f, u(21), SEMI, on ? kSand : 0xD9D2E9, 1, 0, false);
        float vx = x + w - pad - u(8);
        if (r.meter >= 0) {
            meterBar(vx - u(240), cy - u(7), u(240), u(14), r.meter, r.mark);
        } else if (r.button) {
            float bw = measure(r.value, u(16), BOLD, 80) + u(28);
            slant(vx - bw, cy - u(14), bw, u(28), on ? kFlamingo : kMist2, on ? 1 : 0.7f);
            text(upper(r.value), vx - bw / 2, cy - u(16) * 0.62f, u(16), BOLD, kSand, 1, 1, false, 80);
        } else if (r.toggle >= 0) {
            // A switch: a track with the knob at the left (off) or right (on), and the word before it.
            float tw = u(44), th = u(20), tx0 = vx - tw;
            rect(tx0, cy - th / 2, tw, th, r.toggle ? kOk : kMist2, r.toggle ? 0.9f : 0.6f);
            float kn = th - u(6);
            rect(r.toggle ? tx0 + tw - u(3) - kn : tx0 + u(3), cy - kn / 2, kn, kn, r.toggle ? kNight0 : kSand, 1);
            text(r.toggle ? "ON" : "OFF", tx0 - u(10), cy - u(15) * 0.62f, u(15), BOLD, r.toggle ? kOk : kMist, 1, 2, false, 100);
        } else {
            float vw = measure(r.value, u(20), BOLD, 20);
            if (on) {
                text("›", vx, cy - u(22) * 0.66f, u(22), BOLD, kFlamingo, 1, 2, false);
                vx -= u(18);
            }
            text(r.value, vx, cy - u(20) * 0.62f - (r.level >= 0 ? u(4) : 0), u(20), BOLD, on ? kSun : kSand, 1, 2, false, 20);
            if (r.level >= 0) {
                float bw = std::max(vw, u(90));
                rect(vx - bw, cy + u(10), bw, u(3), 0xFFFFFF, 0.18f);
                rect(vx - bw, cy + u(10), std::round(bw * std::clamp(r.level, 0.0f, 1.0f)), u(3), on ? kSun : kMist, 1);
            }
            if (on) text("‹", vx - std::max(vw, r.level >= 0 ? u(90) : 0.0f) - u(8), cy - u(22) * 0.66f, u(22), BOLD, kFlamingo, 1, 2, false);
        }
        ry += rowH;
    }
    // The chosen row's hint, then the keys and the status.
    float fy = ry + u(8);
    if (end < n) text("↓ MORE", x + w / 2, ry - u(15), u(14), BOLD, kMist, 1, 1, false);
    rect(x, fy - u(2), w, u(1), kMist2, 0.5f);
    if (v.sel >= 0 && v.sel < static_cast<int>(v.rows.size()) && !v.rows[v.sel].hint.empty())
        text(v.rows[v.sel].hint, x + pad, fy + u(6), u(17), SEMI, kMist, 1, 0, false);
    text("↑↓ CHOOSE · ←→ CHANGE · ESC CLOSE" + (v.pages.empty() ? std::string() : " · " + v.pages), x + pad, fy + u(30),
         u(14), SEMI, kMist2, 1, 0, false, 100);
    if (!v.status.empty()) text(upper(v.status), x + w - pad, fy + u(30), u(14), BOLD, kOk, 1, 2, false, 100);
}

}  // namespace kit
