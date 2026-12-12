// Dev checklist: outfit, metaped dress and vehicle natives (inspired by Kerosene Diagnostics).
#pragma once

namespace outfitdiag {

inline void logCheck(const char* name, bool ok) { logf("outfitdiag: %s %s", ok ? "ok" : "MISSING", name); }

void run() {
    if (!g_cfg.dev) return;
    logf("outfitdiag: dev=1 outfit / veh native checklist");
    const bool os = osync::g_on == 1;
    logCheck("outfit pool path (outfitsync)", os);
    logCheck("outfit metaped path", ometa::ready());
    logCheck("vehicle state (vehsync)", vsync::g_on == 1);
    if (vsync::g_on == 1) {
        logCheck("vehicle preset look", vsync::g_look == 1);
        logCheck("vehicle lights reader", vsync::g_lights == 1);
    }
}

}  // namespace outfitdiag