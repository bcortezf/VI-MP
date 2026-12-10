#pragma once
// The game's phone, which VI opens with a key near the chat's old one. VI's native table has no phone natives
// (no DESTROY_MOBILE_PHONE, CAN_PHONE_BE_SEEN_ON_SCREEN), and VI's control numbers are not known yet, so:
// - "controls" in the chat: for 15 s, every control action the game sees pressed goes to the log and the chat
//   ("controls: group 0 action N"). Open the phone then, and put that number in phone_action=.
// - disable_phone=1 (the default; F2 "Game phone"): DISABLE_CONTROL_ACTION(0, phone_action) every frame. With no
//   phone_action it disables nothing and says so once in the log.
// - The log says when our ped starts and stops the phone task (IS_PED_RUNNING_MOBILE_PHONE_TASK), with the game's
//   scripts at that moment, in case the phone is a script freeroam_kill= could end.
// Every native here is guarded: their arguments come from GTAVI-Native-Database, not from a test.
namespace phone {

constexpr int kActions = 400;  // actions probed per group (V has about 360)
uint64_t g_probeUntil = 0;
bool g_said = false, g_inTask = false, g_broken = false;
uint64_t g_lastTaskCheck = 0;
int g_lastSaidAction = -2;

bool command(const std::string& line) {
    if (line != "controls" && line != "/controls") return false;
    g_probeUntil = nowMs() + 15000;
    logf("controls: listening for 15 s");
    kit::chatLine("controls", "15 s: press the key (open the phone); the numbers go to " + g_logName, kit::kSun);
    return true;
}

bool guardedPressed(int group, int action, bool& out) {
    __try {
        out = PAD::IS_CONTROL_JUST_PRESSED(group, static_cast<Hash>(action)) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedDisable(int action) {
    __try {
        PAD::DISABLE_CONTROL_ACTION(0, static_cast<Hash>(action), TRUE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedPhoneTask(Ped me, bool& out) {
    __try {
        out = PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(me, FALSE) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void step(Ped me, uint64_t now) {
    if (g_broken) return;
    if (g_probeUntil && now < g_probeUntil) {
        for (int group : {0, 2})
            for (int a = 0; a < kActions; ++a) {
                bool on = false;
                if (!guardedPressed(group, a, on)) {
                    logf("controls: IS_CONTROL_JUST_PRESSED failed (group %d action %d); stopped", group, a);
                    g_probeUntil = 0;
                    break;
                }
                if (!on) continue;
                logf("controls: group %d action %d just pressed", group, a);
                char b[64];
                snprintf(b, sizeof b, "group %d action %d", group, a);
                kit::chatLine("controls", b, kit::kSun);
            }
    } else if (g_probeUntil) {
        g_probeUntil = 0;
        logf("controls: done");
    }
    if (g_phoneOff) {
        if (g_phoneAction >= 0) {
            if (!guardedDisable(g_phoneAction)) {
                logf("phone: DISABLE_CONTROL_ACTION failed; the phone is left alone");
                g_broken = true;
                return;
            }
            if (g_lastSaidAction != g_phoneAction) {
                logf("phone: action %d disabled every frame (disable_phone=1)", g_phoneAction);
                g_lastSaidAction = g_phoneAction;
            }
        } else if (!g_said) {
            logf("phone: disable_phone=1 but phone_action is not set: nothing disabled (type controls in the chat and open "
                 "the phone to find its number)");
            g_said = true;
        }
    } else if (g_lastSaidAction != -1) {
        logf("phone: not disabled (disable_phone=0)");
        g_lastSaidAction = -1;
    }
    if (me.valid() && now - g_lastTaskCheck >= 250) {
        g_lastTaskCheck = now;
        bool in = false;
        if (!guardedPhoneTask(me, in)) {
            logf("phone: IS_PED_RUNNING_MOBILE_PHONE_TASK failed; no longer watched");
            g_broken = !g_phoneOff || g_phoneAction < 0;
            g_lastTaskCheck = ~0ull >> 1;
            return;
        }
        if (in != g_inTask) {
            g_inTask = in;
            std::string list;
            char one[24];
            for (auto& [id, h] : freeroam::g.threads) {
                snprintf(one, sizeof one, "%s%08X:%d", list.empty() ? "" : " ", h, id);
                list += one;
            }
            logf("phone: our ped %s the phone (scripts now: %s)", in ? "took out" : "put away", list.empty() ? "-" : list.c_str());
        }
    }
}

}  // namespace phone
