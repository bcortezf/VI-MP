// logup_test: sending our log in pieces of whole lines, within the rate (logup.h), no game.
#include "logup.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_failed = 0, g_checks = 0;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAILED: %s\n", what);
    }
}

int main() {
    std::vector<std::string> got;
    auto send = [&](const std::string& s) { got.push_back(s); };

    logup::Sender idle;
    idle.feed("a\n", 2);
    check(idle.pump(1000, 8, send) == 0 && got.empty(), "nothing goes before the server asks");

    logup::Sender s;
    s.start(0);
    std::string log;
    for (int i = 0; i < 400; ++i) log += "[12:00:00.000] line " + std::to_string(i) + "\n";
    log += "unfinished";
    s.feed(log.data(), log.size());
    check(s.readTo == log.size(), "what was read is counted");
    s.pump(0, 100, send);
    size_t first = 0;
    for (auto& p : got) first += p.size();
    check(first > 0 && first <= static_cast<size_t>(logup::kBurst), "at first, at most a burst");
    bool whole = true, small = true;
    for (auto& p : got) {
        whole = whole && !p.empty() && p.back() == '\n';
        small = small && p.size() <= logup::kChunk;
    }
    check(whole && small, "pieces of whole lines, kChunk at most");

    // A second later: about kBytesPerSec more; ten seconds: all but the unfinished line.
    size_t before = got.size();
    s.pump(1000, 100, send);
    size_t more = 0;
    for (size_t i = before; i < got.size(); ++i) more += got[i].size();
    check(more <= logup::kBurst && more > 0, "the rate holds");
    for (uint64_t t = 2000; t <= 12000; t += 100) s.pump(t, 4, send);
    std::string joined;
    for (auto& p : got) joined += p;
    check(joined + "unfinished" == log, "everything, in order, but the line not ended yet");
    check(s.carry == "unfinished", "which waits");
    s.feed(" now\n", 5);
    s.pump(20000, 4, send);
    check(got.back() == "unfinished now\n", "and goes once it ends");

    // room 0 (the reliable channel is busy): nothing.
    s.feed("x\n", 2);
    size_t n = got.size();
    check(s.pump(30000, 0, send) == 0 && got.size() == n, "a busy channel holds it");

    // A line longer than a piece is cut.
    logup::Sender l;
    l.start(0);
    std::string big(3000, 'z');
    big += "\n";
    l.feed(big.data(), big.size());
    got.clear();
    for (uint64_t t = 0; t <= 2000; t += 100) l.pump(t, 4, send);
    std::string back;
    for (auto& p : got) back += p;
    check(back == big && got.size() == 3 && got[0].size() == logup::kChunk, "a long line is cut into pieces");

    // A new visit starts again from the first line.
    l.start(5000);
    check(l.readTo == 0 && l.sent == 0 && l.carry.empty() && l.asked, "start: from the first line again");

    std::printf("logup_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
