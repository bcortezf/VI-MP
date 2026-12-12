// Our log, sent to a server that keeps its players' logs (docs/PROTOCOL.md, "Client logs"). The server's owner reads
// them to find what went wrong in a game they did not see.
//
// - After WELCOME we send blob HELLO_LOGS when log_upload=1 (the default). A server with vimp_client_logs on answers
//   the same; then we send our log (vimp.log, or the file log= names), from its first line, as KIND_LOG pieces of
//   whole lines, and every line written after, until we leave. A server that keeps none (off, or older) never
//   answers, and nothing is sent. log_upload=0: we do not offer it.
// - The server tells us in the chat that it keeps it.
// - Slowly: kBytesPerSec on average, and only while the reliable channel has little waiting, so the game's own
//   items (shots, hits, cars) go first.
//
// Sender is the part with no game in it (logup_test.cpp). Log lines start "log:". VI:MP's own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace logup {

constexpr uint8_t KIND_HELLO_LOGS = 25, KIND_LOG = 26;
constexpr size_t kChunk = 1024;                // LOG_CHUNK: the most one KIND_LOG carries
constexpr uint64_t kBytesPerSec = 16 * 1024;   // under the server's 32 KB a second
constexpr double kBurst = 8 * 1024;            // the most sent at once after a quiet while
constexpr size_t kReadAhead = 16 * 1024;       // the file is read on while less than this waits here

// What of the log was sent, and what was read and waits.
struct Sender {
    bool asked = false;      // the server asked for it (HELLO_LOGS came back)
    uint64_t readTo = 0;     // bytes of the file read
    uint64_t sent = 0;       // bytes of it sent
    std::string carry;       // read, not sent yet (an unfinished line, or held back by the rate)
    double budget = kBurst;  // bytes that may go now
    uint64_t lastAt = 0;

    void start(uint64_t now) {
        *this = Sender{};
        asked = true;
        lastAt = now;
    }

    bool wantsMore() const { return asked && carry.size() < kReadAhead; }

    void feed(const char* p, size_t n) {
        carry.append(p, n);
        readTo += n;
    }

    // Sends (send(const std::string&)) up to `room` pieces now, within the rate: each whole lines of at most kChunk
    // bytes, a line longer than kChunk cut. An unfinished last line waits for its end. Returns how many went.
    template <typename F> size_t pump(uint64_t now, size_t room, F send) {
        if (!asked) return 0;
        budget += static_cast<double>(now - lastAt) * static_cast<double>(kBytesPerSec) / 1000.0;
        if (budget > kBurst) budget = kBurst;
        lastAt = now;
        size_t n = 0;
        while (n < room && !carry.empty()) {
            size_t window = carry.size() < kChunk ? carry.size() : kChunk;
            size_t nl = carry.rfind('\n', window - 1);
            size_t cut;
            if (nl != std::string::npos) cut = nl + 1;
            else if (carry.size() >= kChunk) cut = kChunk;  // one line longer than a piece
            else break;                                      // its end is not written yet
            if (static_cast<double>(cut) > budget) break;
            send(carry.substr(0, cut));
            carry.erase(0, cut);
            budget -= static_cast<double>(cut);
            sent += cut;
            ++n;
        }
        return n;
    }
};

}  // namespace logup
