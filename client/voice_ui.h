// voice_ui.h: voice chat on screen (kit::voiceHud, on the right above the game's prompts).
//
// - Ourselves: a chip with the push-to-talk key while we are quiet; while we talk, TALKING, the microphone's
//   level, and what the server says became of our voice (VOICE_ACK): how many players it went to, nobody in
//   range, muted, or no reply. A microphone that hears nothing while we talk gets a warning.
// - The others: the names of the players whose voice is coming in now, above the chip.
// Name tags and the player list mark a talking player too (ui.h).
//
// Included by vimp.cpp inside its anonymous namespace, after ui.h and settings.h.
#pragma once

namespace voiceui {

uint64_t g_talkSince = 0;  // when we started talking (0: quiet)
uint64_t g_loudAt = 0;     // when the microphone last heard more than silence
bool g_everAck = false;    // this server tells us what becomes of our voice

// The chip's line while talking, and its colour.
std::string status(uint64_t now, uint32_t& colour) {
    voice::Core::Ack a = g_voice.ack();
    if (a.at) g_everAck = true;
    bool fresh = a.at && now - a.at < 900 && a.at + 100 >= g_talkSince;
    colour = kit::kMist;
    if (g_myId < 0) { colour = kit::kDanger; return "NOT CONNECTED"; }
    if (fresh && a.muted) { colour = kit::kDanger; return "THE SERVER MUTED YOU"; }
    if (fresh && a.heardBy > 0) {
        colour = kit::kOk;
        return "HEARD BY " + std::to_string(a.heardBy) + (a.heardBy == 1 ? " PLAYER" : " PLAYERS");
    }
    if (fresh) { colour = kit::kWarn; return "NOBODY IN RANGE HEARS YOU"; }
    if (now - g_talkSince < 900) return "SENDING";
    if (g_everAck) { colour = kit::kDanger; return "NO REPLY FROM THE SERVER"; }
    return "SENDING TO THE SERVER";  // a server too old to say more
}

void draw(uint64_t now) {
    if (!g_cfg.voice || !g_voiceOn || !g_cfg.voiceHud) return;
    const voice::Scripted& sc = voice::scripted();
    kit::VoiceView v;
    v.mic = g_voice.micState.load();
    v.level = g_voice.micLevel.load();
    v.talking = g_voice.selfTalking(now);
    if (v.level > 0.004f) g_loudAt = now;
    if (v.talking && !g_talkSince) { g_talkSince = now; g_loudAt = now; }
    if (!v.talking) g_talkSince = 0;
    v.idle = g_cfg.voiceOpen ? "OPEN MIC" : "PUSH " + settings::keyName(g_cfg.voiceKey) + " TO TALK";
    if (v.talking) v.status = status(now, v.statusColour);
    if (v.talking && now - g_talkSince > 1200 && now - g_loudAt > 1200) v.warn = "THE MICROPHONE HEARS NOTHING";
    if (sc.active && sc.muted) v.warn = "MUTED BY A SCRIPT";
    if (g_voice.monitor.load()) v.warn = "YOU HEAR YOURSELF (SETTINGS)";
    for (auto& [id, range] : g_voice.speakers()) {
        if (!g_voice.talking(id, now)) continue;
        auto f = g_remotes.find(id);
        v.talkers.push_back(f != g_remotes.end() && !f->second.name.empty() ? f->second.name : "#" + std::to_string(id));
    }
    std::sort(v.talkers.begin(), v.talkers.end());
    kit::voiceHud(v);
}

}  // namespace voiceui
