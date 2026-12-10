// VI:MP's client scripts: the client side of FiveM-style resources, run in vimp.asi.
// One Lua 5.4 state per resource, with the FiveM API of server/src/prelude.lua (the same file the
// server runs), natives by FiveM name (natives_fivem.inc), and the network through vimp.cpp.
//
// Everything here runs on the game's script thread (natives need it): vimp.cpp calls in from tick().
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "types.h"

namespace scripts {

// What the script host needs from vimp.cpp.
struct Env {
    // A blob to the server (proto/src/blob.rs kinds), reliably and in order.
    void (*sendBlob)(uint8_t kind, const std::vector<uint8_t>& body) = nullptr;
    void (*log)(const char* line) = nullptr;
    // My server id (-1 before WELCOME).
    int (*myServerId)() = nullptr;
    std::string (*myName)() = nullptr;
    // The other players as the client knows them: server id, name and ped (none: not in range).
    struct Remote {
        int id;
        std::string name;
        Entity ped;
    };
    std::vector<Remote> (*remotes)() = nullptr;
};

void init(const Env& env, const std::string& dataDir);
// A whole blob from the server (KIND_FILE, KIND_START, KIND_STOP, KIND_EVENT, KIND_STATE, KIND_CONVAR).
void onBlob(uint8_t kind, const std::vector<uint8_t>& body);
// Every frame: threads due, key mappings.
void tick();
// The server dropped us or we joined again: stop every resource (the server sends them again).
void reset();
// For the debug overlay: how many resources run, and the last error.
size_t running();
std::string lastError();

// Interaction prompts and 3D text of the scripts (AddInteractionPrompt, DrawPrompt3D, DrawText3D), with their
// place in the world worked out for this frame. ui.h draws them (the game's UI_PROMPT natives draw nothing)
// and says when the player pressed a prompt's key.
struct Prompt {
    int id = 0;               // 0: drawn this frame only (DrawPrompt3D, DrawText3D); it takes no key
    Vector3 pos{};
    std::string key, text;    // key "": text only
    int vk = 0;               // the virtual key that presses it (0: none)
    float distance = 2.0f;    // nearer than this: the whole prompt, and the key works
    float range = 10.0f;      // nearer than this: seen (a dot past `distance`)
};
std::vector<Prompt> prompts();
// The player pressed prompt `id`'s key: the next tick() runs its onPress, raises vimp:promptPressed and
// makes IsInteractionPromptJustPressed true for that tick.
void promptPressed(int id);

}  // namespace scripts
