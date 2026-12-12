// pads.h without the game: the setting, the routes, and the import slots of this program (it imports XInput).
#include <cstdio>

#include "pads.h"
#include <xinput.h>

static int failed = 0;
#define CHECK(x)                                            \
    do {                                                    \
        const bool ok = (x);                                \
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", #x);   \
        if (!ok) ++failed;                                  \
    } while (0)

int main() {
    int c = 99;
    CHECK(pads::parse("", c) && c == pads::kAll);
    CHECK(pads::parse(" None ", c) && c == pads::kNone);
    CHECK(pads::parse("2", c) && c == 1);
    CHECK(!pads::parse("5", c) && !pads::parse("both", c));
    CHECK(pads::route(pads::kAll, 3) == 3);
    CHECK(pads::route(pads::kNone, 0) == -1);
    CHECK(pads::route(1, 0) == 1);  // the chosen pad is the first
    CHECK(pads::route(1, 1) == -1);  // the rest are gone

    const auto* self = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    CHECK(pads::importSlot(self, "KERNEL32", "GetModuleHandleW"));  // by name
    uintptr_t* slot = pads::importSlot(self, "xinput1_", "XInputGetState", 2);  // by ordinal, as xinput.lib links it
    CHECK(slot && *slot);
    CHECK(!pads::importSlot(self, "xinput", "NoSuchFunction"));
    CHECK(!pads::importSlot(self, "nosuchdll", "XInputGetState", 2));
    if (!slot) return 1;
    const uintptr_t real = *slot;

    XINPUT_STATE st{};
    XINPUT_VIBRATION still{};
    CHECK(pads::install(pads::kAll, self).rfind("off:", 0) == 0 && *slot == real);
    CHECK(pads::install(pads::kNone, self).rfind("on (", 0) == 0 && *slot != real);
    CHECK(XInputGetState(0, &st) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(XInputSetState(0, &still) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(pads::calls() == 2);  // both went through the filters
    CHECK(pads::install(1, self).rfind("on (", 0) == 0);
    CHECK(XInputGetState(1, &st) == ERROR_DEVICE_NOT_CONNECTED);  // only the first slot exists for the game
    pads::restore();
    CHECK(*slot == real);
    XInputGetState(0, &st);
    CHECK(pads::calls() == 3);  // not through the filter any more

    std::printf("pads_test: %s\n", failed ? "FAILED" : "all ok");
    return failed ? 1 : 0;
}
