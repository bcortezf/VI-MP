// NUI: resource web pages (FiveM's `ui_page`) over the game. The browser is not in the game: vimp.exe
// (`vimp nui`, cli/src/nui.rs) shows the pages in a transparent WebView2 window kept over the game's
// window, and talks to vimp.asi over a local TCP socket. scripts.cpp drives this; everything here runs
// on the game's script thread, never blocks, and does nothing until a resource with a page starts.
//
// Frames on the socket (both ways): u32 length, then the body: u8 kind, then its fields, each a u32
// length and its bytes (numbers as 4 bytes, little-endian).
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace nui {

// The vimp.exe that shows the pages (empty: resource pages stay off) and the log.
void init(const std::string& hostExe, void (*log)(const char*));
// A resource with a page started: its files go over and the page opens (the helper starts the first time).
void page(const std::string& res, const std::string& path, const std::map<std::string, std::string>& files);
// It stopped: its page goes, and with it the focus it held.
void drop(const std::string& res);
bool hasPage(const std::string& res);
// SendNUIMessage: a JSON text, to the resource's page as a `message` event.
void message(const std::string& res, const std::string& json);
// SetNuiFocus: keyboard and mouse to the page (the game gets neither while one holds them).
void focus(const std::string& res, bool keyboard, bool cursor);
bool focused();
// The answer to a page's call (the callback's cb), by the call's id.
void reply(uint32_t id, const std::string& text);
// Every frame: connects, sends and reads. `call` gets each callback the pages made: resource, name,
// body (as the page sent it) and the id to reply to.
void poll(const std::function<void(const std::string&, const std::string&, const std::string&, uint32_t)>& call);
// The server dropped us: every page goes (the helper stays for the next server).
void reset();

}  // namespace nui
