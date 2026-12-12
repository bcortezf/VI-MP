// outfit_test: what a player wears as it goes between games, and the steps of dressing a copy (outfit.h), no game.
// See outfit.h for where they come from.
#include <cstdio>
#include <string>

#include "outfit.h"

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++fails;
}

outfit::List list(int n, uint32_t seed = 0) {
    outfit::List l;
    for (int i = 0; i < n; ++i) l.push_back({0x10000000u + seed * 1000 + i, static_cast<uint32_t>(i % 3)});
    return l;
}

bool roundTrip(const outfit::List& l, size_t parts, const char* what) {
    auto p = outfit::pack(l);
    bool ok = p.size() == parts;
    for (auto& d : p) ok = ok && d.size() <= 200;
    outfit::Assembler a;
    outfit::List got;
    bool whole = false;
    for (size_t i = 0; i < p.size(); ++i) whole = a.feed(static_cast<uint8_t>(outfit::NODE_OUTFIT + i), p[i], got);
    outfit::List want = l;
    if (want.size() > 64) want.resize(64);
    check(ok && whole && got == want, what);
    return ok;
}

}  // namespace

int main() {
    using namespace outfit;
    check(isNode(9) && isNode(11) && !isNode(8) && !isNode(12), "nodes 9, 10 and 11 are the outfit's");
    check(fold(list(3)) != fold(list(3, 1)) && fold(list(3)) == fold(list(3)) && fold({}) != 0, "the fold tells lists apart");
    {
        List a = list(2), b = a;
        std::swap(b[0], b[1]);
        check(fold(a) != fold(b), "and their order");
    }
    roundTrip({}, 1, "an empty list is one part, and comes back empty");
    roundTrip(list(1), 1, "one item");
    roundTrip(list(24), 1, "24 items fit one node (200 bytes)");
    roundTrip(list(25), 2, "25 take two");
    roundTrip(list(64), 3, "64 take three");
    roundTrip(list(70), 3, "more than 64: the first 64");
    {
        auto p = pack(list(40));
        Assembler a;
        List got;
        check(!a.feed(10, p[1], got), "the second part alone is not a list");
        check(a.feed(9, p[0], got) && got == list(40), "with the first, in any order, it is");
        check(!a.feed(9, p[0], got) && !a.feed(10, p[1], got), "the same list again is not new");
        auto q = pack(list(5, 7));
        check(a.feed(9, q[0], got) && got == list(5, 7), "a shorter list in one part: the stale second part is ignored");
        auto r = pack(list(30, 9));
        check(!a.feed(9, r[0], got), "a new two-part list waits for its second part (the stored one is another list's)");
        check(a.feed(10, r[1], got) && got == list(30, 9), "and is whole with it");
    }
    {
        Part p;
        auto d = pack(list(3))[0];
        check(readPart(d, p) && p.items.size() == 3 && p.total == 3, "a part reads back");
        auto bad = d;
        bad[0] = 99;
        check(!readPart(bad, p), "a later format is not read");
    }
    {
        List l = list(3);
        for (size_t i = 0; i < l.size(); ++i) l[i].cat = 0x1B3E549Cu;
        roundTrip(l, static_cast<size_t>((l.size() + outfit::kPerPartKeys - 1) / outfit::kPerPartKeys), "format 2 with categories");
        Part p;
        auto packed = pack(l)[0];
        check(packed[0] == outfit::kFormatKeys, "format 2 header");
        check(readPart(packed, p) && p.items.size() == l.size() && p.items[0].cat == l[0].cat, "format 2 reads category");
    }
    {
        Part p;
        auto d = pack(list(3))[0];
        auto bad = d;
        bad.pop_back();
        check(!readPart(bad, p), "a part cut short is refused");
        bad = d;
        bad[2] = 4;
        Assembler a;
        List got;
        check(!a.feed(9, bad, got), "a part whose count does not add up is not a list");
        check(!a.feed(8, d, got), "another node is not a part");
    }
    {
        List want = list(5), worn = list(5);
        check(missing(want, worn) == 0, "nothing missing");
        worn.erase(worn.begin() + 1);
        worn[0].variant = 9;
        check(missing(want, worn) == 2, "a missing item and one of another variant");
    }

    // Dressing: the happy path.
    {
        Dress d(1000);
        check(d.next(500) == NOTHING && d.next(1000) == BUILD, "not before the copy has settled");
        d.built(true, 1000);
        check(d.next(1016) == POLL, "then it is polled");
        d.polled(false);
        check(d.next(5000) == POLL, "while it loads");
        d.polled(true);
        check(d.next(5016) == APPLY, "and applied once loaded");
        d.applied(true, 5016);
        check(d.next(6000) == NOTHING && d.next(6516) == VERIFY, "read back 1.5 s after");
        d.verified(0);
        check(d.next(7000) == NOTHING && d.next(13016) == RELEASE, "kept 8 s, then released");
        d.released(13016);
        check(d.next(13016) == DONE && d.ok() && d.pass == 1, "one pass, everything on");
    }
    // Not loaded in 10 s: released and tried again 2 s later, three attempts in all.
    {
        Dress d;
        for (int i = 0; i < 3; ++i) {
            uint64_t t = d.at;
            check(d.next(t) == BUILD, i == 0 ? "first attempt" : i == 1 ? "second attempt, 2 s after" : "third attempt");
            d.built(true, t);
            check(d.next(t + 10001) == RELEASE, "not loaded in 10 s: released");
            d.released(t + 10001);
        }
        check(d.next(999999) == DONE && !d.ok() && d.attempts == 3, "given up after three");
    }
    // Refused at once (no outfit, or the request refused): nothing to release.
    {
        Dress d;
        d.built(false, 0);
        check(d.phase == Dress::START && d.at == 2000 && d.attempts == 1, "a failed build is tried again 2 s later");
        d.built(false, 2000, "the body could not be read");
        check(d.attempts == 2 && std::string(d.why) == "the body could not be read", "a build can say why it failed");
    }
    // The apply refused: released, then tried again.
    {
        Dress d;
        d.built(true, 0);
        d.polled(true);
        d.applied(false, 100);
        check(d.next(100) == RELEASE, "an apply refused releases the outfit");
        d.released(100);
        check(d.phase == Dress::START && d.attempts == 1, "and tries again");
    }
    // Items missing: passes again while each one helps, at most 4.
    {
        Dress d;
        uint64_t t = 0;
        int missingAfter[] = {6, 3, 3};
        for (int i = 0; i < 3; ++i) {
            check(d.next(t) == BUILD, i == 0 ? "pass 1" : i == 1 ? "pass 2: 6 were missing" : "pass 3: it helped (3 missing)");
            d.built(true, t);
            d.polled(true);
            d.applied(true, t + 100);
            d.verified(missingAfter[i]);
            t += 100 + Dress::kKeep;
            check(d.next(t) == RELEASE, "released after the keep");
            d.released(t);
        }
        check(d.next(t) == DONE && !d.ok() && d.pass == 3 && d.last == 3, "pass 3 did not help: done, 3 missing");
    }
    {
        Dress d;
        uint64_t t = 0;
        for (int i = 0; i < 4; ++i) {
            d.built(true, t);
            d.polled(true);
            d.applied(true, t);
            d.verified(4 - i);  // 4, 3, 2, 1 missing
            t += Dress::kKeep;
            d.released(t);
        }
        check(d.next(t) == DONE && d.pass == 4 && d.last == 1, "never more than 4 passes");
    }
    {
        Dress d;
        d.built(true, 0);
        d.polled(true);
        d.applied(true, 0);
        d.verified(-1);
        d.released(Dress::kKeep);
        check(d.next(Dress::kKeep) == DONE && d.ok() && d.pass == 1, "a copy that cannot be read back: applied once, left so");
    }
    printf("%s\n", fails ? "outfit_test: FAILED" : "outfit_test: all passed");
    return fails ? 1 : 0;
}
