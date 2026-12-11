// Latent events in C++: the same pieces, rates and limits as proto/src/latent.rs (docs/PROTOCOL.md).
// Used by scripts.cpp in the game and checked by wire_test with no game.
//
// A KIND_LATENT blob is one piece: u32 transfer number, u32 total, u32 offset, bytes. The bytes of a
// transfer's pieces together are a KIND_EVENT body. The reliable lane hands pieces over once and in
// order. Pieces go only to a server that answered KIND_HELLO_LATENT.
//
// The behaviour (a rate per event, 25 000 bytes a second when none is given) is that of FiveM's
// TriggerLatentClientEvent / TriggerLatentServerEvent; the code is VI:MP's own.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <vector>

namespace latent {

constexpr uint32_t kDefaultRate = 25000;       // bytes a second
constexpr size_t kMaxPiece = 1000, kMinPiece = 64;
constexpr size_t kWindow = 128;                // no piece while this many reliable items are unacked
constexpr size_t kMaxActive = 8;               // transfers worked on at once
constexpr size_t kMaxBlob = 4u << 20;
constexpr size_t kMaxActiveBytes = 2 * kMaxBlob;
constexpr size_t kMaxQueuedBytes = 8 * kMaxBlob;
constexpr size_t kPieceHeader = 12;
constexpr size_t kItemData = 200;              // wire::kMaxData

class Outbox {
public:
    // Queues a KIND_EVENT body at `rate` bytes a second (0 or less: the default). False: empty, over
    // kMaxBlob, or too much waits already.
    bool push(std::vector<uint8_t> body, int64_t rate) {
        if (body.empty() || body.size() > kMaxBlob || queued() + body.size() > kMaxQueuedBytes) return false;
        Transfer t;
        t.id = ++next_;
        t.rate = rate <= 0 ? kDefaultRate : static_cast<uint64_t>(std::min<int64_t>(rate, UINT32_MAX));
        t.body = std::move(body);
        t.credit = t.piece() * 1000;  // the first piece goes at once
        queue_.push_back(std::move(t));
        return true;
    }

    bool empty() const { return queue_.empty(); }
    void clear() { queue_.clear(); }

    // The KIND_LATENT bodies to send now. `unacked`: reliable items in flight to the server.
    std::vector<std::vector<uint8_t>> pump(uint64_t now, size_t unacked) {
        std::vector<std::vector<uint8_t>> out;
        size_t active = 0, bytes = 0;
        for (const Transfer& t : queue_) {
            if (active == kMaxActive || (active > 0 && bytes + t.body.size() > kMaxActiveBytes)) break;
            ++active;
            bytes += t.body.size();
        }
        if (!active) return out;
        for (size_t i = 0; i < active; ++i) {
            Transfer& t = queue_[i];
            uint64_t elapsed = t.started && now > t.last ? now - t.last : 0;
            t.started = true;
            t.last = now;
            // No more than 200 ms of the rate saved up (two pieces at least): no burst after a stall.
            uint64_t most = std::max<uint64_t>(2 * t.piece(), t.rate / 5) * 1000;
            t.credit = std::min(t.credit + std::min<uint64_t>(elapsed, 60000) * t.rate, most);
        }
        size_t first = ++turn_ % active, items = unacked;
        bool any = true;
        while (any && items < kWindow) {
            any = false;
            for (size_t k = 0; k < active && items < kWindow; ++k) {
                Transfer& t = queue_[(first + k) % active];
                size_t n = std::min(t.piece(), t.body.size() - t.sent);
                if (!n || t.credit < n * 1000) continue;
                std::vector<uint8_t> b(kPieceHeader + n);
                uint32_t head[3] = {t.id, static_cast<uint32_t>(t.body.size()), static_cast<uint32_t>(t.sent)};
                std::memcpy(b.data(), head, kPieceHeader);  // little-endian, as the whole protocol
                std::memcpy(b.data() + kPieceHeader, t.body.data() + t.sent, n);
                t.sent += n;
                t.credit -= n * 1000;
                items += (b.size() + kItemData - 1) / kItemData;
                out.push_back(std::move(b));
                any = true;
            }
        }
        queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [](const Transfer& t) { return t.sent >= t.body.size(); }),
                     queue_.end());
        return out;
    }

private:
    struct Transfer {
        uint32_t id = 0;
        std::vector<uint8_t> body;
        size_t sent = 0;
        uint64_t rate = kDefaultRate;
        uint64_t credit = 0;  // what may go now, in thousandths of a byte
        uint64_t last = 0;
        bool started = false;
        size_t piece() const { return std::min(std::max(static_cast<size_t>(rate / 10), kMinPiece), kMaxPiece); }
    };
    size_t queued() const {
        size_t n = 0;
        for (const Transfer& t : queue_) n += t.body.size();
        return n;
    }
    uint32_t next_ = 0;
    size_t turn_ = 0;
    std::deque<Transfer> queue_;
};

class Inbox {
public:
    void clear() { parts_.clear(); }

    // A KIND_LATENT body; true and the event body in `out` once its last piece is in. A piece that does
    // not follow, or a transfer past the limits, is dropped.
    bool push(const std::vector<uint8_t>& piece, std::vector<uint8_t>& out) {
        if (piece.size() <= kPieceHeader) return false;
        uint32_t head[3];
        std::memcpy(head, piece.data(), kPieceHeader);
        const uint32_t id = head[0];
        const size_t total = head[1], offset = head[2], n = piece.size() - kPieceHeader;
        if (total > kMaxBlob) {
            parts_.erase(id);
            return false;
        }
        if (offset == 0) {
            parts_.erase(id);
            size_t held = 0;
            for (const auto& [k, p] : parts_) held += p.total;
            if (parts_.size() >= 2 * kMaxActive || held + total > kMaxActiveBytes) return false;
            parts_[id].total = total;
        }
        auto f = parts_.find(id);
        if (f == parts_.end()) return false;
        Part& p = f->second;
        if (p.total != total || p.data.size() != offset || offset + n > total) {
            parts_.erase(f);
            return false;
        }
        p.data.insert(p.data.end(), piece.begin() + kPieceHeader, piece.end());
        if (p.data.size() < total) return false;
        out = std::move(p.data);
        parts_.erase(f);
        return true;
    }

private:
    struct Part {
        size_t total = 0;
        std::vector<uint8_t> data;
    };
    std::map<uint32_t, Part> parts_;
};

}  // namespace latent
