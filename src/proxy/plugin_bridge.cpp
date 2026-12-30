#include <winsock2.h>
#include <ws2tcpip.h>

#include "plugin_bridge.h"

#include "core/game_link.h"

#include <cstdio>
#include <utility>

namespace hvr {
namespace {

constexpr uint64_t kReconnectDelayMs = 2000;
constexpr uint64_t kConnectTimeoutMs = 1500;

SOCKET as_socket(uintptr_t value) { return static_cast<SOCKET>(value); }

} // namespace

std::string format_swing_message(int hand, const HandRay& ray, float speed, const float look[3], const HandRay* from,
                                 float reach, bool fist) {
    char text[480]{};
    int n = std::snprintf(text, sizeof(text),
                          "SWING %d %.4f %.4f %.4f %.5f %.5f %.5f %.3f %.5f %.5f %.5f",
                          hand == 0 ? 0 : 1,
                          ray.origin[0], ray.origin[1], ray.origin[2],
                          ray.direction[0], ray.direction[1], ray.direction[2], speed,
                          look[0], look[1], look[2]);
    if (from && n > 0 && n < static_cast<int>(sizeof(text)))
        n += std::snprintf(text + n, sizeof(text) - static_cast<size_t>(n), " %.4f %.4f %.4f %.5f %.5f %.5f %.3f",
                           from->origin[0], from->origin[1], from->origin[2], from->direction[0], from->direction[1],
                           from->direction[2], reach);
    else if (fist)
        return std::string(text) + " fist\n";
    return std::string(text) + "\n";
}

std::string format_aim_message(const HandRay& ray, const float look[3]) {
    char text[320]{};
    std::snprintf(text, sizeof(text), "AIM %.4f %.4f %.4f %.5f %.5f %.5f %.5f %.5f %.5f\n", ray.origin[0],
                  ray.origin[1], ray.origin[2], ray.direction[0], ray.direction[1], ray.direction[2], look[0], look[1],
                  look[2]);
    return text;
}

std::string format_head_message(const float offset[3], const float look[3]) {
    char text[200]{};
    std::snprintf(text, sizeof(text), "HEAD %.4f %.4f %.4f %.5f %.5f %.5f\n", offset[0], offset[1], offset[2], look[0],
                  look[1], look[2]);
    return text;
}

std::string format_body_message(int hands, const float look[3], const float numbers[24]) {
    std::string line = "BODY " + std::to_string(hands);
    for (int i = 0; i < 27; ++i) {
        char text[32]{};
        std::snprintf(text, sizeof(text), " %.4f", i < 3 ? look[i] : numbers[i - 3]);
        line += text;
    }
    return line + "\n";
}

std::string format_teleport_message(bool jump, int id, const HandRay& ray, const float look[3]) {
    // The same numbers as AIM, after the word and the arc's number.
    return (jump ? "JUMP " : "ARC ") + std::to_string(id) + format_aim_message(ray, look).substr(3);
}

std::string format_move_message(int id, int climb, int hold, int hands, const float numbers[15]) {
    std::string line = "MOVE " + std::to_string(id) + " " + std::to_string(climb) + " " + std::to_string(hold) + " " +
                       std::to_string(hands);
    for (int i = 0; i < 15; ++i) {
        char text[32]{};
        std::snprintf(text, sizeof(text), " %.4f", numbers[i]);
        line += text;
    }
    return line + "\n";
}

std::string format_throw_message(int id, const HandRay& ray, float power, bool pointed, const float look[3]) {
    char text[320]{};
    std::snprintf(text, sizeof(text), "THROW %d %.4f %.4f %.4f %.5f %.5f %.5f %.3f %s %.5f %.5f %.5f\n", id, ray.origin[0],
                  ray.origin[1], ray.origin[2], ray.direction[0], ray.direction[1], ray.direction[2], power,
                  pointed ? "point" : "arm", look[0], look[1], look[2]);
    return text;
}

std::string format_craft_message(int id, const char* step, int choice, const float look[3]) {
    char text[140]{};
    std::snprintf(text, sizeof(text), "CRAFT %d %s %d %.5f %.5f %.5f\n", id, step, choice, look[0], look[1], look[2]);
    return text;
}

std::string format_row_message(bool own) { return own ? "ROW own\n" : "ROW hytale\n"; }

std::string format_splash_message(int oar, float sweep, float strength) {
    char text[80]{};
    std::snprintf(text, sizeof(text), "ROW splash %d %.4f %.2f\n", oar, sweep, strength);
    return text;
}

std::string format_use_message(int id, int hands, const float look[3], const float palms[2][3]) {
    char text[240]{};
    std::snprintf(text, sizeof(text), "USE %d %d %.5f %.5f %.5f %.4f %.4f %.4f %.4f %.4f %.4f\n", id, hands, look[0],
                  look[1], look[2], palms[0][0], palms[0][1], palms[0][2], palms[1][0], palms[1][1], palms[1][2]);
    return text;
}

std::string format_catch_message(int hand, const float palm[3], const float look[3]) {
    char text[200]{};
    std::snprintf(text, sizeof(text), "CATCH %d %.4f %.4f %.4f %.5f %.5f %.5f\n", hand, palm[0], palm[1], palm[2],
                  look[0], look[1], look[2]);
    return text;
}

std::string format_guard_message(int hand, const HandRay& ray, float reach, float width, const float motion[3],
                                 const float look[3]) {
    char text[400]{};
    std::snprintf(text, sizeof(text),
                  "GUARD %d %.4f %.4f %.4f %.5f %.5f %.5f %.3f %.3f %.3f %.3f %.3f %.5f %.5f %.5f\n", hand,
                  ray.origin[0], ray.origin[1], ray.origin[2], ray.direction[0], ray.direction[1], ray.direction[2],
                  reach, width, motion[0], motion[1], motion[2], look[0], look[1], look[2]);
    return text;
}

std::string format_hello_message(const std::string& role) {
    return "HELLO " + role + " " + std::to_string(kPluginBridgeProtocol) + "\n";
}

std::vector<std::string> take_lines(std::string& buffer) {
    std::vector<std::string> lines;
    size_t start = 0;
    for (;;) {
        const size_t end = buffer.find('\n', start);
        if (end == std::string::npos) break;
        std::string line = buffer.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) lines.push_back(std::move(line));
        start = end + 1;
    }
    buffer.erase(0, start);
    return lines;
}

PluginBridge::PluginBridge(std::string role, size_t max_inbox, GameLink* game)
    : game_(game), socket_(static_cast<uintptr_t>(INVALID_SOCKET)), role_(std::move(role)), max_inbox_(max_inbox) {
    WSADATA data{};
    winsock_ready_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
}

PluginBridge::~PluginBridge() {
    close();
    if (winsock_ready_) WSACleanup();
}

void PluginBridge::close() {
    if (as_socket(socket_) != INVALID_SOCKET) {
        closesocket(as_socket(socket_));
        socket_ = static_cast<uintptr_t>(INVALID_SOCKET);
    }
    state_ = State::Idle;
    inbox_.clear();
}

bool PluginBridge::start_connect() {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;
    u_long non_blocking = 1;
    ioctlsocket(s, FIONBIO, &non_blocking);
    BOOL no_delay = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&no_delay),
               sizeof(no_delay));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(kPluginBridgePort);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const int result = connect(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
    if (result == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK) {
        closesocket(s);
        return false;
    }
    socket_ = static_cast<uintptr_t>(s);
    state_ = State::Connecting;
    return true;
}

bool PluginBridge::send_line(const std::string& line) {
    if (remote_) return game_->send(line);
    if (state_ != State::Ready) return false;
    // Messages are tiny, so a short send means the link is unhealthy: drop it
    // and let poll() reconnect rather than queueing stale swings.
    const int sent = send(as_socket(socket_), line.data(), static_cast<int>(line.size()), 0);
    if (sent != static_cast<int>(line.size())) {
        close();
        return false;
    }
    return true;
}

std::vector<std::string> PluginBridge::poll(uint64_t now_ms) {
    const int world = game_ ? game_->world(now_ms) : 0;
    if (world != world_) {
        // Another plugin: be without one for a moment, so nothing is kept from the last.
        world_ = world;
        const bool had = connected();
        close();
        remote_ = false;
        if (had) return {};
    }
    if (world_ == 0) return poll_tcp(now_ms);
    if (!remote_) {
        game_->forget_lines();
        remote_ = game_->send(format_hello_message(role_));
        return {};
    }
    std::vector<std::string> lines;
    for (std::string& text : game_->take()) {
        text += '\n';
        for (std::string& line : take_lines(text)) lines.push_back(std::move(line));
    }
    return lines;
}

std::vector<std::string> PluginBridge::poll_tcp(uint64_t now_ms) {
    if (!winsock_ready_) return {};
    if (state_ == State::Idle) {
        if (now_ms < next_attempt_ms_) return {};
        next_attempt_ms_ = now_ms + kReconnectDelayMs;
        connect_started_ms_ = now_ms;
        if (!start_connect()) return {};
    }
    if (state_ == State::Connecting) {
        fd_set writable;
        fd_set failed;
        FD_ZERO(&writable);
        FD_ZERO(&failed);
        FD_SET(as_socket(socket_), &writable);
        FD_SET(as_socket(socket_), &failed);
        timeval no_wait{};
        const int ready = select(0, nullptr, &writable, &failed, &no_wait);
        if (ready > 0 && FD_ISSET(as_socket(socket_), &failed)) {
            close();
            return {};
        }
        if (ready > 0 && FD_ISSET(as_socket(socket_), &writable)) {
            state_ = State::Ready;
            if (!send_line(format_hello_message(role_))) return {};
        } else if (now_ms - connect_started_ms_ > kConnectTimeoutMs) {
            close();
            return {};
        } else {
            return {};
        }
    }

    std::vector<std::string> lines;
    char buffer[16384];
    for (;;) {
        const int received = recv(as_socket(socket_), buffer, sizeof(buffer), 0);
        if (received > 0) {
            inbox_.append(buffer, static_cast<size_t>(received));
            // A lot can come at once; only one line that never ends is too much.
            for (std::string& line : take_lines(inbox_)) lines.push_back(std::move(line));
            if (inbox_.size() > max_inbox_) {
                close();
                return {};
            }
            continue;
        }
        if (received == 0 || WSAGetLastError() != WSAEWOULDBLOCK) {
            close();
            return {};
        }
        break;
    }
    return lines;
}

} // namespace hvr
