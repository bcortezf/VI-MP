// pending_test: the game's table of unfinished vehicles and its reference pool as pending.h reads them, no game.
// The two cases of gecko-vimp's pending.rs (see pending.h for the origin).
#include <cstdio>
#include <cstring>
#include <vector>

#include "pending.h"

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++fails;
}

constexpr uint64_t kAt = 0x700000000ull;

std::vector<uint8_t> table(uint32_t cap, uint32_t count, const std::vector<uint32_t>& ids) {
    std::vector<uint8_t> m(pending::kVehicleSet, 0);
    auto put = [&m](uint32_t v) {
        uint8_t b[4];
        std::memcpy(b, &v, 4);
        m.insert(m.end(), b, b + 4);
    };
    put(cap);
    put(count);
    for (size_t i = 0; i < 100; ++i) put(i < ids.size() ? ids[i] : 0);
    put(0);  // the next table's lock word
    return m;
}

auto reader(const std::vector<uint8_t>& mem) {
    return [&mem](uint64_t a, void* buf, size_t n) {
        if (a < kAt || a - kAt + n > mem.size()) return false;
        std::memcpy(buf, mem.data() + (a - kAt), n);
        return true;
    };
}

void theVehicleTableIsReadAndBounded() {
    pending::Table t;
    std::vector<uint8_t> mem = table(100, 3, {7, 8, 9});
    check(pending::readTable(kAt, reader(mem), t) && t.ids == std::vector<uint32_t>({7, 8, 9}), "table: three ids read");
    check(t.room() && t.has(8) && !t.has(10), "table: room, and who is listed");

    std::vector<uint32_t> full;
    for (uint32_t i = 1; i <= 60; ++i) full.push_back(i);
    mem = table(100, 60, full);
    check(pending::readTable(kAt, reader(mem), t) && !t.room(), "table: 60 listed, wait");

    // Run over: reported full, never read past the table.
    mem = table(100, 101, full);
    check(pending::readTable(kAt, reader(mem), t) && t.ids.size() == 100 && !t.room(), "table: a count past the capacity is full");

    // Another layout, an unreadable manager, a null manager.
    mem = table(64, 1, {1});
    check(!pending::readTable(kAt, reader(mem), t), "table: another capacity is not this table");
    check(!pending::readTable(kAt, [](uint64_t, void*, size_t) { return false; }, t), "table: unreadable");
    check(!pending::readTable(0, reader(mem), t), "table: no manager");
}

void poolUseReadsTheHeader() {
    uint8_t h[0x14] = {};
    auto set = [&h](size_t at, uint32_t v) { std::memcpy(h + at, &v, 4); };
    set(0x0C, 1000);
    set(0x10, 250);
    check(pending::poolUse(h) == 0.25f, "pool: a quarter in use");
    set(0x10, 2000);
    check(pending::poolUse(h) < 0, "pool: more in use than there is, not a pool");
    std::memset(h, 0, sizeof h);
    check(pending::poolUse(h) < 0, "pool: empty header");
}

}  // namespace

int main() {
    theVehicleTableIsReadAndBounded();
    poolUseReadsTheHeader();
    printf(fails ? "pending_test: %d FAILED\n" : "pending_test: all ok\n", fails);
    return fails ? 1 : 0;
}
