// Checks on what the server sends for client scripts, before it is used: resource names, the paths
// of a resource's files, file paths built from them, and which blobs the script host takes.
// Header-only and free of the game, so that script_guard_test.cpp can test it on its own.
#pragma once
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace script_guard {

constexpr size_t kMaxResourceName = 64;
constexpr size_t kMaxFilePath = 260;

// A name Windows keeps for a device (CON, NUL, COM1...), alone or before an extension ("nul.txt").
inline bool isReservedDeviceName(std::string_view s) {
    std::string_view stem = s.substr(0, s.find('.'));
    while (!stem.empty() && (stem.back() == ' ')) stem.remove_suffix(1);
    std::string up;
    for (char c : stem) up.push_back(static_cast<char>(toupper(static_cast<unsigned char>(c))));
    if (up == "CON" || up == "PRN" || up == "AUX" || up == "NUL" || up == "CONIN$" || up == "CONOUT$") return true;
    if (up.size() == 4 && (up.compare(0, 3, "COM") == 0 || up.compare(0, 3, "LPT") == 0)) {
        char d = up[3];
        if (d >= '0' && d <= '9') return true;
    }
    // COM and LPT with a superscript digit (¹ ² ³ in UTF-8 and in Windows-1252).
    if (up.size() >= 4 && (up.compare(0, 3, "COM") == 0 || up.compare(0, 3, "LPT") == 0)) {
        std::string_view tail(up.data() + 3, up.size() - 3);
        if (tail == "\xC2\xB9" || tail == "\xC2\xB2" || tail == "\xC2\xB3" || tail == "\xB9" || tail == "\xB2" || tail == "\xB3")
            return true;
    }
    return false;
}

// A resource name: 1 to 64 of [A-Za-z0-9_-], and not a device name.
inline bool validResourceName(std::string_view s) {
    if (s.empty() || s.size() > kMaxResourceName) return false;
    for (char c : s) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return false;
    }
    return !isReservedDeviceName(s);
}

// The path of a file inside a resource: relative, '/' between parts, no empty, "." or ".." part, no
// drive, no backslash, no ':' (streams), no control character, no device name, no part ending in a
// dot or a space (Windows drops those), at most 260 bytes.
inline bool validResourceFile(std::string_view s) {
    if (s.empty() || s.size() > kMaxFilePath) return false;
    if (s.front() == '/') return false;
    size_t start = 0;
    while (start <= s.size()) {
        size_t end = s.find('/', start);
        if (end == std::string_view::npos) end = s.size();
        std::string_view part = s.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (part.back() == '.' || part.back() == ' ') return false;
        for (char c : part) {
            unsigned char u = static_cast<unsigned char>(c);
            if (u < 0x20 || u == 0x7F || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                return false;
        }
        if (isReservedDeviceName(part)) return false;
        start = end + 1;
    }
    return true;
}

// A manifest's ui_page as a file path: '/' for '\\', and no leading "./" or '/' (as the server writes
// its files' paths). Check the result with validResourceFile.
inline std::string normalizedPagePath(std::string_view s) {
    std::string p(s);
    for (char& c : p)
        if (c == '\\') c = '/';
    for (;;) {
        if (p.compare(0, 2, "./") == 0) p.erase(0, 2);
        else if (!p.empty() && p[0] == '/') p.erase(0, 1);
        else break;
    }
    return p;
}

// Whether `candidate`, once made absolute and resolved, is inside `base` (and is not `base` itself).
inline bool pathInside(const std::filesystem::path& base, const std::filesystem::path& candidate) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path b = fs::weakly_canonical(fs::absolute(base, ec), ec);
    if (ec) return false;
    fs::path c = fs::weakly_canonical(fs::absolute(candidate, ec), ec);
    if (ec) return false;
    fs::path rel = c.lexically_relative(b);
    if (rel.empty() || rel.is_absolute() || rel.has_root_name() || rel == ".") return false;
    return *rel.begin() != "..";
}

// The blob kinds the script host handles (proto/src/blob.rs): FILE, EVENT, START, STOP, STATE, CONVAR.
inline bool isScriptBlob(uint8_t kind) { return kind >= 2 && kind <= 7; }

// Whether the script host takes a blob: never while scripts are off (scripts=0 in vimp.ini).
inline bool acceptBlob(uint8_t kind, bool scriptsEnabled) { return scriptsEnabled && isScriptBlob(kind); }

}  // namespace script_guard
