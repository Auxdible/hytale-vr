#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hvr {

class GameLink;

// Port the Hytale VR server plugin listens on, bound to 127.0.0.1 only.
constexpr uint16_t kPluginBridgePort = 47823;
constexpr int kPluginBridgeProtocol = 1;

// One hand's pointing ray: origin relative to the player's eye, unit direction,
// both in Hytale world axes.
struct HandRay {
    float origin[3]{};
    float direction[3]{};
};

// look is Hytale's own camera direction in the same axes as the ray. from,
// when given, is where the blade was as the swing began, and reach how far
// past the hand it goes (world units, 0 for unknown), so the plugin can trace
// what the blade passed through. fist: the hand is empty, whatever the other
// one holds (an older plugin ignores the message then).
std::string format_swing_message(int hand, const HandRay& ray, float speed, const float look[3],
                                 const HandRay* from = nullptr, float reach = 0, bool fist = false);
// Asks what the ray reaches: "AIM ox oy oz dx dy dz lx ly lz".
std::string format_aim_message(const HandRay& ray, const float look[3]);
// Asks whether your head is in a block: "HEAD ox oy oz lx ly lz", offset being
// from the player's eye in Hytale world axes. Answered "HEAD clear", "HEAD near"
// or "HEAD block"; an older plugin doesn't answer.
std::string format_head_message(const float offset[3], const float look[3]);
// Where your head and hands are, for the other players: "BODY hands" (1 left +
// 2 right) and look, then the ways ahead and out of the top of your head, then
// for the left and the right hand the palm from your head in meters, where its
// fingers point and where its thumb side faces, in Hytale world axes. Not
// answered; without it for a second your body is Hytale's again.
std::string format_body_message(int hands, const float look[3], const float numbers[24]);
// Teleporting: "ARC id ..." asks where the hand's arc lands and "JUMP id ..."
// goes there, with the ray and look as in AIM.
std::string format_teleport_message(bool jump, int id, const HandRay& ray, const float look[3]);
// Moving with your hands: "MOVE id climb hold hands" and look, the palms from
// the player's eye, the holding hand's speed and the strokes' push, in Hytale
// world axes (see MoveMessage in the plugin). Answered "MOVE id touch state
// swim"; an older plugin doesn't answer.
std::string format_move_message(int id, int climb, int hold, int hands, const float numbers[15]);
// Lets go of the held item: "THROW id ox oy oz dx dy dz power arm|point" and
// look. power 1 is as hard as Hytale throws, and pointed a tap that throws as
// Hytale would. Answered "THROWN id thrown", or why it wasn't.
std::string format_throw_message(int id, const HandRay& ray, float power, bool pointed, const float look[3]);
// Asks what your hands could use: "USE id hands" (1 left + 2 right), look, and
// the left and right palms. Answered "USE id hands" and the way to look for each.
// A step of crafting at the anvil: "look", "lay", "pick" (choice), "blow" or "stop".
std::string format_craft_message(int id, const char* step, int choice, const float look[3]);
std::string format_use_message(int id, int hands, const float look[3], const float palms[2][3]);
// A hand closing on something flying: "CATCH hand px py pz" and look. Answered
// "CATCH hand caught hand|bag <item>", or why it wasn't.
std::string format_catch_message(int hand, const float palm[3], const float look[3]);
// A moving weapon or shield, reach along the ray and width around it:
// "GUARD hand ox oy oz dx dy dz reach width mx my mz" and look. "PARRY" comes
// back when a blow met it.
std::string format_guard_message(int hand, const HandRay& ray, float reach, float width, const float motion[3],
                                 const float look[3]);
// Who draws the oars of the boat you row, the mod or Hytale: "ROW own" or
// "ROW hytale". Answered "ROW hidden" or "ROW shown": whether Hytale's are out
// of sight. "ROW splash oar sweep strength" is a blade going into the water.
std::string format_row_message(bool own);
std::string format_splash_message(int oar, float sweep, float strength);
// role names this client to the plugin.
std::string format_hello_message(const std::string& role = "hytale-vr");

// Splits complete '\n'-terminated lines off the front of buffer, leaving any
// partial line in place.
std::vector<std::string> take_lines(std::string& buffer);

// Non-blocking link from the proxy to the Hytale VR server plugin: TCP to the one on this PC,
// or, in someone else's world, through the game's own connection (see GameLink). poll()
// reconnects in the background, so callers just call it every tick and check connected().
class PluginBridge {
public:
    // Prefers game whenever its server has the plugin; it outlives the bridge. Null for only the
    // plugin on this PC. It has no default, since without it nothing works in someone else's world.
    PluginBridge(std::string role, size_t max_inbox, GameLink* game);
    ~PluginBridge();
    PluginBridge(const PluginBridge&) = delete;
    PluginBridge& operator=(const PluginBridge&) = delete;

    // Advances connection state and returns any lines the plugin sent.
    std::vector<std::string> poll(uint64_t now_ms);
    bool connected() const { return remote_ || state_ == State::Ready; }
    // Whether the plugin is on another PC, where every line shares the way with the game.
    bool remote() const { return remote_; }
    bool send_line(const std::string& line);
    void close();
    // Overrides the port; used by tests.
    void set_port(uint16_t port) { port_ = port; }

private:
    std::vector<std::string> poll_tcp(uint64_t now_ms);
    enum class State { Idle, Connecting, Ready };
    bool start_connect();

    GameLink* const game_;
    bool remote_ = false;
    int world_ = 0;  // which of the game's connections, 0 for none
    uintptr_t socket_;
    State state_ = State::Idle;
    uint64_t next_attempt_ms_ = 0;
    uint64_t connect_started_ms_ = 0;
    uint16_t port_ = kPluginBridgePort;
    bool winsock_ready_ = false;
    std::string role_;
    size_t max_inbox_;
    std::string inbox_;
};

} // namespace hvr
