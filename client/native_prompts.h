// native_prompts: the game's own interaction prompts (the UiPrompt* natives) for the resources' scripts.
//
// A prompt made with the natives is valid and enabled but never drawn: the game's prompt manager only
// evaluates prompts whose group (prompt +0xC48) is one of the groups added that frame, and every frame it
// clears its groups; only the game's own systems add them again (no native does). So every frame we put
// each prompt a script registered into VI:MP's group and add that group, the way the game's systems do.
// The analysis is in VIctory-runs\prompt-test\NATIVO.md (game build 1.0.2.1, disassembled 2026-12-10).
//
// Everything is checked against the game's bytes first: on another build, or if any check fails, it stays off
// and says so in vimp.log (the prompts are then made as before, just not shown).
//
// Runs on the game's script thread (scripts.cpp calls track/untrack, vimp.cpp calls tick).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace native_prompts {

using LogFn = void (*)(const char* line);

// gameBase: the game's module; build: getGameVersion(). debug: log the state of the scripts' prompts as it
// changes, and the label (hash and text) of every game prompt seen, once each.
bool init(uintptr_t gameBase, uint32_t build, LogFn log, bool debug);
bool ready();

// A prompt a script registered (UiPromptRegisterEnd), owned by a resource; untrack when it is deleted.
void track(int prompt, const std::string& owner);
void untrack(int prompt);
// The prompts a stopping resource leaves (the caller deletes them).
std::vector<int> untrackOwner(const std::string& owner);

// Our own text on a prompt (no game label needed): false if off or the prompt is not valid.
bool setText(int prompt, const char* utf8);

// Every frame: the group, and the diagnostics.
void tick();

}  // namespace native_prompts
