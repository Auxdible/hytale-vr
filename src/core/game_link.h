#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hvr {

// The link to the server plugin on someone else's PC. Its lines travel inside
// Hytale's own connection to the world, so there's nothing to reach or open.
//
// Both ways the connection carries packets one after another: their length and
// their number, 4 bytes each, and then as many bytes. The plugin's lines come
// in packets that hold kGameLinkMark, and Hytale ignores those. Ours go between
// two of Hytale's packets, and the plugin takes them out before Hytale's
// server sees them. Nothing is sent before the plugin's LINK line, so a server
// without the plugin never gets anything from us.
inline constexpr char kGameLinkMark[] = "HytaleVR>";

// Follows where packets begin and end in bytes that come in pieces.
class PacketStream {
public:
    // Calls packet(data, size) for each whole packet with our mark near its start.
    template <typename F>
    void feed(const uint8_t* data, size_t size, F&& packet) {
        while (size > 0 && !broken_) {
            if (header_size_ < 8) {
                const size_t take = size < 8 - header_size_ ? size : 8 - header_size_;
                std::memcpy(header_ + header_size_, data, take);
                header_size_ += take, data += take, size -= take;
                if (header_size_ < 8) return;
                left_ = header_[0] | header_[1] << 8 | header_[2] << 16 | static_cast<size_t>(header_[3]) << 24;
                // Longer than Hytale allows: these aren't packets.
                if (left_ > 1'677'721'600) {
                    broken_ = true;
                    return;
                }
                keep_ = left_ > sizeof(kGameLinkMark) && left_ <= kMost;
                kept_.clear();
            }
            const size_t take = size < left_ ? size : left_;
            if (keep_) {
                kept_.append(reinterpret_cast<const char*>(data), take);
                if (!marked() && (kept_.size() >= kNear || take == left_)) keep_ = false;
            }
            data += take, size -= take, left_ -= take;
            if (left_ == 0) {
                if (keep_) packet(kept_.data(), kept_.size());
                header_size_ = 0;
                keep_ = false;
            }
        }
    }
    // Whether another packet may go here.
    bool between() const { return !broken_ && header_size_ == 0; }

private:
    static constexpr size_t kNear = 64, kMost = 4 * 1024 * 1024;
    bool marked() const {
        const size_t at = kept_.find(kGameLinkMark);
        return at != std::string::npos && at < kNear;
    }

    uint8_t header_[8]{};
    size_t header_size_ = 0, left_ = 0;
    bool keep_ = false, broken_ = false;
    std::string kept_;
};

// The plugin's text in one of its packets: after the mark, its length in 7-bit
// pieces, the lowest first, and then the text. False when it isn't one.
inline bool read_link_text(const char* data, size_t size, std::string& text) {
    const std::string_view all(data, size);
    size_t at = all.find(kGameLinkMark);
    if (at == std::string_view::npos) return false;
    at += sizeof(kGameLinkMark) - 1;
    size_t length = 0;
    for (int shift = 0;; shift += 7) {
        if (at >= size || shift > 28) return false;
        const uint8_t byte = static_cast<uint8_t>(data[at++]);
        length |= static_cast<size_t>(byte & 127) << shift;
        if (!(byte & 128)) break;
    }
    if (length > size - at) return false;
    text.assign(data + at, length);
    return true;
}

// How to write a packet the plugin takes, from its "LINK number bytes" line.
struct LinkPacket {
    uint32_t number = 0;
    std::string start;  // the bytes before the text

    bool read(const std::string& line) {
        if (line.rfind("LINK ", 0) != 0) return false;
        char* end = nullptr;
        const unsigned long given = std::strtoul(line.c_str() + 5, &end, 10);
        if (end == line.c_str() + 5 || *end != ' ' || given > 0xffff) return false;
        std::string bytes;
        for (const char* at = end + 1; *at; at += 2) {
            const auto digit = [](char c) {
                return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            };
            const int high = digit(at[0]), low = at[1] ? digit(at[1]) : -1;
            if (high < 0 || low < 0 || bytes.size() >= 64) return false;
            bytes += static_cast<char>(high * 16 + low);
        }
        number = static_cast<uint32_t>(given);
        start = std::move(bytes);
        return true;
    }

    std::string write(const std::string& lines) const {
        std::string body = start;
        size_t length = sizeof(kGameLinkMark) - 1 + lines.size();
        for (; length >= 128; length >>= 7) body += static_cast<char>((length & 127) | 128);
        body += static_cast<char>(length);
        body += kGameLinkMark;
        body += lines;
        std::string packet;
        for (const uint32_t value : {static_cast<uint32_t>(body.size()), number})
            for (int shift = 0; shift < 32; shift += 8) packet += static_cast<char>(value >> shift & 255);
        return packet + body;
    }
};

// Listens in on Hytale's connections and has the lines of the one whose server
// has the plugin. Hytale's network thread calls the first four around its own
// calls, the game's thread the rest.
class GameLink {
public:
    // Hytale's first stream carries the game; chunks, maps and voice have their own.
    static constexpr uint64_t kGameStream = 0;

    void sent(const void* connection, uint64_t stream, const uint8_t* data, int64_t size) {
        if (stream != kGameStream || size <= 0) return;
        const std::lock_guard lock(mutex_);
        lines_[connection].out.feed(data, static_cast<size_t>(size), [](const char*, size_t) {});
    }

    void received(const void* connection, uint64_t stream, const uint8_t* data, int64_t size, uint64_t now_ms) {
        if (stream != kGameStream || size <= 0) return;
        const std::lock_guard lock(mutex_);
        Line& line = lines_[connection];
        line.heard_ms = now_ms;
        line.in.feed(data, static_cast<size_t>(size), [&](const char* packet, size_t length) {
            std::string text;
            if (!read_link_text(packet, length, text)) return;
            if (LinkPacket how; how.read(text)) {
                // It's said again in every world; only another connection starts anew.
                if (linked_ != connection) outbox_.clear(), inbox_.clear(), ++count_;
                linked_ = connection;
                how_ = std::move(how);
            } else if (linked_ == connection && inbox_.size() < kMostWaiting) {
                inbox_.push_back(std::move(text));
            }
        });
    }

    // Before the connection's next bytes leave: writes what waits, if this is a
    // place for it. room() is how much the stream takes right now and
    // write(data, size) how much of it went in.
    template <typename Room, typename Write>
    void before_send(const void* connection, Room&& room, Write&& write) {
        const std::lock_guard lock(mutex_);
        if (connection != linked_ || outbox_.empty()) return;
        const auto found = lines_.find(connection);
        if (found == lines_.end() || !found->second.out.between()) return;
        const std::string packet = how_.write(outbox_);
        // All of it or nothing, since Hytale writes right after it.
        if (room() < static_cast<int64_t>(packet.size())) return;
        const int64_t went = write(reinterpret_cast<const uint8_t*>(packet.data()), packet.size());
        if (went <= 0) return;  // nothing left yet, so it goes with the next one
        outbox_.clear();
        found->second.out.feed(reinterpret_cast<const uint8_t*>(packet.data()), static_cast<size_t>(went),
                               [](const char*, size_t) {});
    }

    void closed(const void* connection) {
        const std::lock_guard lock(mutex_);
        lines_.erase(connection);
        if (linked_ == connection) linked_ = nullptr;
    }

    // The world you're in when it has the plugin on another PC, a new number for
    // each connection, or 0. One that's gone quiet has ended, even if Hytale
    // hasn't cleaned it up yet.
    int world(uint64_t now_ms) const {
        const std::lock_guard lock(mutex_);
        const auto found = lines_.find(linked_);
        return linked_ && found != lines_.end() && now_ms < found->second.heard_ms + kQuietMs ? count_ : 0;
    }

    // Takes one line, with its end. False when too much waits already.
    bool send(const std::string& line) {
        const std::lock_guard lock(mutex_);
        if (!linked_ || outbox_.size() + line.size() > kMostUnsent) return false;
        outbox_ += line;
        return true;
    }

    std::vector<std::string> take() {
        const std::lock_guard lock(mutex_);
        return std::exchange(inbox_, {});
    }

    void forget_lines() {
        const std::lock_guard lock(mutex_);
        outbox_.clear(), inbox_.clear();
    }

private:
    static constexpr uint64_t kQuietMs = 5000;
    static constexpr size_t kMostUnsent = 32 * 1024, kMostWaiting = 65536;

    struct Line {
        PacketStream in, out;
        uint64_t heard_ms = 0;
    };

    mutable std::mutex mutex_;
    std::unordered_map<const void*, Line> lines_;
    const void* linked_ = nullptr;
    int count_ = 0;
    LinkPacket how_;
    std::string outbox_;
    std::vector<std::string> inbox_;
};

}  // namespace hvr
