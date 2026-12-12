// netlost_test: netlost.h (when the connection-lost box shows, counts down, goes away or disconnects), no game.
#include "netlost.h"

#include <cstdio>

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

int main() {
    using namespace netlost;
    const uint64_t after = 3000, count = 15000;
    {
        Watch w;
        check(w.step(1000, 0, false, after, count) == NOTHING, "not joined yet: nothing, however long");
        check(w.step(1000, 900, true, after, count) == NOTHING, "news 100 ms ago: nothing");
        check(w.step(3800, 900, true, after, count) == NOTHING, "2.9 s of silence: nothing yet");
        check(w.step(3900, 900, true, after, count) == SHOW, "3 s of silence: the box");
        check(w.left(3900, count) == 15 && w.frac(3900, count) == 1.0f, "it starts at 15 s");
        check(w.step(10900, 900, true, after, count) == SHOW && w.left(10900, count) == 8, "7 s later: 8 s to go");
        check(w.step(11000, 10950, true, after, count) == BACK, "the server answers: the box goes");
        check(w.step(11100, 10950, true, after, count) == NOTHING, "and stays away");
    }
    {
        Watch w;
        w.step(5000, 1000, true, after, count);
        check(w.lostSince == 5000, "the countdown starts when the box shows");
        check(w.step(19999, 1000, true, after, count) == SHOW && w.left(19999, count) == 1, "1 ms short: still counting");
        check(w.step(20000, 1000, true, after, count) == DISCONNECT, "15 s after the box: disconnect");
        check(w.dropped, "once");
        check(w.step(20100, 1000, true, after, count) == NOTHING, "after that: nothing more");
        check(w.step(20200, 20150, true, after, count) == NOTHING, "news after we left: still nothing (we stay out)");
    }
    {
        Watch w;
        check(w.step(9000, 1000, true, 0, count) == NOTHING, "conn_lost_after=0: never");
        Watch v;
        v.step(5000, 1000, true, after, count);
        check(v.step(5100, 1000, false, after, count) == BACK, "a rejoin in progress that is not let in yet: the box goes");
    }
    {
        Watch w;
        check(w.step(5000, 0, true, after, count) == SHOW, "joined but never heard (cannot happen): the box");
        check(w.step(5000, 6000, true, after, count) == BACK, "news stamped after now (clock): not silent");
    }
    std::printf("%s\n", g_fail ? "SOME CHECKS FAILED" : "all checks passed");
    return g_fail ? 1 : 0;
}
