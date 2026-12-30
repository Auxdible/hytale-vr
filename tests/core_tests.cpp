// Tests for the platform-free parts of the VR runtime.
#include "../src/core/action_aim.h"
#include "../src/core/ammo_label.h"
#include "../src/core/call_guard.h"
#include "../src/core/draw_batch.h"
#include "../src/core/comfort.h"
#include "../src/core/wall_fade.h"
#include "../src/core/wrist.h"
#include "../src/core/controls.h"
#include "../src/core/damage_buzz.h"
#include "../src/core/held_map.h"
#include "../src/core/map_controls.h"
#include "../src/core/held_moves.h"
#include "../src/core/game_link.h"
#include "../src/core/gaze_cull.h"
#include "../src/core/glyphs.h"
#include "../src/core/guard_pose.h"
#include "../src/core/body_gear.h"
#include "../src/core/backpack.h"
#include "../src/core/body_grab.h"
#include "../src/core/anvil.h"
#include "../src/core/anvil_panel.h"
#include "../src/core/hands_on.h"
#include "../src/core/hotbar.h"
#include "../src/core/hotbar_view.h"
#include "../src/core/offhand.h"
#include "../src/core/radial.h"
#include "../src/core/first_steps.h"
#include "../src/core/hytale_keys.h"
#include "../src/core/talk_button.h"
#include "../src/core/release.h"
#include "../src/core/rowing.h"
#include "../src/core/oar_mesh.h"
#include "../src/core/held_item.h"
#include "../src/core/hytale_settings.h"
#include "../src/core/bow_draw.h"
#include "../src/core/throw_arm.h"
#include "../src/core/crossbow_string.h"
#include "../src/core/item_fixes.h"
#include "../src/core/two_hands.h"
#include "../src/core/swing_trail.h"
#include "../src/core/trigger_attack.h"
#include "../src/core/item_shape.h"
#include "../src/core/light_fix.h"
#include "../src/core/interactions.h"
#include "../src/core/settings.h"
#include "../src/core/room_walk.h"
#include "../src/core/stereo_math.h"
#include "../src/core/ui_skin.h"
#include "../src/core/text_entry.h"
#include "../src/core/teleport.h"
#include "../src/core/fists.h"
#include "../src/core/hand_moves.h"
#include "../src/core/glider.h"
#include "../src/core/view_cover.h"
#include "../src/core/vrmath.h"
#include "../src/core/window_fit.h"
#include "../src/core/world_ui.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>

#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#define TEST_CALL_GUARD
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef near
#undef far
#endif

namespace {

int g_failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    }
}

bool near(float a, float b, float tolerance = 1e-3f) { return std::fabs(a - b) <= tolerance; }

void test_screen_placement_and_hits() {
    using namespace hvr;
    const Screen s = place_screen({0, 1.7f, 0}, {0, -0.3f, -1}, 2.0f, 3.2f, 16.0f / 9.0f, 0.0f);
    check(near(s.center.x, 0) && near(s.center.y, 1.7f) && near(s.center.z, -2.0f), "screen ahead at eye height");
    check(near(s.height, 1.8f), "screen height follows aspect");

    ScreenHit center = hit_screen(s, {0, 1.7f, 0}, {0, 0, -1});
    check(center.hit && near(center.u, 0.5f) && near(center.v, 0.5f) && near(center.distance, 2.0f), "center hit");

    ScreenHit top_right = hit_screen(s, {1.5f, 1.7f + 0.85f, 0}, {0, 0, -1});
    check(top_right.hit && top_right.u > 0.95f && top_right.v < 0.05f, "top right hit is u=1 v=0");

    check(!hit_screen(s, {0, 1.7f, 0}, {0, 0, 1}).hit, "ray pointing away misses");
    check(!hit_screen(s, {5, 1.7f, 0}, {0, 0, -1}).hit, "ray beside the screen misses");

    // Turned to face +X: the screen sits at +X and its right edge is toward +Z.
    const Screen turned = place_screen({0, 1.7f, 0}, {1, 0, 0}, 2.0f, 3.2f, 16.0f / 9.0f, 0.0f);
    check(near(turned.center.x, 2.0f) && near(turned.center.z, 0), "turned screen placed along +X");
    ScreenHit right = hit_screen(turned, {0, 1.7f, 1.0f}, {1, 0, 0});
    check(right.hit && right.u > 0.5f, "turned screen keeps right on the user's right");
}

// A packet as Hytale's connection carries it.
std::string game_packet(uint32_t number, const std::string& body) {
    std::string packet;
    for (const uint32_t value : {static_cast<uint32_t>(body.size()), number})
        for (int shift = 0; shift < 32; shift += 8) packet += static_cast<char>(value >> shift & 255);
    return packet + body;
}

// The plugin's line, inside the animation it sends.
std::string plugin_packet(const std::string& line) {
    std::string body(14, '\1');
    body += static_cast<char>(sizeof(hvr::kGameLinkMark) - 1);
    body += hvr::kGameLinkMark;
    size_t length = line.size();
    for (; length >= 128; length >>= 7) body += static_cast<char>((length & 127) | 128);
    return game_packet(162, body + static_cast<char>(length) + line);
}

void test_game_link() {
    using namespace hvr;
    const auto bytes = [](const std::string& text) { return reinterpret_cast<const uint8_t*>(text.data()); };
    GameLink link;
    const int one = 0, two = 0;
    const void *here = &one, *there = &two;
    int64_t room = 1 << 20;
    std::string wire;
    const auto send = [&](const void* connection) {
        link.before_send(connection, [&] { return room; }, [&](const uint8_t* data, size_t size) {
            wire.append(reinterpret_cast<const char*>(data), size);
            return static_cast<int64_t>(size);
        });
    };
    const auto hear = [&](const void* connection, const std::string& text, uint64_t now, size_t piece) {
        for (size_t at = 0; at < text.size(); at += piece)
            link.received(connection, 0, bytes(text) + at, static_cast<int64_t>(std::min(piece, text.size() - at)), now);
    };

    check(!link.send("HELLO\n"), "nothing goes to a server that didn't ask");
    hear(here, game_packet(9, std::string(5000, 'x')) + game_packet(3, "") + plugin_packet("AIM none none"), 100, 7);
    check(link.world(100) == 0 && link.take().empty(), "no link before LINK");
    hear(here, plugin_packet("LINK 219 0101") + plugin_packet("HELLO " + std::string(900, 'h')), 100, 3);
    const int first = link.world(100);
    check(first != 0, "linked");
    const auto lines = link.take();
    check(lines.size() == 1 && lines[0] == "HELLO " + std::string(900, 'h'), "a line in pieces, with a long length");

    // Ours wait until Hytale's packet is whole, and until they fit.
    const std::string own = game_packet(108, std::string(40, 'o'));
    link.sent(here, 0, bytes(own), 20);
    check(link.send("A\n") && link.send("B\n"), "takes lines");
    send(here);
    check(wire.empty(), "not inside a packet of Hytale's");
    link.sent(here, 0, bytes(own) + 20, static_cast<int64_t>(own.size()) - 20);
    room = 10;
    send(here);
    check(wire.empty(), "not half a packet");
    room = 1 << 20;
    send(there);
    check(wire.empty(), "not to another connection");
    link.before_send(here, [&] { return room; }, [](const uint8_t*, size_t) { return int64_t{-1}; });
    send(here);
    check(wire == game_packet(219, std::string("\1\1\15") + "HytaleVR>A\nB\n"), "both lines in one packet, after a write that failed");
    send(here);
    check(wire.size() == 8 + 2 + 1 + 13, "once");

    hear(here, plugin_packet("LINK 219 0101"), 200, 1000);
    check(link.world(200) == first, "the same server says it again in the next world");
    link.received(here, 4, bytes(own), 5, 300);
    check(link.world(200 + 5000) == 0, "a connection gone quiet has ended");
    hear(there, plugin_packet("LINK 220 "), 6000, 1000);
    check(link.world(6000) != 0 && link.world(6000) != first, "another server is another world");
    link.closed(there);
    check(link.world(6000) == 0 && !link.send("C\n"), "over when the connection is");

    PacketStream broken;
    broken.feed(bytes(std::string(8, '\xff')), 8, [](const char*, size_t) {});
    check(!broken.between(), "leaves alone what isn't packets");
    LinkPacket packet;
    check(!packet.read("LINK 219 01x1") && !packet.read("LINK 219 011") && !packet.read("LINK  01") &&
              !packet.read("LINK 99999 01") && !packet.read("AIM 1 01"),
          "refuses a LINK it can't read");
    std::string text;
    check(!read_link_text("HytaleVR>\x20short", 15, text), "refuses a text that isn't all there");
}

void test_held_map() {
    using namespace hvr;
    const Vec3 palm{0, -0.025f, 0.07f};
    const Vec3 eye{0, 1.6f, 0};
    for (const bool left : {true, false}) {
        const float side = left ? -1.0f : 1.0f;
        const Mat4 hand = translation({side * 0.25f, 1.25f, -0.4f});
        const Screen map = held_map(hand, palm, left, 0.6f, 16.0f / 9.0f);
        const Mat4 to_map = inverse_rigid(map.frame());
        check(near(map.height, 0.3375f), "a held map keeps the screen's shape");
        check(transform_point(to_map, eye).z > 0.2f, "a held map faces you");
        const Vec3 fist = transform_point(to_map, transform_point(hand, palm));
        check(near(fist.x, side * 0.27f) && near(fist.y, -0.13875f) && near(fist.z, 0), "the fist holds its lower corner");
        // The other hand points at its middle, and at its top right.
        const Vec3 other{-side * 0.3f, 1.3f, -0.1f};
        const auto point_at = [&](Vec3 local) {
            return hit_screen(map, other, normalize(transform_point(map.frame(), local) - other));
        };
        const ScreenHit middle = point_at({0, 0, 0});
        check(middle.hit && near(middle.u, 0.5f) && near(middle.v, 0.5f), "the laser hits the middle of a held map");
        const ScreenHit corner = point_at({0.27f, 0.15f, 0});
        check(corner.hit && corner.u > 0.9f && corner.v < 0.1f, "and its top right");
        const Vec3 behind = transform_point(map.frame(), {0, 0, -1});
        check(!hit_screen(map, behind, normalize(map.center - behind)).hit, "not from behind the paper");
    }
    MapWatch watch;
    check(!watch.step(true, false), "another full screen isn't the map");
    watch = {};
    check(!watch.step(false, true) && watch.step(true, true), "the map opens with its squares");
    for (int i = 0; i < 100; ++i) watch.step(true, false);
    check(watch.open, "and stays open when they aren't drawn again");
    check(!watch.step(false, false) && !watch.step(true, false), "then the inventory isn't the map");
}

// Hytale's side of the map: the left button drags it, the wheel zooms it.
struct FakeMap {
    float x = 0, y = 0;  // how far it was dragged, in views
    int zoom = 0, presses = 0, right_clicks = 0, middle_clicks = 0;
    bool mixed = false;  // the wheel turned with the button held
    float u = 0.5f, v = 0.5f;
    bool left = false, right = false, middle = false;

    void take(const hvr::MapControls::Out& out, float laser_u, float laser_v) {
        const float nu = out.cursor ? out.u : laser_u, nv = out.cursor ? out.v : laser_v;
        if (left && out.left) x += nu - u, y += nv - v;
        presses += out.left && !left;
        right_clicks += out.right && !right;
        middle_clicks += out.middle && !middle;
        mixed |= out.left && out.wheel;
        zoom += out.wheel;
        u = nu, v = nv;
        left = out.left, right = out.right, middle = out.middle;
    }
};

void test_map_controls() {
    using namespace hvr;
    const float dt = 1.0f / 72;
    using In = MapControls::In;
    {
        MapControls c;
        FakeMap map;
        In in;
        in.hovering = in.main_trigger = true;
        for (int i = 0; i <= 20; ++i) map.take(c.step(in, dt), 0.3f + 0.01f * static_cast<float>(i), 0.5f);
        check(near(map.x, 0.2f) && map.presses == 1, "the trigger drags the map with the laser");
        in.zoom = -1;
        for (int i = 0; i < 72; ++i) map.take(c.step(in, dt), 0.5f, 0.5f);
        check(map.zoom <= -8 && !map.mixed && !map.left, "and it zooms with the trigger held");
        in.zoom = 0;
        for (int i = 0; i < 30; ++i) map.take(c.step(in, dt), 0.5f, 0.5f);
        check(map.left && map.presses == 2, "then holds on again");
    }
    {
        MapControls c;
        FakeMap map;
        In in;
        in.hovering = in.main_trigger = true;
        in.hands_apart = 0.4f;
        map.take(c.step(in, dt), 0.5f, 0.5f);
        in.other_trigger = true;
        for (int i = 0; i < 40; ++i) in.hands_apart -= 0.005f, map.take(c.step(in, dt), 0.5f, 0.5f);
        check(map.zoom <= -3 && !map.mixed, "hands together zoom out");
        for (int i = 0; i < 40; ++i) in.hands_apart += 0.005f, map.take(c.step(in, dt), 0.5f, 0.5f);
        check(std::abs(map.zoom) <= 1, "and apart back in");
        in.main_trigger = false;
        for (int i = 0; i < 20; ++i) map.take(c.step(in, dt), 0.5f, 0.5f);
        in.other_trigger = false;
        for (int i = 0; i < 20; ++i) map.take(c.step(in, dt), 0.5f, 0.5f);
        check(!map.right_clicks, "which opens no menu");
        in.other_trigger = true;
        map.take(c.step(in, dt), 0.5f, 0.5f);
        check(!map.right, "the other trigger alone waits");
        in.other_trigger = false;
        for (int i = 0; i < 20; ++i) map.take(c.step(in, dt), 0.5f, 0.5f);
        check(map.right_clicks == 1, "and clicks as it's let go");
        in.marker = true;
        map.take(c.step(in, dt), 0.5f, 0.5f);
        in.marker = false;
        for (int i = 0; i < 20; ++i) map.take(c.step(in, dt), 0.5f, 0.5f);
        check(map.middle_clicks == 1, "a marker is one middle click");
    }
    {
        MapControls c;
        FakeMap map;
        In in;
        in.move_x = 1;  // the laser is off the map
        for (int i = 0; i < 144; ++i) map.take(c.step(in, dt), 0.9f, 0.9f);
        check(map.x < -1.0f && near(map.y, 0) && map.presses >= 2, "stick right shows what's to the right");
        in.zoom = 1;
        for (int i = 0; i < 72; ++i) map.take(c.step(in, dt), 0.9f, 0.9f);
        check(map.zoom >= 8 && !map.mixed && near(map.u, 0.5f), "zooming off the map does so around its middle");
        in = {};
        for (int i = 0; i < 30; ++i) map.take(c.step(in, dt), 0.9f, 0.9f);
        check(!map.left, "nothing stays held");
    }
    for (const bool upside_down : {false, true}) {
        MapControls c;
        FakeMap map;
        In in;
        bool done = false, lost = false;
        in.offset_known = true;
        for (int i = 0; i < 72 * 6 && !done; ++i) {
            in.center = i == 0;
            in.right = 1.3f - map.x;
            in.down = upside_down ? 0.4f + map.y : -0.4f - map.y;
            const MapControls::Out out = c.step(in, dt);
            map.take(out, 0.9f, 0.9f);
            done = out.centered;
            lost |= out.lost;
        }
        check(done && !lost && std::fabs(map.x - 1.3f) < 0.03f && std::fabs(map.y + 0.4f) < 0.03f,
              upside_down ? "also from an upside-down picture" : "you come to the middle");
    }
    {
        MapControls c;
        FakeMap map;
        In in;
        in.offset_known = in.center = true;
        in.right = 0.5f;
        bool lost = false;
        for (int i = 0; i < 300; ++i) {
            const MapControls::Out out = c.step(in, dt);
            map.take(out, 0.9f, 0.9f);
            in.center = false;
            lost |= out.lost;
        }
        check(lost && !c.centering() && map.presses <= 3 && !map.left, "a map that won't move is left alone");
    }
    // 4 chunks to a view, looking at chunk (10, 20).
    Mat4 view = scale({0.5f, -0.5f, 1}) * translation({-10, -20, 0});
    float right, down;
    map_offset(view, 11, 20, right, down);
    check(near(right, -0.25f) && near(down, 0), "a spot to the right comes in by dragging left");
    map_offset(view, 10, 22, right, down);
    check(near(right, 0) && near(down, -0.5f), "and one below by dragging up");
    const AmmoPicture hints = draw_map_hints({"A: FIND ME", "ZOOM"});
    check(hints.width > 0 && hints.rgba.size() == static_cast<size_t>(hints.width * hints.height * 4), "hints are drawn");
    for (char c = 'A'; c <= 'Z'; ++c) check(glyph(c) != nullptr, "every letter can be written");
}

void test_hand_hotbar() {
    using namespace hvr;
    using B = HotbarBoard;
    Stacks stacks;
    check(parse_stacks("STACKS 12 -1||1 80|||||||3 -1", stacks) && stacks.count[0] == 12 && stacks.count[1] == 0 && stacks.wear[2] == 80 &&
              stacks.count[kOffhandSlot] == 3,
          "the plugin counts what's in the hotbar");
    check(!parse_stacks("HOTBAR 0 a", stacks) && parse_stacks("STACKS x|5", stacks) && stacks == Stacks{}, "and nothing else does");
    bool own = true;
    for (int slot = 0; slot <= kOffhandSlot; ++slot) own = own && B::slot_at(B::middle(slot).x / B::kWide + 0.5f) == slot;
    check(own, "a finger at a slot's middle is at that slot");
    check(B::slot_at((B::kFirst - 16) / B::kWide) == -1 && B::slot_at(-0.01f) == -1 && B::slot_at(1.01f) == -1 && B::slot_at(1) == 8,
          "not at the divider or past the ends");
    HotbarFace face;
    face.active = 8, face.name = "Thorium Longsword of the Outlander", face.stacks = {{12}, {-1, 10}}, face.unseen[3] = "Strange Thing From A Mod";
    const AmmoPicture back = draw_hotbar_board(true), front = draw_hotbar_face(face);
    check(back.width == front.width && back.height == front.height && !back.rgba.empty(), "what's behind the items and in front of them lines up");
    face.name.clear();
    check(draw_hotbar_face(face).rgba != front.rgba, "the name goes over it");
}

void test_ui_skin() {
    using namespace hvr;
    check(ui::text_width("Oak Log", ui::Font::Body, 20) > ui::text_width("Oak", ui::Font::Body, 20) &&
              near(ui::text_width("Oak", ui::Font::Body, 40), 2 * ui::text_width("Oak", ui::Font::Body, 20), 0.5f),
          "text is as wide as it is long and big, without Hytale's fonts too");
    ui::Canvas canvas(20, 10, 2);
    canvas.fill(0, 0, 10, 10, {200, 100, 50, 255});
    check(!canvas.patch("Common/Buttons/Secondary", 0, 0, 20, 10, 5, 5), "without Hytale's picture you're told so");
    const auto pixels = canvas.tile();
    check(canvas.pixels_wide() == 40 && canvas.pixels_high() == 20 && pixels.size() == 40u * 20u * 4u, "two pixels to a unit");
    check(pixels[(10 * 40 + 5) * 4] == 200 && pixels[(10 * 40 + 5) * 4 + 3] == 255 && pixels[(10 * 40 + 30) * 4 + 3] == 0,
          "and only what's filled is");
    check(draw_sign("CLOSE", SignLook::Plain, "B").width > draw_sign("CLOSE", SignLook::Plain).width, "a sign has room for its button");
}

void test_rigid_inverse() {
    using namespace hvr;
    const Mat4 pose = translation({1, 2, 3}) * rotation_y(0.7f);
    const Mat4 identity = inverse_rigid(pose) * pose;
    bool ok = true;
    for (int i = 0; i < 16; ++i) ok = ok && near(identity.m[i], (i % 5 == 0) ? 1.0f : 0.0f);
    check(ok, "rigid inverse undoes the pose");
}

void test_stick() {
    using namespace hvr;
    {
        // You look 90 degrees left of where Hytale's camera faces and push forward:
        // that's Hytale's left.
        float x = 0, y = 0;
        rotate_stick(0, 1, 1.5707963f, x, y);
        check(near(x, -1) && near(y, 0), "stick forward turns into the camera's left");
    }
    {
        std::string json = "{\"Gameplay\": {\"ViewBobbingEffect\": true, \"ViewBobbingIntensity\":0.75,\n"
                           "\"CameraShakeEffect\" : false, \"FirstPersonCameraShakeIntensity\": 1}, \"Other\": true}";
        const std::vector<std::string> changed = tune_hytale_settings(json);
        check(changed.size() == 3, "three comfort settings changed");
        check(json == "{\"Gameplay\": {\"ViewBobbingEffect\": false, \"ViewBobbingIntensity\":0,\n"
                      "\"CameraShakeEffect\" : false, \"FirstPersonCameraShakeIntensity\": 0}, \"Other\": true}",
              "comfort settings rewritten in place");
        check(tune_hytale_settings(json).empty(), "already tuned settings stay as they are");
        std::string swap = "{\"EnableUtilityQuickSwap\": false}";
        check(tune_hytale_settings(swap).size() == 1 && swap == "{\"EnableUtilityQuickSwap\": true}",
              "the off hand's quick swap is turned on");
        std::string fov = "{\"FieldOfView\": 70, \"SprintFovEffect\": true, \"SprintFieldOfView\": 80, \"fov\": 1.2}";
        check(tune_hytale_settings(fov, true).size() == 2, "field of view and sprint zoom changed");
        check(fov == "{\"FieldOfView\": 120, \"SprintFovEffect\": false, \"SprintFieldOfView\": 80, \"fov\": 1.2}",
              "field of view raised, radians and sprint left alone");
    }
    {
        std::string shader =
            "#version 410 core\nuniform isampler3D uLightGridTexture;\n"
            "void fetchClusterData(vec2 screenUV, float depthVS, isampler3D lightGridTexture, float r, out int i)\n{\n"
            "    i = 0;\n}\n"
            "vec3 computeClusteredLighting(vec3 positionVS, int n, int i, float t)\n{\n    return positionVS;\n}\n";
        check(add_light_fix(shader), "light cluster shader rewritten");
        check(shader.find("uniform mat4 hvrCameraProjection;\nvoid fetchClusterData") != std::string::npos &&
                  shader.find("{\n    if (hvrLightFix > 0.5) {") != std::string::npos &&
                  shader.find("{\n    if (hvrLightFix > 0.5) positionVS") != std::string::npos,
              "light fix goes into both functions");
        check(!add_light_fix(shader), "light fix only once");
        std::string plain = "#version 410 core\nvoid main() {}\n";
        std::string deferred =
            "in vec3 fragFrustumRay;\nvoid main()\n{\n    vec3 positionFromCameraWS = fragFrustumRay * depth;\n}\n";
        check(add_position_fix(deferred) &&
                  deferred == "uniform vec3 hvrEyePosition;\nin vec3 fragFrustumRay;\nvoid main()\n{\n"
                              "    vec3 positionFromCameraWS = fragFrustumRay * depth + hvrEyePosition;\n}\n",
              "world position starts at the eye");
        check(!add_position_fix(deferred), "position fix only once");
        std::string view_space = "in vec3 fragFrustumRay;\nvec3 positionFromCameraVS = fragFrustumRay * depth;\n";
        check(!add_position_fix(view_space), "view-space positions left alone");
        std::string water = "mat4 InvViewMatrix;\nfragPositionVS = mat3(ViewMatrix) * positionWS.xyz;\n"
                            "const vec3 vCameraPositionWS = vec3(0.0);\n";
        check(add_water_fix(water) &&
                  water == "mat4 InvViewMatrix;\nfragPositionVS = (ViewMatrix * vec4(positionWS.xyz, 1.0)).xyz;\n"
                           "vec3 vCameraPositionWS = InvViewMatrix[3].xyz;\n",
              "water seen from the eye");
        check(!add_water_fix(water), "water fix only once");
        std::string icon = "#define USE_SCENE_DATA_OVERRIDE 1\nmat4 InvViewMatrix;\n"
                           "vec3 cameraToFragment = normalize(fragPositionWS);\n";
        check(!add_water_fix(icon), "icon shaders have no scene matrices to use");
        std::string faces = "mat4 InvViewMatrix;\nprocessBackfaceCulling(positionWS.xyz, fragNormalWS)";
        check(add_face_fix(faces) && faces.find("(positionWS.xyz - InvViewMatrix[3].xyz, fragNormalWS)") != std::string::npos,
              "faces dropped by where the eye is");
        check(!add_face_fix(faces) && !add_face_fix(icon), "face fix only once, and not for icons");
        std::string culling = "uniform sampler2D uHiZBuffer;\nboundingRect[0].x = clamp(boundingRect[0].x, 0, 1);\n"
                              "maxDepth = max(depth, maxDepth);\n";
        check(add_culling_fix(culling) &&
                  culling == "uniform vec3 hvrCull;\nuniform sampler2D uHiZBuffer;\n"
                             "boundingRect[0] -= hvrCull.xy;\n    boundingRect[1] += hvrCull.xy;\n    "
                             "boundingRect[0].x = clamp(boundingRect[0].x, 0, 1);\n"
                             "maxDepth = max(depth < hvrCull.z ? max(1.0, hvrCull.z) : depth, maxDepth);\n",
              "hidden things tested for both eyes");
        check(!add_culling_fix(culling), "culling fix only once");
        std::string trail = "void beginFXVertex(out int config)\n{\n}\np = vertTopLeftPosition;\n"
                            "mat4 viewMatrix = isFirstPerson == 1 ? FirstPersonViewMatrix : ViewMatrix;\n";
        std::string sparks = "void beginFXVertex(out int config)\n{\n}\n"
                             "mat4 viewMatrix = isFirstPerson == 1 ? FirstPersonViewMatrix : ViewMatrix;\n"
                             "positionVS.xyz += offsetVS;\n";
        check(add_held_effects_fix(trail) && add_held_effects_fix(sparks) &&
                  trail.rfind("uniform mat4 hvrOtherHand;\nuniform vec4 hvrHeldAt[2];\nvoid beginFXVertex", 0) == 0 &&
                  trail.find("(hvrOther ? hvrOtherHand : FirstPersonViewMatrix)") != std::string::npos &&
                  trail.find("vertBottomRightPosition") != std::string::npos &&
                  sparks.find("vertBottomRightPosition") == std::string::npos &&
                  sparks.find("offsetVS * length(viewMatrix[0].xyz)") != std::string::npos,
              "each hand's item has its own effects");
        check(!add_held_effects_fix(trail) && !add_held_effects_fix(sparks), "held effects fix only once");
        std::string ripple = "uniform float uDistortionAmplitude;\ncos(texCoords.x * uDistortionFrequency)\n"
                             "sin(texCoords.y * uDistortionFrequency)\n";
        check(add_ripple_fix(ripple) && ripple.find("(texCoords.x + hvrViewCenter.x)") != std::string::npos,
              "underwater ripple follows straight ahead");
        check(!add_ripple_fix(ripple), "ripple fix only once");
        std::string occlusion = "( 1.0f - uProjectionMatrix[0][2])( 1.0f + uProjectionMatrix[1][2])";
        check(add_occlusion_fix(occlusion) &&
                  occlusion == "( 1.0f - uProjectionMatrix[2][0])( 1.0f - uProjectionMatrix[2][1])",
              "contact shadows know the view is off center");
        check(!add_occlusion_fix(occlusion), "occlusion fix only once");
        // The same pixel placed both ways contact shadows place it, for an off-center
        // eye: along its ray, and by the numbers that shader works out. GLSL's m[2][0] is at(0, 2).
        const Mat4 eye = projection_from_tangents(-1.04f, 0.87f, -1.02f, 0.95f, 0.1f, 1024.0f);
        for (const float u : {0.0f, 0.3f, 1.0f}) {
            for (const float v : {0.0f, 0.6f, 1.0f}) {
                const Vec3 ray = view_corner(eye, u * 2 - 1, v * 2 - 1, 12.0f);
                const float x = (u * -2.0f / eye.at(0, 0) + (1.0f - eye.at(0, 2)) / eye.at(0, 0)) * -12.0f;
                const float y = (v * -2.0f / eye.at(1, 1) + (1.0f - eye.at(1, 2)) / eye.at(1, 1)) * -12.0f;
                check(near(x, ray.x, 1e-3f) && near(y, ray.y, 1e-3f), "contact shadows sample where the pixel is");
            }
        }
        std::string corners = "uniform sampler2D uSSAOCacheTexture;\n    outColor.r = ao;\n";
        check(add_corner_switch(corners) &&
                  corners == "uniform float hvrFlatCorners;\nuniform sampler2D uSSAOCacheTexture;\n    outColor.r = max(ao, hvrFlatCorners);\n",
              "corner shading can be left out");
        check(!add_corner_switch(corners), "corner switch only once");
        std::string shadows =
            "#define USE_SINGLE_SAMPLE 1\nvec2 ComputeNoiseFactor()\n    noiseFactor *= noiseScale;\n"
            "    shadow += texture( uShadowMap, uvw + vec3(noiseFactor, EPSILON));\n";
        check(add_shading_samples(shadows) && shadows.find("uniform float hvrCrisp;\nuniform float hvrSmooth;\nvec2 ComputeNoiseFactor()") != std::string::npos &&
                  shadows.find("hvrSmooth > 0.5 ? 8.0 : 1.0") != std::string::npos &&
                  shadows.find("vec3(noiseFactor, EPSILON)") == std::string::npos,
              "shadow edges look at more spots");
        check(!add_shading_samples(shadows), "more spots only once");
        std::string spots =
            "#define SAMPLES_COUNT 6\n#define SAMPLES_COUNT 8\nuniform sampler2D uSSAOCacheTexture;\nconst int numSamples = SAMPLES_COUNT;\nVogelDiskOffset(tapIndex, uSamplesData, TWO_PI * noise, ssR);\n";
        check(add_shading_samples(spots) && spots.find("#define SAMPLES_COUNT 32\n#define SAMPLES_COUNT 8\n") == 0 &&
                  spots.find("hvrSmooth > 0.5 ? SAMPLES_COUNT : 6") != std::string::npos,
              "corners look at more spots");
        check(!add_shading_samples(spots), "more corner spots only once");
        check(!add_shading_samples(plain), "no more spots in other shaders");
        check(!add_water_fix(plain) && !add_ripple_fix(plain) && !add_occlusion_fix(plain), "no water in other shaders");
        // Far terrain is hidden by last frame's depth, which is the left eye's.
        const Mat4 camera_before = inverse_rigid(rotation_y(0.4f) * rotation_x(-0.2f));
        const Mat4 camera_now = inverse_rigid(rotation_y(0.45f) * rotation_x(-0.18f));
        const Mat4 eye_before = inverse_rigid(translation({-0.03f, 0.05f, 0}) * rotation_y(0.38f) * rotation_z(0.1f));
        const Vec3 moved{0.1f, 0, 0.05f}, block{8, -3, -40};  // seen from the camera before
        const Mat4 hytale = camera_now * translation(moved * -1.0f) * inverse_rigid(camera_before);
        const Vec3 there = transform_point(reproject_from_eye(hytale, camera_before, eye_before),
                                           transform_point(eye_before, block));
        check(length(there - transform_point(camera_now, block - moved)) < 1e-3f, "the eye's depth lands where the camera sees it");
        check(!add_light_fix(plain) && plain == "#version 410 core\nvoid main() {}\n", "other shaders untouched");
    }
    MoveKeys idle = stick_to_keys(0.05f, 0.1f, 0.18f);
    check(!idle.forward && !idle.back && !idle.left && !idle.right, "deadzone holds nothing");
    MoveKeys forward = stick_to_keys(0.1f, 0.9f, 0.18f);
    check(forward.forward && !forward.left && !forward.right, "forward is W only");
    MoveKeys diagonal = stick_to_keys(0.7f, 0.7f, 0.18f);
    check(diagonal.forward && diagonal.right, "diagonal holds two keys");
    check(stick_curve(0.1f, 0.18f) == 0.0f && near(stick_curve(1.0f, 0.18f), 1.0f), "stick curve ends");
    check(stick_curve(-1.0f, 0.18f) < 0, "stick curve keeps sign");

    SoftWalk walk;
    check(!walk.step(0.1f, 0.18f, true), "a centered stick doesn't walk");
    check(walk.step(0.4f, 0.18f, true), "a light push walks");
    check(walk.step(0.65f, 0.18f, true), "still walks between the marks");
    check(!walk.step(0.75f, 0.18f, true), "a firm push runs");
    check(!walk.step(0.65f, 0.18f, true), "still runs between the marks");
    check(walk.step(0.5f, 0.18f, true), "easing off walks again");
    check(!walk.step(0.4f, 0.18f, false), "sprinting and the like stop the walk");
    check(walk.step(0.4f, 0.18f, true) && !walk.step(0.0f, 0.18f, true), "centering lets go");
    check(walk.step(0.7f, 0.6f, true) && !walk.step(1.0f, 0.6f, true), "a big deadzone leaves room for both");

    MotionAccumulator motion;
    int x = 0, y = 0, total = 0;
    for (int i = 0; i < 10; ++i) {
        motion.add(0.3f, 0, x, y);
        total += x;
    }
    check(total == 3, "slow motion accumulates whole pixels");
}

void test_settings_round_trip() {
    using namespace hvr;
    Settings s;
    s.vr_enabled = true;
    s.screen_distance = 4.5f;
    s.key_jump = scancode::E;
    Settings back = parse_settings(format_settings(s));
    check(back.vr_enabled && near(back.screen_distance, 4.5f) && back.key_jump == scancode::E, "settings round trip");

    Settings clamped = parse_settings("screen_distance = 99\nmenu_key = -4\n# comment\nnonsense\nunknown = 3\n");
    check(near(clamped.screen_distance, 8.0f), "distance clamped");
    check(clamped.menu_key == scancode::F6, "bad key falls back to default");

    check(!parse_settings("").swap_sticks && parse_settings("swap_sticks = true\n").swap_sticks, "sticks swap when asked");
    check(near(parse_settings("haptics = 9\n").haptics, 1.5f) && parse_settings("haptics = 0\n").haptics == 0,
          "vibration strength is clamped and can be off");
    check(parse_settings("").key_walk == scancode::LAlt && parse_settings("key_walk = 0\n").key_walk == 0,
          "the walk key can be none");
    check(parse_settings("key_walk = 999\n").key_walk == scancode::LAlt, "a bad walk key falls back");

    check(near(parse_settings("").arm_size, 0.4f), "hands start at the new size");
    const Settings old_hands = parse_settings("hand_size = 0.8\n");
    check(near(old_hands.arm_size, 0.4f), "a saved hand size is halved");
    check(near(parse_settings(format_settings(old_hands)).arm_size, 0.4f), "but only once");
    check(near(parse_settings("hand_scale = 0.6\nhand_size = 0.8\n").arm_size, 0.6f), "the new size wins over the old");

    const Settings fresh;
    const Settings old_bar = parse_settings(
        "hotbar_width = 0.22\nhotbar_left = 0.31\nhotbar_right = 0.69\nhotbar_top = 0.88\nhotbar_bottom = 0.995\n");
    check(near(old_bar.hotbar_left, fresh.hotbar_left) && near(old_bar.hotbar_top, fresh.hotbar_top),
          "a saved hotbar place takes in the off hand and the hearts");
    check(near(old_bar.hotbar_width / (old_bar.hotbar_right - old_bar.hotbar_left), 0.22f / 0.38f, 1e-3f),
          "with slots as big as before");
    check(near(parse_settings(format_settings(old_bar)).hotbar_width, old_bar.hotbar_width), "and grows only once");
    check(near(parse_settings("hotbar_left = 0.3\nhotbar_top = 0.88\n").hotbar_left, 0.3f), "a place set by hand stays");

    const auto slot_at = [&](float x) {  // x in Hytale's 1920 wide layout
        return hotbar_slot((x / 1920.0f - fresh.hotbar_left) / (fresh.hotbar_right - fresh.hotbar_left));
    };
    check(slot_at(546) == kOffhandSlot && slot_at(597) == -1, "the off hand's slot, and the gap beside it");
    bool all = true;
    for (int i = 0; i < 9; ++i) all = all && slot_at(609.0f + 78.0f * (i + 0.5f)) == i;
    check(all, "the middle of each hotbar slot picks it");
    check(hotbar_slot(-0.1f) == -1 && hotbar_slot(1.1f) == -1, "nothing beside the hotbar");
    check(on_hotbar(0, 0, 0) && on_hotbar(0.45f, -0.45f, 0.03f) && on_hotbar(0, 0.7f, 0), "a finger on or just above the hotbar touches it");
    check(!on_hotbar(0, -0.6f, 0) && !on_hotbar(0, 0, 0.05f) && !on_hotbar(0.6f, 0, 0), "one below it, in front of it or beside it doesn't");
}

// Hytale's side of room-scale walking: keys take a frame or more to arrive, and
// the camera shows where the character is a frame late.
struct RoomWalkRun {
    hvr::RoomWalker walker;
    hvr::WalkModel character;
    std::vector<hvr::RoomWalker::Out> sent;
    float dt = 1.0f / 72, owed = 0, yaw = 0.4f, wall = 1e9f;
    int late = 2, presses = 0;
    float apart = 0;

    hvr::Vec3 body() const { return {character.x, 0, character.z}; }

    hvr::RoomWalker::Out frame(hvr::Vec3 head, bool steered = false, hvr::MoveKeys stick = {}) {
        const int n = static_cast<int>(sent.size());
        hvr::RoomWalker::Out keys = n >= late ? sent[n - late] : hvr::RoomWalker::Out{};
        if (steered) keys = {stick};
        for (owed += dt; owed >= hvr::WalkModel::kTick; owed -= hvr::WalkModel::kTick) {
            character.tick(keys.keys, keys.slow, false, yaw);
            if (character.x > wall) character.x = wall, character.vx = 0;
        }
        const auto out = walker.step(head, body(), yaw, dt, false, true, steered);
        const auto& k = out.keys;
        presses += k.forward || k.back || k.left || k.right;
        sent.push_back(out);
        apart = std::hypot(head.x - character.x, head.z - character.z);
        return out;
    }
};

void test_room_walk() {
    using namespace hvr;
    {
        RoomWalkRun run;
        for (int i = 0; i < 300; ++i) run.frame({0.06f * std::sin(i * 0.03f), 0, 0.05f * std::sin(i * 0.02f)});
        check(run.presses == 0, "swaying where you stand takes no steps");
    }
    for (int late = 1; late <= 3; ++late) {
        RoomWalkRun run;
        run.late = late;
        float most = 0;
        for (int i = 0; i < 288; ++i) {  // two meters in two seconds, slantwise, then standing
            const float t = std::fmin(1.0f, i / 144.0f);
            run.frame({1.6f * t, 0, -1.2f * t});
            most = std::fmax(most, run.apart);
        }
        check(most < 0.3f, "your character keeps up with a walk in your room");
        check(run.apart < 0.07f, "and stops right where you do");
        run.presses = 0;
        for (int i = 0; i < 200; ++i) run.frame({1.6f, 0, -1.2f});
        check(run.presses == 0, "without fidgeting there");
    }
    {
        RoomWalkRun run;
        run.wall = 0.3f;
        for (int i = 0; i < 150; ++i) run.frame({std::fmin(1.0f, i * 0.02f), 0, 0});
        run.presses = 0;
        for (int i = 0; i < 72; ++i) run.frame({1, 0, 0});
        check(run.presses == 0, "it doesn't keep walking against a wall");
        for (int i = 0; i < 200; ++i) run.frame({std::fmax(0.0f, 1 - i * 0.02f), 0, 0});
        check(run.apart < 0.07f, "and comes along again when you step back");
    }
    {
        // The stick lets go at full speed: the view goes along until it stops.
        RoomWalkRun run;
        MoveKeys ahead;
        ahead.forward = true;
        for (int i = 0; i < 60; ++i) run.frame(run.body(), true, ahead);
        const Vec3 at = run.body();
        bool pushed = true;
        int frames = 0;
        while ((pushed = run.frame(run.body()).pushed) && frames < 100) ++frames;
        check(!pushed && length(run.body() - at) > 0.3f, "coasting after the stick carries you");
        check(run.presses == 0, "and nothing walks you back");
    }
    {
        // Knocked away while you stand still.
        RoomWalkRun run;
        for (int i = 0; i < 60; ++i) run.frame({});
        run.character.vx = 6;
        bool pushed = false;
        for (int i = 0; i < 6; ++i) pushed = run.frame({}).pushed || pushed;
        check(pushed, "a knockback is told from your own steps");
    }
    {
        const Vec3 head{1, 1.7f, -0.5f};
        const Vec3 swung = turned_away(head, 0.3f, 1.1f);
        const Vec3 before = transform_direction(rotation_y(0.3f), head), now = transform_direction(rotation_y(1.1f), head) - swung;
        check(near(before.x, now.x) && near(before.z, now.z) && swung.y == 0, "turning leaves your head where it is");
        const Vec3 less = drift_together({0.2f, 0, 0}, 0.1f);
        check(near(less.x, 0.165f) && length(drift_together({0.01f, 0, 0}, 0.1f)) == 0, "drifting back under your head");
    }
}

void test_stereo_math() {
    using namespace hvr;
    // Hytale's projection from the renderer log (near 0.05, far ~1000).
    Mat4 mono_p;
    mono_p.at(0, 0) = 0.47199f;
    mono_p.at(1, 1) = 0.8391f;
    mono_p.at(2, 2) = -1.0001f;
    mono_p.at(2, 3) = -0.10001f;
    mono_p.at(3, 2) = -1.0f;
    mono_p.at(3, 3) = 0.0f;
    Mat4 inverse_p;
    check(invert(mono_p, inverse_p), "projection inverts");
    const Mat4 round = mono_p * inverse_p;
    bool identity = true;
    for (int i = 0; i < 16; ++i) identity = identity && near(round.m[i], (i % 5 == 0) ? 1.0f : 0.0f, 1e-3f);
    check(identity, "inverse undoes projection");
    check(is_perspective(mono_p) && !is_perspective(Mat4{}), "perspective detection");

    const Mat4 headset = projection_from_tangents(-1.3f, 1.0f, -1.2f, 1.1f, 0.1f, 100.0f);
    const Mat4 eye_p = eye_projection(headset, mono_p);
    check(near(eye_p.at(2, 2), -1.0001f) && near(eye_p.at(2, 3), -0.10001f), "eye keeps Hytale's depth rows");
    check(near(eye_p.at(0, 0), headset.at(0, 0)) && near(eye_p.at(0, 2), headset.at(0, 2)), "eye keeps headset sides");

    float infos[4];
    proj_infos(mono_p, infos);
    check(near(infos[0], -4.23735f) && near(infos[1], -2.38351f, 1e-3f) && near(infos[2], 2.11867f) && near(infos[3], 1.19175f),
          "ProjInfos match the renderer log");

    // View-space corners from the log's SSAO pass: oversized triangle at far 1024.
    const float d = 1024.0f;
    Vec3 mono_corners[4] = {view_corner(mono_p, -1, 3, d), view_corner(mono_p, 3, -1, d), view_corner(mono_p, -1, -1, d),
                            view_corner(mono_p, 1, 1, d)};
    check(near(mono_corners[0].x, -2169.5f, 1.0f) && near(mono_corners[0].y, 3661.0f, 5.0f), "corner math matches log");
    const Mat4 view = rotation_y(0.4f);
    Vec3 eye_view_corners[4];
    CornerFit fit = eye_corners(mono_corners, mono_p, view, eye_p, view, eye_view_corners);
    check(fit.ok && !fit.world_space, "view-space corners recognized");
    float x = 0, y = 0, dist = 0;
    view_corner_ndc(eye_p, eye_view_corners[0], x, y, dist);
    check(near(x, -1) && near(y, 3) && near(dist, d), "eye corner keeps its NDC and distance");

    Vec3 world_corners[4];
    const Mat4 to_world = inverse_rigid(view);
    for (int i = 0; i < 4; ++i) world_corners[i] = transform_direction(to_world, mono_corners[i]);
    Vec3 eye_world_corners[4];
    fit = eye_corners(world_corners, mono_p, view, eye_p, view, eye_world_corners);
    check(fit.ok && fit.world_space, "world-space corners recognized");

    for (int delay = 0; delay <= 2; ++delay) {
        MouseFollower follow;
        float engine_yaw = 0.0f;
        const float true_gain = 0.004f;  // inverted and larger than the guess
        int in_flight[3] = {};
        float worst_late = 0;
        for (int frame = 0; frame < 300; ++frame) {
            int cx = 0, cy = 0;
            // Walking bob: a small sway the follower shouldn't chase into a wobble.
            const float bob = 0.003f * std::sin(static_cast<float>(frame) * 0.4f);
            follow.step(engine_yaw + bob, 0, 1.0f, 0, cx, cy);
            in_flight[delay] += cx;
            engine_yaw += static_cast<float>(in_flight[0]) * true_gain;
            for (int i = 0; i < 2; ++i) in_flight[i] = in_flight[i + 1];
            in_flight[2] = 0;
            if (frame > 200) worst_late = std::fmax(worst_late, std::fabs(MouseFollower::wrap(engine_yaw - 1.0f)));
        }
        check(worst_late < 0.02f, "mouse follower settles with unknown gain and sign, a late camera and bobbing");
    }
    check(same_picture_shape(3552, 1998, 3552, 1998) && same_picture_shape(1776, 999, 3552, 1998) &&
              same_picture_shape(888, 500, 3552, 1998) && same_picture_shape(888, 499, 3552, 1998) &&
              same_picture_shape(2664, 1498, 3552, 1998) && same_picture_shape(1920, 1080, 3552, 1998) &&
              same_picture_shape(111, 62, 3552, 1998),
          "smaller copies of the picture are recognized");
    check(!same_picture_shape(512, 256, 3552, 1998) && !same_picture_shape(4096, 1024, 3552, 1998) &&
              !same_picture_shape(1024, 1024, 3552, 1998) && !same_picture_shape(16, 9, 3552, 1998),
          "shadow maps and the like aren't");
    for (int late = 1; late <= 4; ++late) {
        // Attack after attack toward a hand off to the side: the camera goes
        // there and back without swinging past, however late it answers.
        MouseFollower follow;
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> u(-1, 1);
        std::vector<float> in_flight;
        float yaw = 0, from = 0, target = 0, past = 0;
        int slowest = 0, since = 0;
        for (int frame = 0; frame < 3000; ++frame) {
            if (frame % 23 == 0) {
                from = yaw;
                target = frame % 46 ? 0.0f : u(rng) * 1.2f;
                since = 0;
            }
            follow.pull = 1;
            int cx = 0, cy = 0;
            follow.step(yaw, 0, target, 0, cx, cy);
            in_flight.push_back(static_cast<float>(cx) * -0.0018f);
            if (static_cast<int>(in_flight.size()) >= late) yaw += in_flight.front(), in_flight.erase(in_flight.begin());
            ++since;
            if (frame < 100) continue;
            past = std::fmax(past, std::fmax(std::fmin(from, target) - yaw, yaw - std::fmax(from, target)));
            if (std::fabs(yaw - target) > 0.01f) slowest = std::max(slowest, since);
        }
        check(past < 0.03f && slowest <= late + 1 && follow.lag == late, "the camera turns to attacks without overshooting");
    }
    {
        // Hytale's camera turned away to an attack, what it draws turned back.
        const Mat4 projection = projection_from_tangents(-3.08f, 3.08f, -1.73f, 1.73f, 0.1f, 1000);
        const Mat4 head = rotation_y(2.4f) * rotation_x(-0.5f) * rotation_z(0.3f);
        const Vec3 spot{-325.3f, 117.6f, 815.1f};
        const auto camera = [&](const Mat4& turn) { return projection * inverse_rigid(translation(spot) * turn); };
        const Mat4 away = camera(rotation_y(-0.7f) * rotation_x(-1.1f)), wanted = camera(head);
        const CameraFacing facing = camera_facing(away);
        check(facing.ok && near(static_cast<float>(facing.scale_x), projection.at(0, 0)) &&
                  near(static_cast<float>(facing.scale_y), projection.at(1, 1)) &&
                  std::fabs(facing.position[2] - spot.z) < 0.01,
              "a camera's facing and place are read from its matrix");
        float got[6][4], want[6][4], worst = 0;
        view_sides(face_like_head(away, facing, head), got);
        view_sides(wanted, want);
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 4; ++j)
                worst = std::fmax(worst, std::fabs(got[i][j] - want[i][j]) / (j < 3 ? 1.0f : 1000.0f));
        check(worst < 1e-3f, "what's drawn is what a camera facing like the head sees");
        view_sides(projection, got);
        check(got[0][2] > 0.99f && got[2][0] < 0 && got[3][0] > 0, "the sides point outward, like Hytale's");
        Mat4 flat;
        check(!camera_facing(flat).ok, "a flat camera (shadows) is left alone");
    }
    {
        HeldAim held;
        int exact = 0;
        for (int i = 0; i < 60; ++i) exact += held.step(true, i >= 2, i == 2, true).exact;
        check(exact == 7, "a held charge only turns the camera as it starts");
        HeldAim::Out out = held.step(false, true, false, true);
        check(out.button && out.exact, "and it waits for the camera as you let go");
        out = held.step(false, true, true, true);
        check(!out.button && !out.exact, "then it lets go");
        for (int i = 0; i < 3; ++i) held.step(true, true, true, true);
        check(!held.step(false, true, false, true).button, "a tap lets go at once");
        int waited = 0;
        for (int i = 0; i < 20; ++i) held.step(true, true, true, true);
        while (held.step(false, true, false, true).button) ++waited;
        check(waited == HeldAim::kLetGo, "a camera that never gets there doesn't hold it forever");
    }
    {
        const Vec3 hand{0.3f, -0.5f, -0.2f}, way = normalize(Vec3{0.5f, -0.4f, -0.8f});
        const Vec3 look = normalize(hand + way * 3.3f);
        check(aim_answer_plausible(look, hand, way, 3), "the plugin's answer along the hand's ray is taken");
        check(!aim_answer_plausible({-look.x, look.y, look.z}, hand, way, 3) &&
                  !aim_answer_plausible({look.x, look.y, -look.z}, hand, way, 3),
              "a mirrored one isn't");
    }
    test_room_walk();
    check(near(yaw_of({0, 0, -1}), 0) && near(yaw_of({-1, 0, 0}), 1.5708f) && near(pitch_of({0, 1, 0}), 1.5708f),
          "yaw and pitch conventions");
}

}  // namespace

// A box's eight corners, as a model's cube would give them.
void add_box(std::vector<hvr::Vec3>& points, hvr::Vec3 lo, hvr::Vec3 hi) {
    for (int i = 0; i < 8; ++i)
        points.push_back({i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z});
}

void test_item_shape() {
    using namespace hvr;
    {
        // A sword standing up +y, held at its origin in the grip: pommel,
        // grip, a wide guard, and a long blade.
        std::vector<Vec3> sword;
        add_box(sword, {-1.5f, -3, -1.5f}, {1.5f, -1, 1.5f});
        add_box(sword, {-1, -1, -1}, {1, 5, 1});
        add_box(sword, {-5, 5, -1}, {5, 7, 1});
        add_box(sword, {-3, 7, -0.5f}, {3, 40, 0.5f});
        const ItemMeasure m = measure_item(sword);
        check(m.ok && m.long_axis == 1 && near(m.length, 43), "sword is long along y");
        check(m.up.y > 0.5f, "sword's head is the blade end");
        check(m.grip_at_origin && near(m.center.y + m.grip * m.up.y, 0), "sword is held at its origin");
        check(near(m.tip, 40), "sword's tip is 40 from the grip");
    }
    {
        // A pickaxe hanging down -y from its origin at the bottom of the
        // handle's end, with a long pick to +x: the old bone-pivot guess
        // bunched toward the head and held this by the head.
        std::vector<Vec3> pick;
        add_box(pick, {-1, -30, -1}, {1, 0.5f, 1});  // handle, origin just inside its end
        add_box(pick, {-6, -34, -1.5f}, {14, -28, 1.5f});  // head, pick longer on +x
        const ItemMeasure m = measure_item(pick);
        check(m.ok && m.long_axis == 1, "pickaxe is long along y");
        check(m.up.y < -0.5f, "pickaxe's head is away from its origin");
        check(m.out.x > 0.5f, "pickaxe's longer pick sticks out +x");
    }
    {
        // A shovel with its origin in the middle: the thin end is the handle.
        std::vector<Vec3> shovel;
        add_box(shovel, {-1, -20, -1}, {1, 10, 1});
        add_box(shovel, {-5, 10, -1}, {5, 20, 1});
        const ItemMeasure m = measure_item(shovel);
        check(m.ok && !m.handle_by_origin && m.up.y > 0.5f, "shovel's handle is its thin end");
        check(!m.grip_at_origin && near(m.grip, -20 + 0.15f * 40), "shovel is held near the handle's end");
    }
    {
        // An axe: the head sticks out one side, the grip stays on the handle.
        std::vector<Vec3> axe;
        add_box(axe, {-1, -4, -1}, {1, 30, 1});
        add_box(axe, {1, 22, -1}, {13, 30, 1});
        const ItemMeasure m = measure_item(axe);
        check(m.ok && near(m.center.x, 6) && near(m.handle_center.x, 0), "axe is held on its handle's line");
        check(near(m.handle_center.y, m.center.y), "the handle's line keeps the height");
    }
    {
        // Hytale's bows stand up y with the grip at +z and the string at -z.
        std::vector<Vec3> bow;
        add_box(bow, {-2, 45, 4}, {2, 57, 8});
        add_box(bow, {-1, 57, -8}, {1, 102, 6});
        add_box(bow, {-1, 0, -8}, {1, 45, 6});
        const ItemMeasure m = measure_item(bow, ItemFacing::Bow);
        check(m.ok && m.up.y > 0.5f && m.out.z > 0.5f, "a bow faces away from its string");
    }
    {
        // Hytale's crossbow: limbs wider than the stock is long, the grip
        // hanging down at the back. Its sides are alike, so only the model's
        // own up tells which way up it goes.
        std::vector<Vec3> crossbow;
        add_box(crossbow, {-2, 0, -18}, {2, 12, -4});
        add_box(crossbow, {-3, 6, -23}, {3, 14, 26});
        add_box(crossbow, {-33, 10, 24}, {33, 16, 32});
        const ItemMeasure m = measure_item(crossbow, ItemFacing::Crossbow);
        check(m.ok && m.long_axis == 2 && m.up.z > 0.5f, "a crossbow points along its stock");
        // Its grip's frame has y down when it's pointed ahead.
        check(cross(m.up, m.out).y < -0.5f, "a crossbow is the right way up");
        const ItemMeasure gun = measure_item(crossbow, ItemFacing::Gun);
        check(gun.up.z > 0.5f && gun.out.y < -0.5f, "a gun's grip hangs down");
    }
    {
        // A mod's crossbow lying along x is measured from its points.
        std::vector<Vec3> odd;
        add_box(odd, {-20, -1, -2}, {20, 1, 2});
        add_box(odd, {16, -1, -3}, {20, 1, 3});
        const ItemMeasure m = measure_item(odd, ItemFacing::Crossbow);
        check(m.ok && m.long_axis == 0 && m.up.x > 0.5f, "an oddly modeled crossbow still points ahead");
    }
    {
        // A shield: front at +x, its bar behind the middle.
        std::vector<Vec3> shield;
        add_box(shield, {2, 0, -20}, {10, 66, 20});
        add_box(shield, {-4, 24, -2}, {2, 42, 2});
        const ItemMeasure left = measure_item(shield, ItemFacing::ShieldLeft);
        const ItemMeasure right = measure_item(shield, ItemFacing::ShieldRight);
        check(left.up.y > 0.5f && near(left.grip, 0) && left.handle_center.x < left.center.x,
              "a shield is held upright by the bar behind its middle");
        // Its grip's frame has y to the left.
        check(cross(left.up, left.out).x > 0.5f && cross(right.up, right.out).x < -0.5f,
              "a shield's front faces out from either hand");
    }
    {
        check(reload_spot(0.4f).y < 0 && reload_spot(0.4f).z > 0.1f, "the spot is over the stock, ahead of the grip");
    }
    {
        float spot = 0;
        check(off_hand_spot(0.3f, 0.6f, 1.0f, 0.05f, spot) && near(spot, 0.3f), "the marked place follows the hand");
        check(off_hand_spot(0.9f, 0.6f, 0.4f, 0.05f, spot) && near(spot, 0.35f), "it stays on the item");
        check(off_hand_spot(-0.3f, 0.6f, 1.0f, 0.05f, spot) && near(spot, 0.1f), "no handle below: it goes above");
        check(off_hand_spot(-0.2f, 0.6f, 1.0f, 0.5f, spot) && near(spot, -0.2f), "a long handle has room below");
        check(!off_hand_spot(0.1f, 0.6f, 0.12f, 0.05f, spot), "a short item has no room");
        // A crude axe's handle and a crude pickaxe's end 8 and 13 cm under the hand.
        for (float tail : {0.082f, 0.131f}) {
            check(off_hand_spot(-0.15f, 0.6f, 0.6f, tail, spot) && near(spot, -0.1f), "a short handle is held right under your hand");
            check(near(handle_slide(tail) + tail, 0.15f), "and slides up until both hands fit");
            check(off_hand_spot(0.2f, 0.6f, 0.6f, tail, spot) && near(spot, 0.2f), "or above it as before");
        }
        check(near(handle_slide(0.2f), 0), "a longer one stays");
    }
    {
        std::vector<Vec3> dot{{0, 0, 0}, {0.5f, 0.5f, 0}};
        check(!measure_item(dot).ok, "a tiny item can't be measured");
    }
}

void test_plugin_release() {
    using namespace hvr;
    std::string release;
    check(read_plugin_release("HELLO hytale-vr-plugin 1 1.0.0", release) && release == "1.0.0", "the plugin's release");
    check(release_mismatch("1.0.0", release).empty(), "the same one is fine");
    check(release_mismatch("1.0.1", release).find("Hytale VR 1.0.0 and yours is 1.0.1") != std::string::npos, "another one isn't");
    check(read_plugin_release("HELLO hytale-vr-plugin 1", release) && release == "older", "one from before 1.0 doesn't say");
    check(release_mismatch("1.0.0", release).find("before 1.0") != std::string::npos, "and that's told too");
    check(release_mismatch("1.0.0", "").empty(), "nothing before it has answered");
    release = "kept";
    check(!read_plugin_release("HIT miss", release) && release == "kept", "other lines aren't it");
}

void test_hytale_keys() {
    using namespace hvr;
    {
        std::string json = "{\"InputActions\": {\"ToggleVoiceChat\": {\"Name\": \"ToggleVoiceChat\", \"Id\": 50, "
                           "\"Bindings\": [{\"SourceType\": 0, \"Scancode\": 15}]}}, \"X\": 1}";
        check(!hytale_key(json, "Ability4ItemAction").changed, "no ability 4 key yet");
        check(give_key(json, "Ability4ItemAction", kAbility4Id, 104), "ability 4 gets F13");
        check(hytale_key(json, "Ability4ItemAction").key == 104, "and reads back");
        check(json.find("\"Id\": 15") != std::string::npos && hytale_key(json, "ToggleVoiceChat").key == 15, "keeps the others");
        const std::string once = json;
        check(!give_key(json, "Ability4ItemAction", kAbility4Id, 104) && json == once, "giving it again changes nothing");
        check(!give_key(json, "ToggleVoiceChat", kToggleVoiceChatId, 106) && json == once, "a key the player chose is kept");
        check(!give_key(json, "PushToTalk", kPushToTalkId, 0) && json == once, "and 0 gives none");
    }
    {
        std::string json = "{\"InputActions\": {}}";
        check(give_key(json, "PushToTalk", kPushToTalkId, 105) && json.find("{}") == std::string::npos && json.back() == '}',
              "gives into an empty list");
        std::string bare = "{\"A\": 1}";
        check(give_key(bare, "PushToTalk", kPushToTalkId, 105) && bare.find("\"InputActions\": {") == 1, "adds the list when missing");
    }
    const std::string json =
        "{\"Jump\": 3, \"InputActions\": {"
        "\"Jump\": {\"Name\": \"Jump\", \"Id\": 4, \"Bindings\": [{\"SourceType\": 1, \"Scancode\": 3}, {\"SourceType\": 0, \"Scancode\": 10}]},"
        "\"Crouch\": {\"Name\": \"Crouch\", \"Id\": 5, \"Bindings\": [{\"SourceType\": 1, \"Button\": 4}]},"
        "\"Chat\": {\"Name\": \"Chat\", \"Id\": 40, \"Bindings\": []},"
        "\"OpenMap\": {\"Name\": \"OpenMap\", \"Id\": 53, \"Bindings\": [{\"SourceType\": 0, \"Scancode\": 17, \"RequiredModifiers\": 1}]},"
        "\"HotbarSlot3\": {\"Name\": \"HotbarSlot3\", \"Id\": 23, \"Bindings\": [{\"SourceType\": 0, \"Scancode\": 58}]}}}";
    const ChangedKeys keys = changed_keys(json);
    Settings s;
    s.key_sprint = 99;
    keys.lay_over(s);
    check(s.key_jump == 10, "jump is the key you gave it, past a mouse button");
    check(s.key_slots[2] == 58 && s.key_slots[3] == 33, "and so is a hotbar slot, the others stay");
    check(s.key_sprint == 99, "what Hytale doesn't list stays as the mod has it");
    check(s.key_crouch == Settings{}.key_crouch && s.key_chat == Settings{}.key_chat && s.key_map == Settings{}.key_map &&
              keys.no_key.size() == 3,
          "a mouse button, nothing and Shift with a key can't be followed");
    check(keys == changed_keys(json) && !(keys == ChangedKeys{}), "tells when it changed");
    check(whole_json("{\"A\": 1}\r\n") && !whole_json("{\"A\": ") && !whole_json(""), "a file that's half written");
}

void test_talk_button() {
    using namespace hvr;
    const float dt = 0.011f;
    TalkButton b;
    check(!b.step(true, false, true, dt).recenter && b.step(false, false, true, dt).recenter, "a tap recenters as you let go");
    bool talked = false;
    for (int i = 0; i < 40; ++i) {
        const TalkButton::Out out = b.step(true, false, true, dt);
        check(!out.recenter, "held it doesn't");
        talked = out.talk;
    }
    TalkButton::Out out = b.step(false, false, true, dt);
    check(talked && !out.talk && !out.recenter, "it talks until you let go");
    check(b.step(true, false, false, dt).recenter && !b.step(true, false, false, dt).recenter, "without talk a press recenters at once");
    b.step(false, false, false, dt);
    // Pressed with the grip, it picks a block; letting the grip go first changes nothing.
    b.step(true, true, true, dt);
    for (int i = 0; i < 40; ++i) check(!b.step(true, false, true, dt).talk, "the grip's click never talks");
    check(!b.step(false, false, true, dt).recenter, "nor recenters");
}

void test_first_steps() {
    using namespace hvr;
    FirstSteps steps;
    bool now[FirstSteps::kSteps] = {};
    now[FirstSteps::Jump] = true;
    check(!steps.step(now, false, 0.011f), "one thing done isn't all");
    now[FirstSteps::Jump] = false;
    steps.step(now, false, 0.011f);
    auto lines = steps.lines(controller_names("oculus_touch", false, false), true);
    check(lines.size() == FirstSteps::kSteps + 2 && lines[3].ink == PanelLine::Good && lines[1].ink != PanelLine::Good, "it stays ticked");
    check(lines[7].count == "X" && lines.back().count == "B", "with the buttons' names");
    const PanelSize size = panel_size(lines);
    check(size.columns > 0 && !draw_panel(lines).rgba.empty(), "it can be drawn");
    check(steps.step(now, true, 0.011f), "B closes it");
    for (bool& it : now) it = true;
    check(!steps.step(now, false, 0.011f), "it says all done");
    check(steps.step(now, false, FirstSteps::kThanks), "and goes by itself");
    check(std::string(controller_names("knuckles", false, false).back) == "Right B", "Index names");
    check(std::string(controller_names("oculus_touch", true, false).move) == "Right stick", "sticks swapped");
    check(std::string(controller_names("", false, true).hit) == "Left trigger", "left-handed");
    for (const char* type : {"vive_controller", "knuckles", ""})
        for (const PanelLine& l : steps.lines(controller_names(type, true, false), false)) check(!l.text.empty(), "each line says something");
}

void test_food_use() {
    using namespace hvr;
    const auto held = [](const char* text) { return parse_held(text); };
    const float dt = 1.0f / 90;
    // Runs frames with the crouch key following what the runtime would press.
    struct Sim {
        FoodUse food;
        bool key = false;
        FoodUse::Out run(const HeldState& h, float mouth, bool trigger, bool button, bool room, int frames, float dt) {
            FoodUse::Out out;
            for (int i = 0; i < frames; ++i) {
                out = food.step(h, mouth, trigger, button, key, dt);
                key = (button || room) && !out.stand;
            }
            return out;
        }
    };
    {
        Sim sim;
        sim.run(held("food"), 0.6f, false, false, false, 30, dt);
        check(sim.run(held("food"), 0.04f, false, false, false, 1, dt).eat, "standing, food at your mouth is eaten at once");
        check(sim.run(held("food"), 0.09f, false, false, false, 1, dt).eat, "a small wobble keeps eating");
        const FoodUse::Out away = sim.run(held("food"), 0.3f, false, false, false, 1, dt);
        check(!away.eat && !away.stand && !away.at_mouth, "taken away, eating stops");
    }
    for (const bool button : {false, true}) {
        Sim sim;
        sim.run(held("food+crouching"), 0.6f, false, button, true, 30, dt);
        check(sim.key, "crouched before eating");
        FoodUse::Out out = sim.run(held("food+crouching"), 0.04f, false, button, true, 60, dt);
        check(!sim.key && out.stand && !out.eat, "crouched, it stands up and waits for Hytale before using food");
        out = sim.run(held("food"), 0.04f, false, button, true, 1, dt);
        check(out.eat && !sim.key, "stood up, food at your mouth is eaten");
        check(sim.run(held("food+crouching"), 0.04f, false, button, true, 1, dt).eat, "a bite isn't interrupted");
        sim.run(held("food"), 0.6f, false, button, true, 1, dt);
        check(sim.key, "crouched again after eating");
    }
    {
        Sim sim;  // a plugin that doesn't say whether you're crouched
        sim.run(held("food"), 0.6f, false, false, true, 30, dt);
        check(!sim.run(held("food"), 0.04f, false, false, true, 5, dt).eat, "waits a moment after the crouch key");
        check(sim.run(held("food"), 0.04f, false, false, true, 20, dt).eat, "then eats");
    }
    {
        Sim sim;
        sim.run(held("food+crouching"), 0.6f, false, false, true, 30, dt);
        FoodUse::Out out = sim.run(held("food+crouching"), 0.6f, true, false, true, 5, dt);
        check(out.stand && out.wait, "crouched in your room, the use trigger waits to eat");
        out = sim.run(held("food"), 0.6f, true, false, true, 20, dt);
        check(out.stand && !out.wait && !out.eat, "then goes through");
        out = sim.run(held("food+crouching"), 0.6f, true, true, false, 5, dt);
        check(!out.stand && !out.wait && sim.key, "with the crouch button the use trigger places food");
    }
    {
        Sim sim;
        sim.run(held("food+creative"), 0.6f, false, false, false, 30, dt);
        FoodUse::Out out = sim.run(held("food+creative"), 0.04f, true, false, false, 30, dt);
        check(out.at_mouth && !out.eat, "Creative never places food at your mouth");
        out = sim.run(held("food+creative"), 0.6f, true, false, false, 30, dt);
        check(!out.at_mouth && !out.wait && !out.stand, "Creative's use trigger still places");
        out = sim.run(held("block"), 0.04f, true, false, true, 30, dt);
        check(!out.at_mouth && !out.wait && !out.stand && !out.eat, "only food is eaten");
        check(!sim.run(held("food"), -1, false, false, false, 30, dt).at_mouth, "an untracked hand isn't at your mouth");
    }
}

void test_morsel() {
    using namespace hvr;
    const Mat4 hand = translation({0.2f, 1.5f, -0.3f});
    Morsel food;
    check(food.distance(hand, {0, 0, 0}) < 0, "food nobody has drawn isn't anywhere");
    // Meat on a bone, 30 cm up out of the fist and 10 below it.
    food.set(Mat4{}, {-0.03f, -0.1f, -0.03f}, {0.03f, 0.3f, 0.03f}, true, 0.05f);
    check(near(food.distance(hand, {0.2f, 1.7f, -0.3f}), 0), "a mouth on the meat");
    check(near(food.distance(hand, {0.2f, 1.9f, -0.3f}), 0.1f), "above it");
    check(near(food.distance(hand, {0.2f, 1.45f, -0.3f}), 0.1f), "the fist and the bone's end aren't the food");
    check(FoodUse::kReach < food.distance(hand, {0.2f, 1.45f, -0.3f}), "so a hand at your mouth doesn't eat it");
    // An apple on the hand, all of it out of the fist.
    food.set(translation({0, 0.1f, 0}), {-0.05f, -0.05f, -0.05f}, {0.05f, 0.05f, 0.05f}, false, 0.05f);
    check(near(food.distance(hand, {0.2f, 1.58f, -0.3f}), 0), "all of an apple is food");
    check(near(food.distance(hand, {0.3f, 1.6f, -0.3f}), 0.05f), "beside it");
    // Turned over with the hand.
    check(near(food.distance(hand * rotation_x(3.14159265f), {0.2f, 1.4f, -0.3f}), 0), "it turns with your hand");
}

void test_anvil() {
    using namespace hvr;
    AnvilSpot spot;
    check(parse_anvil("ANVIL 4 3 0.5 -0.6 -1 0 0 1 1 0 0", spot) && spot.id == 4 && spot.there && spot.metal &&
              near(spot.at.y, -0.6f),
          "the plugin says where the anvil is, and that you hold metal for it");
    check(parse_anvil("ANVIL 5 0 0 0 0 0 0 0 0 0 0", spot) && !spot.there && !spot.metal, "or that there's none");
    check(!parse_anvil("ANVIL 5 1 0 0", spot), "a cut line isn't an answer");
    int side = 0;
    const Mat4 frame = anvil_frame({1, 2, 3}, {0, 0, -1}, {1, 0, 0}, side);
    check(side == -1 && near(transform_point(frame, {0, 1, 2}).z, 1.0f) && near(transform_point(frame, {0, 1, 2}).y, 3.0f),
          "its frame faces the side you stand on, and knows where the forge is");
    for (int count : {5, 8, 10}) {
        bool apart = true, reachable = true;
        for (int i = 0; i < count; ++i) {
            const Vec3 a = Anvil::choice_at(i, count, 1);
            reachable = reachable && a.y > 0.4f && a.y < 1.0f && std::fabs(a.x - 0.4f) < 0.7f;
            for (int j = 0; j < i; ++j) apart = apart && length(a - Anvil::choice_at(j, count, 1)) > 0.26f;
        }
        check(apart && reachable, "the weapons float clear of each other, within reach");
    }

    Anvil anvil;
    Anvil::In in;
    in.can = true, in.dt = 0.011f, in.eye = {0.2f, 0.6f, 0.7f};
    Anvil::Hand& right = in.hands[1];
    right.valid = right.free = right.metal = true;
    right.palm = right.tip = right.head = {0, 0.6f, 0.4f};
    const auto is = [](const Anvil::Out& out, const char* step) { return out.step && std::string(out.step) == step; };
    check(!anvil.step(in).step, "a bar in the air does nothing");
    right.palm = right.tip = {0, 0.1f, 0};
    check(is(anvil.step(in), "lay") && anvil.bar_down(), "touching the anvil with it lays it down");
    check(!anvil.step(in).step, "once");
    check(anvil.take("WORK lay 2 {\"id\":\"bar\"}") && anvil.stage == Anvil::Stage::Choosing && anvil.bar == "{\"id\":\"bar\"}",
          "the plugin answers with what it makes");
    anvil.take("WORK hammer {h}");
    anvil.take("WORK bench 1 3 2 0 Blacksmith's Anvil");
    anvil.take("WORK part -1 5 20 Iron Ingot\t{iron}");
    anvil.take("WORK item 0 3 1 0 {a b}");
    anvil.take("WORK name 0 Iron Sword");
    anvil.take("WORK part 0 6 2 Iron Ingot\t{iron}");
    anvil.take("WORK item 1 4 0 2 {b}");
    anvil.take("WORK name 1 Iron Battleaxe");
    anvil.take("WORK part 1 0 3 Any Wood\t{log}");
    check(anvil.choices.size() == 2 && anvil.choices[0].can && anvil.choices[0].blows == 3 && anvil.choices[0].item == "{a b}" &&
              anvil.choices[0].name == "Iron Sword" && anvil.choices[1].lock == 2 && anvil.choices[1].parts.size() == 1 &&
              anvil.choices[1].parts[0].name == "Any Wood" && anvil.choices[1].parts[0].item == "{log}",
          "a weapon at a time, with its name and what it takes");
    check(anvil.bench.name == "Blacksmith's Anvil" && anvil.bench.most == 3 && anvil.bench.parts.size() == 1 && !anvil.bench.can,
          "and the anvil itself");
    {
        const std::vector<PanelLine> left = bench_lines(anvil.bench);
        check(left.size() == 5 && left[0].text == "BLACKSMITH'S ANVIL" && left[2].count == "2" && left[4].count == "5/20" &&
                  left[4].ink == PanelLine::Bad,
              "the panel on the left tells its tier, chests and what the next tier needs");
        check(parts_lines(anvil)[1].text == "Reach for one", "the one on the right waits for a weapon");
        const AmmoPicture picture = draw_panel(left);
        const PanelSize size = panel_size(left);
        check(picture.width == size.columns * kPanelScale && picture.height == size.rows * kPanelScale &&
                  picture.rgba.size() == static_cast<size_t>(picture.width * picture.height * 4),
              "a panel is drawn as big as its lines need");
        check(panel_icon(size, 0).y > panel_icon(size, 1).y && panel_icon(size, 4).y > -0.5f * static_cast<float>(size.rows),
              "an item stands at its own line");
        const std::vector<std::string> name = wrap_name("Iron Long Battleaxe", 10);
        check(name.size() == 2 && name[0] == "Iron Long" && name[1] == "Battleaxe", "a long name takes more lines");
    }
    const auto grip = [&] {
        right.grip = false, anvil.step(in);
        right.grip = true;
        const Anvil::Out out = anvil.step(in);
        right.grip = false;
        return out;
    };
    right.palm = {0.4f, 0.6f, 0.3f};
    right.tip = Anvil::choice_at(1, 2, 1);
    Anvil::Out out = anvil.step(in);
    check(!out.step && anvil.near_choice == 1 && parts_lines(anvil)[1].count == "0/3", "reaching for one shows what it takes");
    check(parts_lines(anvil).back().text == "Needs tier 2", "and why you can't make it");
    out = grip();
    check(out.refused[1] && !out.step && anvil.gripped[1], "gripping one you can't make only buzzes");
    right.tip = {0.4f, 0.2f, 0.4f}, right.palm = {0.4f, 0.1f, 0.4f};
    out = grip();
    check(out.refused[1] && !out.step && anvil.gripped[1], "a grip at the anvil away from them does nothing else either");
    right.tip = Anvil::choice_at(0, 2, 1);
    check(!anvil.step(in).step, "touching one isn't picking it");
    out = grip();
    check(is(out, "pick") && out.choice == 0 && out.touched[1], "gripping it is");
    anvil.take("WORK picked 0");
    check(anvil.stage == Anvil::Stage::Hammering && anvil.needed == 3, "then it's hammered");

    // The empty left hand takes the anvil's hammer.
    Anvil::Hand& left = in.hands[0];
    left.valid = left.free = true;
    left.palm = {0, 0.4f, 0.3f}, left.head = left.tip = {0, 0.7f, 0.1f};
    right.palm = right.tip = right.head = {0.9f, 0.9f, 0.9f};
    anvil.step(in);
    check(!anvil.claims(0), "not before it grips");
    left.grip = true;
    check(anvil.step(in).took[0] && anvil.holding[0] && anvil.claims(0) && !anvil.claims(1), "a grip there takes the hammer");
    const auto swing = [&](Vec3 to, float seconds) {
        const Vec3 from = left.head;
        const int steps = std::max(1, static_cast<int>(seconds / in.dt));
        Anvil::Out all;
        for (int i = 1; i <= steps; ++i) {
            left.head = from + (to - from) * (static_cast<float>(i) / static_cast<float>(steps));
            const Anvil::Out one = anvil.step(in);
            if (one.step) all.step = one.step;
            all.struck[0] = all.struck[0] || one.struck[0], all.tapped[0] = all.tapped[0] || one.tapped[0];
        }
        return all;
    };
    out = swing({0, 0.05f, 0}, 0.15f);
    check(is(out, "blow") && out.struck[0], "bringing it down on the bar is a blow");
    check(!swing({0, 0.6f, 0}, 0.2f).step, "lifting it isn't");
    out = swing({0, 0.05f, 0}, 2.0f);
    check(!out.step && out.tapped[0], "nor is resting it there");
    swing({0.9f, 0.6f, 0}, 0.3f);
    check(!swing({0.9f, 0.05f, 0}, 0.15f).step, "nor striking beside it");
    swing({0, 0.7f, 0}, 0.3f);
    check(is(swing({0, 0.05f, 0}, 0.011f), "blow"), "the fastest swing still lands");
    anvil.take("WORK blow 2 3");
    check(near(anvil.progress(), 2.0f / 3.0f), "the plugin counts them");
    in.can = false;
    check(!anvil.step(in).step && anvil.stage == Anvil::Stage::Hammering && !anvil.holding[0] && anvil.gripped[0],
          "opening a menu loses nothing, and the grip that held it does nothing else");
    in.can = true;
    anvil.step(in);
    check(!anvil.holding[0], "it's taken again with a new squeeze");
    left.grip = false;
    anvil.step(in);
    left.grip = true;
    check(anvil.step(in).took[0], "like the first time");
    anvil.take("WORK done 0");
    check(anvil.stage == Anvil::Stage::Done && anvil.claims(0), "the last blow finishes it");
    right.metal = true, right.palm = {0, 0.1f, 0};
    bool again = false;
    for (int i = 0; i < 300; ++i) again = is(anvil.step(in), "again") || again;
    check(again, "after that, the plugin is asked for the next one");
    check(anvil.stage == Anvil::Stage::Idle && anvil.gripped[0], "a bar still lying there isn't laid down again");
    right.palm = {0, 0.9f, 0};
    anvil.step(in);
    right.palm = {0, 0.1f, 0};
    check(is(anvil.step(in), "lay"), "lifted and touched to it again it is");
    anvil.take("WORK lay 1 {bar}");
    in.eye = {0, 0.6f, 3.5f};
    check(!anvil.step(in).step && anvil.bar_down(), "a few steps back it waits for you");
    in.eye = {0, 0.6f, 6};
    check(is(anvil.step(in), "stop") && !anvil.bar_down(), "walking off gives it up");
    in.eye = {0, 0.6f, 0.6f};
    Anvil own;
    own.take("WORK lay 1 {bar}");
    own.take("WORK item 0 3 1 0 {a}");
    own.take("WORK picked 0");
    right.metal = false, right.hammer = true, left.grip = false;
    own.step(in);
    check(own.claims(1) && !own.claims(0), "a hammer of your own needs no grip");

    // Without a bar in hand, a grip at the anvil begins.
    Anvil bare;
    Anvil::In at;
    at.can = true, at.dt = 0.011f, at.eye = {0.4f, 0.6f, 1.5f};
    at.look = {0, 0, 1};
    Anvil::Hand& hand = at.hands[1];
    hand.valid = hand.free = true;
    hand.palm = hand.tip = hand.head = {0.7f, -0.3f, 1.4f};
    const auto squeeze = [&](float wait = 1.1f) {
        hand.grip = false;
        for (float t = 0; t < wait; t += at.dt) bare.step(at);
        hand.grip = true;
        return bare.step(at);
    };
    check(!squeeze().step && !bare.gripped[1], "a grip meant for something else is left alone");
    at.look = normalize(Vec3{0, -0.6f, -1.5f});
    check(is(squeeze(), "open") && bare.gripped[1] && !bare.bar_down(), "looking at the anvil, the right grip begins");
    check(!squeeze(0.1f).step && bare.gripped[1], "once, till the plugin has had time to answer");
    bare.take("WORK bench 1 3 0 1 Anvil");
    bare.take("WORK part -1 20 20 Iron Ingot\t{iron}");
    bare.take("WORK metals 3");
    bare.take("WORK item 0 1 1 0 {copper}");
    bare.take("WORK item 1 1 0 0 {iron}");
    bare.take("WORK item 2 1 1 0 {bow}");
    check(bare.stage == Anvil::Stage::Metals && !bare.bar_down() && bare.choices[1].item == "{iron}", "the metals come up");
    check(!squeeze().step && bare.gripped[1], "and no grip there opens Hytale's menu");
    hand.palm = hand.tip = Anvil::choice_at(1, 3, 1) + Vec3{0.1f, 0.05f, 0};
    out = squeeze();
    check(is(out, "pick") && out.choice == 1, "a metal you have none of shows its weapons too");
    bare.take("WORK lay 1 {}");
    bare.take("WORK item 0 3 1 0 {crude}");
    bare.take("WORK part 0 9 4 Stick\t{stick}");
    check(bare.stage == Anvil::Stage::Choosing && bare.bar_down() && bare.bar.empty(), "some are made without metal");
    const auto at_sign = [&](Anvil::Sign what) {
        for (const Anvil::SignPost& sign : bare.signs())
            if (sign.what == what) return sign.at;
        check(false, "the sign is there");
        return Vec3{};
    };
    hand.palm = hand.tip = at_sign(Anvil::Sign::Back);
    out = squeeze();
    check(is(out, "back") && bare.near_sign == Anvil::Sign::Back, "the sign on the left goes back");
    for (const Anvil::SignPost& sign : bare.signs())
        if (sign.what == Anvil::Sign::Back)
            check(sign.key == "B" && sign.text.rfind("BACK TO", 0) == 0 && sign.at.y < at_sign(Anvil::Sign::Upgrade).y + 0.2f,
                  "it's low, and says which button does the same");
    hand.grip = false, hand.palm = hand.tip = {0.7f, 0.6f, 1.4f};
    for (int i = 0; i < 200; ++i) bare.step(in);  // the last question is over
    in.back = true;
    check(is(bare.step(in), "back"), "and the button goes back from anywhere");
    in.back = false;
    bare.take("WORK picked 0");
    check(bare.bar == "{stick}", "what it's made of lies there instead of a bar");
    hand.palm = hand.tip = hand.head = {0.7f, -0.3f, 1.4f};
    check(squeeze().took[1] && bare.holding[1], "the right grip takes the hammer wherever you look at the anvil from");
    bare.take("WORK metals 1");
    hand.palm = hand.tip = at_sign(Anvil::Sign::Upgrade);
    check(is(squeeze(), "upgrade") && bare.near_sign == Anvil::Sign::Upgrade, "with enough for it, the anvil can be made better");
    bare.take("WORK upgrade 3");
    check(bare.stage == Anvil::Stage::Hammering && bare.upgrading && bare.needed == 3 && bare.bar == "{iron}" &&
              parts_lines(bare)[0].text == "TIER 2",
          "by hammering too");
    bare.take("WORK done -1");
    check(bare.stage == Anvil::Stage::Done, "till it's done");
    for (const char* text : {"GRIP TO FORGE", "REACH FOR ONE AND GRIP IT", "HIT IT", "NEXT 1/4", "WORKING 43%", "HOLD GRIP FOR THE HAMMER",
                             "GRIP HERE: UPGRADE", "GRIP HERE: WEAPONS", "IRON INGOT (12)", "BLACKSMITH'S 0/3"})
        for (const char* c = text; *c; ++c) check(glyph(*c) != nullptr, "every letter of the anvil's signs can be written");

    blocky::Bounds bounds;
    bounds.add({-1, 0, -10}), bounds.add({1, 40, 10});
    const Mat4 stood = stand_at(bounds, {1, 2, 3}, 0.4f);
    check(near(transform_point(stood, {0, 40, 0}).y, 2.2f) && std::fabs(transform_point(stood, {0, 20, 10}).x - 1) > 0.09f,
          "a weapon stands with its broad side to you, sized to fit");
    const Mat4 lying = lie_on_anvil(bounds, 0.01f, 1);
    check(near(transform_point(lying, {0, 0, 0}).y, 0) && transform_point(lying, {0, 40, 0}).y < 0.3f,
          "a hammered bar lies on the anvil, flatter than it was");
}

void test_benches() {
    using namespace hvr;
    AnvilSpot spot;
    check(parse_anvil("ANVIL 4 5 0 -0.6 -1 0 0 1 1 0 0 -0.5 0.5 -1 -0.05 1.0 0.00 SHAPE BLOCKS", spot) && spot.loads && !spot.metal &&
              near(spot.room.x1, 0.5f) && near(spot.room.shift, 0) && spot.verb == "SHAPE BLOCKS",
          "a bench tells its size, whether it works by itself, and what a grip there does");

    // Any bench: pages of things, several at once, and other motions than a hammer's.
    Anvil bench;
    Anvil::In in;
    in.can = true, in.dt = 0.011f, in.eye = {0, 0.6f, 1.2f}, in.look = {0, 0, 1};
    in.room = {-1, 1, -0.7f, 0.3f, 1, 0};
    Anvil::Hand& hand = in.hands[1];
    hand.valid = hand.free = true;
    hand.palm = hand.tip = hand.head = {0, 1.6f, 1.2f};
    const auto is = [](const Anvil::Out& out, const char* step) { return out.step && std::string(out.step) == step; };
    const auto squeeze = [&](Vec3 at) {
        hand.palm = hand.tip = hand.head = at;
        hand.grip = false;
        for (float t = 0; t < 1.1f; t += in.dt) bench.step(in);
        hand.grip = true;
        return bench.step(in);
    };
    const auto sign_at = [&](Anvil::Sign what) {
        for (const Anvil::SignPost& sign : bench.signs())
            if (sign.what == what) return sign.at;
        return Vec3{9, 9, 9};
    };
    bench.step(in);
    for (const char* line : {"WORK look 0 {log}", "WORK look 1 {chair}", "WORK way shake KINDS BREWS", "WORK hammer @0", "WORK lay 23 {}"}) bench.take(line);
    for (int i = 0; i < 23; ++i) {
        bench.take("WORK item " + std::to_string(i) + " 2 1 0 @1");
        bench.take("WORK name " + std::to_string(i) + " Thing");
        bench.take("WORK part " + std::to_string(i) + " 40 3 Any Wood\t@0");
    }
    check(bench.hammer == "{log}" && bench.choices[20].item == "{chair}" && bench.choices[3].parts[0].item == "{log}",
          "what an item looks like is only said once");
    check(bench.pages() == 3 && bench.places().size() == 10 && bench.places()[9].which == 9, "ten float there at once");
    check(!squeeze(sign_at(Anvil::Sign::Next)).step && bench.page == 1 && bench.places()[0].which == 10, "the next page is a grip away");
    squeeze(sign_at(Anvil::Sign::Previous)), squeeze(sign_at(Anvil::Sign::Previous));
    check(bench.page == 2 && bench.places().size() == 3, "and round to the last");
    Anvil::Out out = squeeze(bench.places()[1].at);
    check(is(out, "pick") && out.choice == 21, "what you grip there is the one from that page");
    bench.take("WORK picked 21");
    bench.take("WORK amount 1 13");
    check(is(squeeze(sign_at(Anvil::Sign::Amount)), "amount"), "you can make more at once");
    bench.take("WORK amount 5 13");
    check(parts_lines(bench)[1].count == "40/15" && parts_lines(bench).back().count == "5", "which takes that much more");
    check(squeeze({0, 0.2f, 0.1f}).took[1], "a grip takes the bottle");
    int blows = 0;
    const auto move = [&](const auto& path, float seconds) {
        blows = 0;
        for (float t = 0; t < seconds; t += in.dt) {
            hand.head = path(t);
            if (is(bench.step(in), "blow")) ++blows;
        }
    };
    move([](float t) { return Vec3{0, 0.5f + 0.12f * std::sin(t * 6.2831853f * 2), 0.2f}; }, 2);
    check(blows >= 3 && blows <= 5, "shaking it up and down counts once each time");
    move([](float t) { return Vec3{0, 0.5f + 0.2f * t, 0.2f}; }, 1);
    check(blows == 0, "lifting it doesn't");
    bench.take("WORK way stir KINDS BREWS");
    move([](float t) { return Vec3{0.12f * std::cos(t * 6.2831853f), 0.3f, 0.12f * std::sin(t * 6.2831853f)}; }, 3);
    check(blows >= 5 && blows <= 6, "stirring counts every half circle");
    move([](float t) { return Vec3{0.12f * std::sin(t * 6.2831853f), 0.3f, 0}; }, 3);
    check(blows <= 1, "back and forth isn't stirring");
    bench.take("WORK done 21");
    for (int i = 0; i < 135; ++i) out = bench.step(in), blows += is(out, "again") ? 100 : 0;
    check(blows >= 100 && blows < 200, "then it goes on to the next one, asked for once");
    bench.take("WORK lay 1 {}"), bench.take("WORK item 0 2 1 0 @1"), bench.take("WORK picked 0");
    bench.step(in);
    check(bench.stage == Anvil::Stage::Hammering && bench.holding[1], "with the bottle still in your hand");

    // A furnace.
    Anvil furnace;
    in.loads = true;
    in.room = {-0.5f, 0.5f, -1.05f, -0.05f, 1, 0};
    hand.metal = true;
    hand.grip = false;
    hand.palm = hand.tip = {0, 0, 0};
    check(!furnace.step(in).step, "walking by with ore in your hand puts nothing in");
    for (const char* line : {"WORK bench 1 2 0 0 Furnace", "WORK load 1 -1", "WORK good 2 3 Copper Ore\t{ore}", "WORK good 2000 1 Copper Ingot\t{bar}",
                             "WORK good 3007 12 Iron Ore\t{iron}", "WORK makes 3007 1 1 14 Iron Ingot\t{ingot}", "WORK good 4002 9 Oak Log\t{log}"})
        furnace.take(line);
    check(furnace.stage == Anvil::Stage::Idle && furnace.goods.empty(), "nothing shows till all of it is known");
    furnace.take("WORK loaded");
    check(furnace.stage == Anvil::Stage::Loading && furnace.places().size() == 4 && furnace.places()[0].at.y < Anvil::kInside &&
              furnace.places()[2].at.y > Anvil::kInside,
          "what's in it floats low over it, and what you have above that");
    hand.metal = false;
    const auto carry = [&](int which, Vec3 to) {
        hand.grip = false;
        for (const Anvil::Place& place : furnace.places())
            if (place.which == which) hand.palm = hand.tip = place.at;
        furnace.step(in);
        hand.grip = true;
        furnace.step(in);
        check(furnace.carrying[1] && furnace.gripped[1] && furnace.claims(1), "gripped, it's in your hand");
        hand.palm = hand.tip = to;
        check(!furnace.step(in).step, "and stays there while you hold it");
        hand.grip = false;
        return furnace.step(in);
    };
    out = carry(2, {0, 0.1f, 0});
    check(is(out, "put") && out.choice == 3007, "let go in the furnace, the ore is in");
    check(good_lines(furnace)[2].text == "Iron Ingot" && good_lines(furnace)[1].text == "1 make", "and you're told what it makes");
    check(!carry(2, {0, 0.9f, 0.3f}).step, "let go anywhere else, it goes back");
    out = carry(1, {0.2f, 0.8f, 0.5f});
    check(is(out, "take") && out.choice == 2000, "lifted out, the bar is yours");
    check(!carry(1, {0, 0.2f, 0.1f}).step, "put back down, it stays in");
    for (const Anvil::SignPost& sign : furnace.signs())
        if (sign.what == Anvil::Sign::Light) hand.palm = hand.tip = sign.at;
    furnace.step(in);
    hand.grip = true;
    check(is(furnace.step(in), "light"), "and its fire is lit by hand");
    furnace.take("WORK load 2 40"), furnace.take("WORK good 3 2 Copper Ore\t{ore}"), furnace.take("WORK loaded");
    check(furnace.fire == 2 && furnace.goods.size() == 1 && bench_lines(furnace.bench, furnace.done_percent)[3].count == "40%",
          "what changes by itself shows");
}

void test_hands_on() {
    using namespace hvr;
    UseAnswer said;
    check(parse_use("USE 4 2 0 0 0 0.6 0 -0.8", said) && said.id == 4 && said.hands == 2 && near(said.look[1].x, 0.6f),
          "a use answer");
    check(parse_use("USE 4 3 0 0 0 0.6 0 -0.8", said) && said.hands == 2, "a hand without a way to look has nothing");
    check(!parse_use("USE 4 2 0 0", said) && !parse_use("MOVE 4 2 none 0", said), "not one");
    parse_use("USE 4 2 0 0 0 0.6 0 -0.8", said);
    const bool none[2] = {false, false}, right[2] = {false, true}, both[2] = {true, true};
    {
        HandsOn on;
        check(!on.step(right, both, true, 1000).took[1] && !on.holding[1], "a grip at nothing keeps its usual work");
        on.step(none, both, true, 1010);
        on.take(said, 1020);
        check(on.step(none, both, true, 1030).came[1] && on.touching(1) && !on.touching(0), "the hand at the door lights up");
        const HandsOn::Out out = on.step(right, both, true, 1040);
        check(out.took[1] && !out.came[1] && on.holding[1] && on.hand == 1, "its grip grabs it");
        check(!on.press(false) && !on.press(false), "the key waits for the camera");
        int down = 0;
        while (on.hand >= 0) down += on.press(true);
        check(down == HandsOn::kTap && !on.press(true), "then it's tapped, once");
        check(!on.step(right, both, true, 1100).took[1] && on.holding[1], "holding on doesn't use it again");
        on.step(none, both, true, 1110);
        check(!on.holding[1], "let go");
        check(on.step(right, both, true, 1120).took[1], "and again");
    }
    {
        HandsOn on;
        on.take(said, 1000);
        check(!on.step(right, both, true, 1500).took[1], "an old answer doesn't count");
        on.step(none, both, true, 1510);
        on.take(said, 1520);
        check(!on.step(right, none, true, 1530).took[1], "nor does a hand with something else to hold");
        on.step(none, both, true, 1540);
        on.step(right, both, true, 1550);
        on.step(right, both, false, 1560);
        check(on.hand < 0 && !on.press(true) && on.holding[1], "a screen opening ends it, the grip still taken");
    }
    {
        HandsOn on;
        on.take(said, 1000);
        on.step(right, both, true, 1010);
        int waited = 0;
        while (!on.press(false)) ++waited;
        check(waited == HandsOn::kPatience, "a camera that never arrives doesn't hold it up for long");
        UseAnswer moved = said;
        moved.look[1] = {1, 0, 0};
        on.take(moved, 1020);
        check(near(on.look.x, 0.6f), "with the key down the camera stays");
    }
}

void test_held_moves() {
    using namespace hvr;
    {
        const HeldState plain = parse_held("weapon");
        check(plain.kind == "weapon" && !plain.mounted && !plain.gliding && !plain.shield, "plain held kind");
        const HeldState flags = parse_held("item+mounted+shield");
        check(flags.kind == "item" && flags.mounted && flags.shield && !flags.gliding, "held kind with flags");
        check(parse_held("glider+gliding").gliding, "gliding flag");
        const HeldState rower = parse_held("none+mounted+boat"), guest = parse_held("none+mounted+passenger");
        check(rower.mounted && rower.boat && !rower.passenger, "at a boat's oars");
        check(guest.mounted && guest.passenger && !guest.boat, "a guest in a boat");
        const HeldState crossbow = parse_held("crossbow+reload+empty");
        check(crossbow.reload && crossbow.empty && !plain.reload && !plain.empty, "reload flags");
        check(parse_held("").kind == "item", "an empty kind is an item");
        const HeldState hurt = parse_held("crossbow+reload+hp42.50/120.00");
        check(hurt.kind == "crossbow" && hurt.reload && near(hurt.health, 42.5f) && near(hurt.max_health, 120),
              "health along with other flags");
        check(plain.health < 0 && plain.max_health == 0, "an older plugin says nothing about health");
        check(parse_held("item+hp").health < 0 && parse_held("item+hp5").health < 0, "half a health flag is none");
    }
    check(charges("spear") && charges("staff") && charges("throw") && charges("weapon"), "held moves charge");
    check(!charges("tool") && !charges("bow") && !charges("none"), "tools and bows don't charge");
    check(thrown("spear") && thrown("throw") && !thrown("weapon"), "spears and bombs are thrown");
    const float dt = 1.0f / 90;
    {
        ChargeRelease c;
        bool fired = false;
        check(c.step(true, true, dt, 0, fired) && !fired, "a flick as the trigger goes down doesn't let go");
        for (int i = 0; i < 20; ++i) c.step(true, false, dt, 0, fired);
        check(!c.step(true, true, dt, 0, fired) && fired, "a flick after holding lets go at once");
        check(!c.step(true, false, dt, 0, fired) && !fired, "stays let go while the trigger is held");
        check(!c.step(false, false, dt, 0, fired), "trigger up");
        check(c.step(true, false, dt, 0, fired), "pressed again holds again");
    }
    {
        ChargeRelease c;
        bool fired = false;
        for (int i = 0; i < 20; ++i) c.step(true, false, dt, 3, fired);
        check(c.step(true, true, dt, 3, fired) && fired, "a throw holds on while the camera turns");
        check(c.step(true, false, dt, 3, fired) && c.step(true, false, dt, 3, fired) &&
                  c.step(true, false, dt, 3, fired),
              "for the settle frames");
        check(!c.step(true, false, dt, 3, fired), "then lets go");
    }
    {
        GripChord g;
        GripChord::Out o = g.step(true, 0, false, 0, dt);
        check(o.modifier && !o.interact, "grip down waits before interacting");
        o = g.step(false, 0, false, 0, dt);
        check(o.interact, "a tap of the grip interacts");
        int frames = 1;
        while (g.step(false, 0, false, 0, dt).interact) ++frames;
        check(frames == 4, "the tap holds interact four frames");
    }
    {
        GripChord g;
        g.step(true, 0, false, 0, dt);
        GripChord::Out o = g.step(true, 2u, false, 0, dt);
        check(o.ability == 1 && !o.interact, "grip and B is ability 2");
        for (int i = 0; i < 60; ++i) o = g.step(true, 0, false, 0, dt);
        check(!o.interact, "after a chord, holding the grip doesn't interact");
        o = g.step(false, 0, false, 0, dt);
        check(!o.interact, "nor does letting go");
    }
    {
        GripChord g;
        GripChord::Out o;
        for (int i = 0; i < 40; ++i) o = g.step(true, 0, false, 0, dt);
        check(o.interact, "holding the grip alone holds interact");
        g = GripChord{};
        g.step(true, 0, false, 0, dt);
        o = g.step(true, 0, true, 0, dt);
        check(o.pick_block, "grip and stick click picks the block");
        g = GripChord{};
        g.step(true, 0, false, 0, dt);
        check(g.step(true, 0, false, 0.9f, dt).rotate_block, "grip and a stick push rotates the block");
        check(!g.step(true, 0, false, 0.9f, dt).rotate_block, "once per push");
        g.step(true, 0, false, 0, dt);
        check(g.step(true, 0, false, -0.9f, dt).rotate_block, "again after the stick comes back");
        g.step(true, 0, false, 0, dt);
        o = g.step(true, 0, false, 0.3f, dt, false, 0.9f);
        check(o.offhand && !o.rotate_block, "grip and the stick up switches the off hand");
        check(!g.step(true, 0, false, 0, dt, false, 0.9f).offhand, "once per push");
        g.step(true, 0, false, 0, dt);
        check(g.step(true, 0, false, 0, dt, false, -0.9f).offhand, "down does too");
        check(!g.step(false, 0, false, 0, dt, false, 0).interact, "without interacting");
    }
}

void test_window_fit() {
    using namespace hvr;
    const auto is = [](WindowSize s, int w, int h) { return s.width == w && s.height == h; };
    check(is(fit_16_9(1920, 1080), 1920, 1080), "a full-screen window keeps its size");
    check(is(fit_16_9(1280, 720), 1280, 720), "a 16:9 window keeps its size");
    check(is(fit_16_9(1920, 1057), 1920, 1080), "a maximized window gets its title bar's height back");
    check(is(fit_16_9(1000, 900), 1600, 900), "a squarish window is widened");
    check(is(fit_16_9(3440, 1440), 3440, 1935), "an ultrawide window is made taller");
    check(is(fit_16_9(0, 0), 0, 0), "a minimized window stays empty");
    // The laser's spot, sent through the real cursor, comes back where it was.
    const float y = 1000.0f, real = map_point(y, 1080, 1057);
    check(real < 1057 && std::fabs(map_point(real, 1057, 1080) - y) < 0.01f, "a point survives the round trip");
}

// Random draws and state changes: drawn again after the fact, every draw has to
// see exactly what it saw the first time, and leave things as they were.
namespace batch_test {
struct State {
    uint32_t vertex_array = 0;
    hvr::UniformRange ranges[4];
    std::map<int, std::vector<uint32_t>> uniforms;
    std::string text(int draw) const {
        std::string s = std::to_string(draw) + " " + std::to_string(vertex_array);
        for (const auto& r : ranges) s += "," + std::to_string(r.buffer) + ":" + std::to_string(r.offset);
        for (const auto& [location, value] : uniforms) {
            s += ";" + std::to_string(location) + "=";
            for (uint32_t v : value) s += std::to_string(v) + "/";
        }
        return s;
    }
} state;
std::vector<std::string>* drawn = nullptr;
struct Gl {
    void vertex_array(uint32_t name) { state.vertex_array = name; }
    void range(int index, const hvr::UniformRange& range) { state.ranges[index] = range; }
    void uniform(int location, hvr::UniformKind kind, const uint32_t* value) {
        state.uniforms[location].assign(value, value + hvr::uniform_values(kind));
    }
};
}  // namespace batch_test

void test_draw_batch() {
    using namespace hvr;
    using namespace batch_test;
    std::mt19937 random(1);
    const auto pick = [&](uint32_t n) { return static_cast<uint32_t>(random() % n); };
    DrawBatch batch;
    std::vector<std::string> first, second;
    bool restored = true, taken = true;
    int runs = 0, draws = 0;
    const auto end = [&] {
        if (!batch.open()) return;
        const std::string before = state.text(0);
        drawn = &second;
        batch.replay(Gl{});
        restored &= state.text(0) == before;
        ++runs;
    };
    BatchedDraw draw;
    draw.draw = [](const BatchedDraw& d) { drawn->push_back(state.text(d.count)); };
    for (int i = 0; i < 40000; ++i) {
        const uint32_t what = pick(100);
        if (what < 40) {
            if (batch.full()) end();
            draw.count = i;
            drawn = &first;
            draw.draw(draw);
            if (!batch.open()) batch.begin(1);
            batch.add(draw);
            ++draws;
        } else if (what < 55) {
            const uint32_t now = pick(5);
            if (batch.open()) batch.vertex_array(state.vertex_array, now);
            state.vertex_array = now;
        } else if (what < 65) {
            const int index = static_cast<int>(pick(4));
            const UniformRange now{pick(4), static_cast<int64_t>(pick(4)) * 256, 256};
            if (batch.open()) batch.range(index, state.ranges[index], now);
            state.ranges[index] = now;
        } else if (what < 98) {
            const int location = static_cast<int>(pick(6));
            const UniformKind kind = location < 2 ? UniformKind::Matrix4 : UniformKind::F2;
            uint32_t value[16];
            for (uint32_t& v : value) v = pick(3);
            if (!batch.uniform(1, location, kind, value)) {
                end();
                taken &= batch.uniform(1, location, kind, value);
            }
            Gl{}.uniform(location, kind, value);
        } else {
            // Something the batch doesn't follow.
            end();
            batch.forget_uniforms(1);
            state.uniforms[static_cast<int>(pick(6))] = {99};
        }
    }
    end();
    check(first == second, "a run of draws sees the same state the second time");
    check(restored, "a run leaves everything where Hytale had it");
    check(taken, "a uniform is taken once the run has ended");
    check(runs > 0 && draws > runs * 4, "draws are put together");
}

#ifdef TEST_CALL_GUARD
volatile int32_t g_guard_flag = 0;
int g_noticed = 0;
uint32_t g_notice_id = 0;
__declspec(noinline) void guard_notice(uint32_t id) {
    ++g_noticed;
    g_notice_id = id;
    volatile double busy = std::sqrt(static_cast<double>(id) + 0.5);  // uses the registers arguments come in
    (void)busy;
}
__declspec(noinline) double guard_target(int a, double b, long long c, float d, int e, double f, const void* g) {
    return a + b * 10 + static_cast<double>(c) * 100 + d * 1000 + e * 1e4 + f * 1e5 +
           static_cast<double>(reinterpret_cast<intptr_t>(g)) * 1e6;
}

void test_call_guard() {
    using namespace hvr;
    auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    const auto* notice = reinterpret_cast<const void*>(&guard_notice);
    const auto* target = reinterpret_cast<const void*>(&guard_target);
    const size_t a = write_call_guard(code, &g_guard_flag, notice, 42, target);
    const size_t b = write_call_guard(code + kGuardBytes, nullptr, notice, 43, target);
    check(a <= kGuardBytes && b <= kGuardBytes, "a guard fits its slot");
    DWORD old = 0;
    VirtualProtect(code, 4096, PAGE_EXECUTE_READ, &old);
    const auto guarded = reinterpret_cast<decltype(&guard_target)>(code);
    const auto always = reinterpret_cast<decltype(&guard_target)>(code + kGuardBytes);
    const auto* pointer = reinterpret_cast<const void*>(static_cast<intptr_t>(7));
    const double want = guard_target(1, 2, 3, 4, 5, 6, pointer);
    check(guarded(1, 2, 3, 4, 5, 6, pointer) == want && g_noticed == 0, "a guard stays out of the way");
    g_guard_flag = 1;
    check(guarded(1, 2, 3, 4, 5, 6, pointer) == want && g_noticed == 1 && g_notice_id == 42,
          "a guard gives notice and passes every argument on");
    g_guard_flag = 0;
    check(always(1, 2, 3, 4, 5, 6, pointer) == want && g_noticed == 2 && g_notice_id == 43,
          "a guard without a flag always gives notice");
}
#endif

void test_comfort() {
    using namespace hvr;
    const float dt = 1.0f / 72;
    auto run = [&](float side, float down, float seconds, bool steering) {
        CarriedMotion m;
        float out = 0;
        for (float t = 0; t < seconds; t += dt) out = m.step(side * dt, -down * dt, 0, dt, steering);
        return out;
    };
    check(run(0, 0, 1, false) == 0, "standing still darkens nothing");
    check(run(6, 0, 0.1f, false) == 1, "knocked sideways counts fully");
    check(run(6, 0, 1, true) == 0, "walking with the stick is left to the stick");
    check(run(0, 8, 0.25f, false) == 0, "coming down from a jump doesn't count");
    check(near(run(0, 8, 1, true), 0.5f), "a long fall counts, stick or not");
    check(run(500, 0, 0.1f, false) == 0, "a teleport doesn't count");
    check(run(8, 1.5f, 1, false) == 1, "gliding counts");

    Settings s;
    check(comfort_preset(s) == Comfort::Balanced, "a new install is Balanced");
    for (Comfort preset : {Comfort::Comfortable, Comfort::Off, Comfort::Balanced}) {
        apply_comfort(s, preset);
        check(comfort_preset(parse_settings(format_settings(s))) == preset, "a preset survives saving");
    }
    check(s.wall_fade, "Balanced fades inside blocks");
    s.wall_fade = false;
    check(comfort_preset(s) == Comfort::Custom, "turning off the fade leaves the preset");
    s.wall_fade = true;
    s.vignette = 0.3f;
    check(comfort_preset(s) == Comfort::Custom, "changing one setting leaves the preset");
}

void test_wall_fade() {
    using namespace hvr;
    using Answer = WallFade::Answer;
    WallFade f;
    uint64_t now = 1000;
    check(!f.ask(0.12f, now), "the steady view's own offset asks nothing");
    check(f.ask(0.3f, now), "leaning asks");
    check(!f.ask(0.3f, now + 50) && f.ask(0.3f, now + 100), "about ten times a second");
    now += 110;
    check(f.step(0.05f, now) == 0, "an older plugin never answers, and nothing fades");
    f.answer(Answer::Near, now);
    check(!f.blocked, "near a block doesn't start a fade");
    f.answer(Answer::Block, now);
    check(near(f.step(0.06f, now), 0.5f), "eases in");
    check(f.step(0.1f, now) == 1, "all the way to black");
    f.answer(Answer::Near, now + 100);
    check(f.blocked, "near a block doesn't end one either");
    check(f.step(0.01f, now + 600) == 1, "black while the answer is fresh");
    check(near(f.step(0.06f, now + 601), 0.5f), "a stale answer fades back in");
    f.answer(Answer::Block, now + 700);
    f.ask(0.12f, now + 701);
    check(f.blocked, "still away just under where it started");
    f.ask(0.05f, now + 702);
    f.answer(Answer::Block, now + 703);
    check(!f.blocked && f.step(1, now + 703) == 0, "back at Hytale's camera is always clear");
}

void test_offhand() {
    using namespace hvr;
    OffhandSlots slots;
    check(!slots.known() && !parse_offhand("AIM none none", slots), "nothing known before the plugin says");
    check(!parse_offhand("OFFHAND x 1 a", slots) && !parse_offhand("OFFHAND 0 2 a", slots), "nor from a broken line");
    check(parse_offhand("OFFHAND 1 1 Iron Shield|Torch||", slots) && slots.names.size() == 4 && slots.active == 1 &&
              slots.shows && slots.names[0] == "Iron Shield" && slots.names[3].empty(),
          "four slots, two of them filled");
    check(next_offhand(slots) == -1, "after the last item comes none");
    slots.active = -1;
    check(next_offhand(slots) == 0, "and then the first again");
    slots.active = 0;
    check(next_offhand(slots) == 1, "and the one after it");
    check(parse_offhand("OFFHAND -1 0 |||", slots) && slots.known() && !slots.any() && !slots.shows &&
              next_offhand(slots) == -1,
          "all empty");
    check(two_lines("Iron Shield") == "Iron\nShield" && two_lines("Torch") == "Torch", "long names take two lines");

    StickRadial r;
    r.show();
    check(r.step(false, 1, 0, 5).pick < 0 && r.hover < 0, "the push that opened it chooses nothing");
    r.step(false, 0, 0, 5);
    check(r.open && r.step(false, 0, 1, 5).moved && r.hover == 0, "after the middle, a push does");
    check(r.step(false, 0, 0.5f, 5).pick < 0, "half way back it's still up");
    check(r.step(false, 0, 0, 5).pick == 0 && !r.open, "letting the stick go picks it and closes");
    r.show();
    r.step(false, 0, 0, 5);
    r.step(false, 0, 1, 5);
    check(r.step(true, 0, 1, 5).pick < 0 && !r.open, "a button closes it without picking");

    SlotTouch touch;
    const float dt = 1.0f / 72;
    int touches = 0;
    for (int i = 0; i < 72; ++i) touches += touch.step(i % 6 < 3 ? 9 : -1, false, dt) == 9;
    check(touches == 1, "a finger at a slot's edge touches it once");
    for (int i = 0; i < 36; ++i) touch.step(-1, false, dt);
    check(touch.step(9, false, dt) == 9 && touch.step(3, false, dt) == 3, "again after leaving, or on to another");
    for (int i = 0; i < 36; ++i) touch.step(-1, false, dt);
    check(touch.step(5, true, dt) == -1 && touch.step(5, false, dt) == -1, "nothing with your hands full, nor just after");
}

void test_radial() {
    using namespace hvr;
    const float dt = 1.0f / 72;
    const auto wait = [&](RadialMenu& m, float seconds, float x, float y) {
        RadialMenu::Out last;
        for (float t = 0; t < seconds; t += dt) {
            const RadialMenu::Out out = m.step(true, false, true, x, y, dt);
            if (out.opened) last.opened = true;
            last.tap |= out.tap;
        }
        return last;
    };
    check(radial_slice(0, 1, kRadialSlices, -1) == 0, "up is the first slice");
    check(radial_slice(-0.1f, 1, kRadialSlices, -1) == 0, "and so is a little left of it");
    for (int i = 0; i < kRadialSlices; ++i) {
        const float at = 2 * 3.14159265f * static_cast<float>(i) / kRadialSlices;
        check(radial_slice(std::sin(at), std::cos(at), kRadialSlices, -1) == i, "each slice is where it's drawn");
    }
    check(static_cast<int>(RadialAction::Inventory) == kRadialSlices - 1, "every action has a slice");
    check(radial_slices(kRadialUsual).size() == 9 && radial_slices(kRadialUsual).back() == RadialAction::Emotes, "the usual ones");
    check(radial_slices(1 << 3 | 1 << 11).back() == RadialAction::Inventory, "or the ones you choose");
    {
        const float edge = 3.14159265f / kRadialSlices + 0.05f;  // just past the first slice's edge
        check(radial_slice(std::sin(edge), std::cos(edge), kRadialSlices, -1) == 1, "past the edge is the next slice");
        check(radial_slice(std::sin(edge), std::cos(edge), kRadialSlices, 0) == 0, "unless you were in the first");
        check(radial_slice(std::sin(-edge), std::cos(-edge), kRadialSlices, 0) == 0, "on either side");
    }
    {
        RadialMenu m;
        check(!wait(m, 0.1f, 0, 0).tap, "a press does nothing yet");
        RadialMenu::Out out = m.step(true, false, false, 0, 0, dt);
        check(out.tap && out.pick < 0 && !out.muted, "a short one is a tap when it's let go");
    }
    {
        RadialMenu m;
        check(wait(m, 0.3f, 0, 0).opened && m.open, "holding opens it");
        check(m.step(true, false, true, 0, 1, dt).moved && m.hover == 0, "the stick points at a slice");
        check(!m.step(true, false, true, 0, 1, dt).moved, "once");
        m.step(true, false, true, 0, 0, dt);
        RadialMenu::Out out = m.step(true, false, false, 0, 0, dt);
        check(out.pick == 0 && !out.tap && !m.open, "letting go of the stick a moment early still picks");
    }
    {
        RadialMenu m;
        wait(m, 0.3f, 0, 0);
        wait(m, 0.1f, 1, 0);
        check(m.hover >= 0, "pointing at one");
        wait(m, 0.3f, 0, 0);
        check(m.hover < 0 && m.step(true, false, false, 0, 0, dt).pick < 0, "back in the middle picks nothing");
    }
    {
        RadialMenu m;
        wait(m, 0.3f, 1, 0);
        check(m.step(true, false, false, 1, 0, dt).pick >= 0, "picked with the stick still pushed");
        check(m.step(true, false, false, 1, 0, dt).muted, "that push doesn't turn you");
        check(!m.step(true, false, false, 0, 0, dt).muted && !m.step(true, false, false, 1, 0, dt).muted,
              "the next one does");
    }
    {
        RadialMenu m;
        bool opened = false;
        for (int i = 0; i < 100; ++i) opened |= m.step(true, true, true, 0, 0, dt).opened;
        check(!opened, "it doesn't open over a held trigger");
    }
    {
        RadialMenu m;
        check(m.step(false, false, true, 0, 0, dt).tap, "in menus the press acts at once");
        check(!wait(m, 0.5f, 0, 0).opened, "and holding on doesn't open it once that menu closes");
        m.step(true, false, false, 0, 0, dt);
        wait(m, 0.3f, 1, 0);
        check(m.step(false, false, true, 1, 0, dt).pick < 0 && !m.open, "a screen opening closes it, picking nothing");
    }
    {
        TypeQueue q;
        std::string typed;
        int frames = 0;
        q.add({{}, 40});
        q.add({"/", 0, 6});
        while (typed.empty() && frames < 50) {
            ++frames;
            q.step([&](const std::string& text) { typed += text; }, [](int, bool) {});
        }
        check(typed == "/" && frames >= 9, "text waits for chat to open");
    }
}

void test_text_entry() {
    using namespace hvr;
    const auto split = [](const std::string& in) {
        std::string out;
        for (const TypeStep& s : split_char_input(in.data(), in.size()))
            out += s.key ? "<" + std::to_string(s.key) + ">" : s.text;
        return out;
    };
    check(split("a") == "a" && split("\xC3\xA9") == "\xC3\xA9", "characters are typed as they are");
    check(split("abcdefgh") == "abcdefgh", "a full field without a terminator");
    check(split(std::string("a\0b", 3)) == "a", "nothing after the terminator");
    check(split("\b") == "<42>" && split("\x7F") == "<42>", "backspace");
    check(split("\n") == "<40>" && split("\r") == "<40>" && split("\r\n") == "<40>", "one Enter each");
    check(split("\n\n") == "<40><40>", "two Enters");
    check(split("\t") == "<43>" && split("\x1B") == "<41>", "tab and escape");
    check(split("\x1B[A\x1B[B") == "<82><81>" && split("\x1B[C\x1BOD") == "<79><80>", "arrows");
    check(split("\x1B[3~") == "<76>" && split("\x1B[1;5C") == "<79>", "delete, and an arrow with a modifier");
    check(split("\x1B[5~x") == "x" && split("\x1B[1") == "", "unknown and cut off sequences type nothing");
    check(split("a\bb") == "a<42>b", "order kept");
    check(split("a\xE2\x82") == "a" && split("\x01") == "", "half a character and stray control codes dropped");

    TypeQueue q;
    std::string log;
    const auto text = [&](const std::string& s) { log += s; };
    const auto key = [&](int k, bool down) { log += (down ? "+" : "-") + std::to_string(k); };
    for (TypeStep& s : split_char_input("ab\n\nc", 5)) q.add(s);
    q.step(text, key);
    check(log == "ab+40", "text, then the key goes down");
    q.step(text, key);
    check(log == "ab+40", "and is held a moment");
    q.step(text, key);
    check(log == "ab+40-40", "and let go before the next");
    for (int i = 0; i < 10; ++i) q.step(text, key);
    check(log == "ab+40-40+40-40c", "everything in order");
    q.add({{}, 42});
    q.step(text, key);
    q.add({"z", 0});
    q.clear(key);
    q.step(text, key);
    check(log == "ab+40-40+40-40c+42-42", "clearing lets go of the key and drops the rest");

    const float dt = 0.1f;
    TypingMode m;
    check(!m.step(true, true, 1, dt).muted, "nothing muted without the keyboard");
    m.open(true);
    TypingMode::Out o = m.step(false, true, 0, dt);
    check(o.muted && !o.close && m.up, "controllers muted while it's up");
    o = m.step(true, true, 0, dt);
    check(o.close && o.muted && !m.up, "back closes it");
    check(m.step(false, true, 0, dt).muted, "and the press doesn't go through");
    check(!m.step(false, false, 0, dt).muted && !m.step(false, true, 0, dt).muted, "let go, the controllers play again");
    m.open(false);
    int frames = 0;
    while (m.up && frames < 100) m.step(false, false, 1, dt), ++frames;
    check(frames >= 14 && frames <= 17, "walking off closes it");

    check(our_keyboard_event(3, 0, 3) && our_keyboard_event(0, 0, 3), "our keyboard's events");
    check(!our_keyboard_event(2, 0, 3) && !our_keyboard_event(0, 9, 3), "not an old one's or an overlay's");

    const Vec3 head{1, 1.6f, 2};
    const Screen hud = place_screen(head, {1, 0, 0}, 1.6f, 1.9f, 16.0f / 9.0f, -0.1f);
    const Mat4 pose = keyboard_pose(head, hud);
    const Vec3 at = position_of(pose), to_head = normalize(head - at);
    check(at.x > head.x + 0.3f && near(at.z, head.z), "the keyboard is toward the screen");
    check((head.y - at.y) / (at.x - head.x) > (head.y - hud.center.y + hud.height / 2) / 1.6f, "below its bottom edge");
    const Vec3 facing = transform_direction(pose, {0, 0, 1});
    check(near(facing.x, to_head.x) && near(facing.y, to_head.y) && near(facing.z, to_head.z), "facing you");

    GripChord g;
    g.step(true, 0, false, 0, dt);
    check(g.step(true, 0, false, 0, dt, true).keyboard, "grip and left stick click opens the keyboard");
    check(!g.step(false, 0, false, 0, dt).interact, "without interacting");
    check(!g.step(false, 0, false, 0, dt, true).keyboard, "not without the grip");

    check(parse_settings("key_chat = 0").key_chat == 0 && parse_settings("key_chat = 900").key_chat == 40,
          "chat key can be turned off");
}

void test_damage_buzz() {
    using namespace hvr;
    DamageBuzz d;
    uint64_t t = 1000;
    const auto next = [&](float health, float max) { return d.step(health, max, t += 80); };
    check(next(40, 100) == 0, "the first reading doesn't buzz");
    const float light = next(35, 100);
    check(light > 0.2f && light < 0.5f, "a small hit buzzes lightly");
    t += 300;
    check(next(5, 100) == 1, "a big hit buzzes fully");
    check(next(100, 100) == 0, "healing or respawning doesn't buzz");
    t += 300;
    check(next(99.5f, 100) == 0 && next(99, 100) == 0 && next(98.5f, 100) == 0, "slow ticks don't buzz");
    check(next(98.5f, 150) == 0 && next(98.5f, 150) == 0, "a higher max doesn't buzz");
    check(next(150, 150) == 0 && next(150, 100) == 0 && next(100, 100) == 0, "nor health held down by a lower one");
    check(next(80, 100) > 0, "hits after that do");
    check(next(60, 100) == 0 && next(60, 100) == 0 && next(60, 100) == 0 && next(60, 100) > 0,
          "a hit right after another waits its turn");
    t += 300;
    check(next(-1, 0) == 0 && next(20, 100) == 0, "health coming back after answers without it doesn't buzz");
    t += 5000;
    check(next(5, 100) == 0, "nor the first reading after a long gap");
    check(next(0, 100) > 0 && next(0, 100) == 0 && next(100, 100) == 0, "dying buzzes once, and respawning doesn't");
}

void test_glider() {
    using namespace hvr;
    const float dt = 1 / 72.0f;
    const Vec3 gaze{0, 0, -1}, level{0, 0.7f, -1};  // 35 degrees up
    const auto fly = [&](GliderSteer& g, Vec3 left, Vec3 right, Vec3 way, Vec3 look, float seconds) {
        GliderSteer::Out out;
        for (float t = 0; t < seconds; t += dt) out = g.step(left, right, normalize(way), normalize(way), look, dt);
        return out;
    };
    const Vec3 l{-0.25f, 1.7f, -0.3f}, r{0.25f, 1.7f, -0.3f};
    GliderSteer g;
    GliderSteer::Out out = fly(g, l, r, level, gaze, 2.5f);
    check(near(out.turn, 0) && !out.dive && !out.brake && out.ahead.z < -0.99f, "held level it flies straight on");
    out = fly(g, l, r, level, {1, 0, -0.5f}, 1);
    check(out.ahead.z < -0.99f, "looking aside doesn't steer it");
    check(fly(g, l, r - Vec3{0, 0.4f, 0}, level, gaze, 1).turn > 0.9f, "the right hand lower turns right");
    check(fly(g, l - Vec3{0, 0.4f, 0}, r, level, gaze, 1).turn < -0.9f, "the left one left");
    check(near(fly(g, l, r - Vec3{0, 0.05f, 0}, level, gaze, 1).turn, 0, 0.01f), "a little uneven is still level");
    check(fly(g, l, r, {0, 0, -1}, gaze, 1).dive, "hands pointed straight ahead dive");
    out = fly(g, l, r, level, gaze, 1);
    check(!out.dive && !out.brake && near(out.nose, 0), "back to a relaxed hold it levels out");
    const auto up = [](float degrees) {
        const float a = degrees * GliderSteer::kDegree;
        return Vec3{0, std::sin(a), -std::cos(a)};
    };
    for (const float at : {20.0f, 30.0f, 45.0f, 58.0f}) {
        fly(g, l, r, up(0), gaze, 1);
        out = fly(g, l, r, up(at), gaze, 1);
        check(!out.dive && !out.brake, "wherever you rest your hands, it flies level");
    }
    check(fly(g, l, r, up(80), gaze, 1).brake, "pulled well back it slows down");
    check(fly(g, l, r, up(120), gaze, 1).brake, "past upright too");
    check(!fly(g, l, r, up(50), gaze, 1).brake, "and flies on after");
    check(fly(g, {0, 1.7f, -0.55f}, {0, 1.7f, -0.05f}, level, {1, 0, 0}, 1).ahead.x > 0.99f, "turning your body turns it");
    check(fly(g, r, l, level, gaze, 1).ahead.z < -0.99f, "crossed hands leave it to where you look");
    GliderSteer ahead;
    check(!fly(ahead, l, r, up(0), gaze, 0.8f).dive, "opening it with your hands ahead leaves you time to take hold");
    check(fly(ahead, l, r, up(0), gaze, 3).dive, "and doesn't make that level");
    GliderSteer own;
    for (int i = 0; i < 144; ++i) out = own.step(l, r, up(0), up(0), gaze, dt, 5);
    check(!out.dive && !out.brake, "level is where you set it");

    for (const float turn : {0.0f, 0.3f, -0.6f, 1.2f, 2.9f}) {
        KeyBlend blend;
        float x = 0, y = 0;
        for (int i = 0; i < 720; ++i) {
            const MoveKeys k = blend.step(turn, dt);
            const float kx = (k.right ? 1.0f : 0.0f) - (k.left ? 1.0f : 0.0f);
            const float ky = (k.forward ? 1.0f : 0.0f) - (k.back ? 1.0f : 0.0f);
            const float size = std::sqrt(kx * kx + ky * ky);
            if (size > 0) x += kx / size, y += ky / size;
        }
        float want_x, want_y;
        rotate_stick(0, 1, turn, want_x, want_y);
        const float went = std::sqrt(x * x + y * y);
        check(went > 0 && (x * want_x + y * want_y) / went > 0.999f, "the keys average out to the way it faces");
    }
}

// Someone rowing, and Hytale's own boat going as the keys say.
struct Rower {
    hvr::Rowing row;
    hvr::BoatLaw boat;
    float t = 0, distance = 0, yaw = 0, fastest = 0;
    int splashes = 0;
    bool sprinted = false, taken[2] = {};

    // reach: how far a stroke goes each way, and period: seconds a stroke, by hand.
    void go(float seconds, float left, float right, float period, bool sprint = false, bool pull = false) {
        using namespace hvr;
        const float dt = 1 / 72.0f;
        for (float until = t + seconds; t < until; t += dt) {
            Rowing::In in;
            in.available = in.measuring = true;
            in.measured = boat.speed;
            in.sprint = sprint, in.pull = pull;
            for (int hand = 0; hand < 2; ++hand) {
                const float reach = hand == 0 ? left : right;
                // Ahead with the blade down, back with it up.
                const float angle = t / period * 6.2831853f;
                in.palm[hand] = Oar::lock(hand) +
                                Vec3{Oar::side(hand) * -0.5f, 0.02f + 0.16f * std::cos(angle) * (reach < 0 || pull ? -1.0f : 1.0f),
                                     std::fabs(reach) * std::sin(angle)};
                in.valid[hand] = in.free[hand] = true;
                in.down[hand] = reach != 0 && taken[hand];
                if (reach != 0 && !taken[hand]) in.palm[hand] = row.oars[hand].handle(hand), in.down[hand] = taken[hand] = true;
                taken[hand] = in.down[hand];
            }
            const Rowing::Out out = row.step(in, {}, false, dt);
            splashes += (out.splash[0] > 0) + (out.splash[1] > 0);
            sprinted = sprinted || out.sprint;
            boat.step(out.keys, out.sprint, dt);
            distance += boat.speed * dt;
            yaw += boat.turn * BoatLaw::kTurn * dt;
            fastest = std::fmax(fastest, boat.speed);
        }
    }
    float pace(float seconds, float left, float right, float period, bool sprint = false, bool pull = false) {
        distance = yaw = 0;
        go(seconds, left, right, period, sprint, pull);
        return distance / seconds;
    }
};

void test_leaving_a_boat() {
    using namespace hvr;
    const float dt = 1 / 72.0f;
    GetOut out;
    const auto hold = [&](bool aboard, bool down, float seconds) {
        int times = 0;
        for (float t = 0; t < seconds; t += dt) times += out.step(aboard, down, dt);
        return times;
    };
    check(hold(false, true, 0.2f) == 0 && !out.taken, "on land the button jumps");
    check(hold(true, true, 1) == 0 && !out.taken, "held since before you got in, it doesn't get you out");
    hold(true, false, 0.1f);
    check(hold(true, true, 0.2f) == 0 && out.taken, "a tap in a boat does nothing");
    hold(true, false, 0.1f);
    check(hold(true, true, 2) == 1, "holding it gets you out, once");
    check(hold(false, true, 0.5f) == 0 && out.taken, "and doesn't jump until it's let go");
    hold(false, false, 0.1f);
    hold(false, true, 0.1f);
    check(!out.taken, "then it jumps again");

    check(length(lean_from_seat({0.2f, 0, 0.3f}) - Vec3{0.2f, 0, 0.3f}) < 1e-5f, "you can lean in a boat");
    check(std::fabs(length(lean_from_seat({3, 0, -4})) - 0.5f) < 1e-4f, "but not leave the seat");
}

void test_rowing() {
    using namespace hvr;
    const float dt = 1 / 72.0f;
    {
        BoatLaw law;
        for (int i = 0; i < 72 * 3; ++i) law.step({true}, false, dt);
        check(near(law.speed, 5) && near(law.turn, 0), "Hytale's boat goes 5 ahead");
        for (int i = 0; i < 72; ++i) law.step({true}, true, dt);
        check(near(law.speed, 8.25f), "8.25 sprinting");
        for (int i = 0; i < 72 * 5; ++i) law.step({false, true, true}, false, dt);
        check(near(law.speed, -3) && near(law.turn, -1), "3 back, and it turns");
    }
    for (int oar = 0; oar < 2; ++oar) {
        Oar o;
        const Vec3 palm = Oar::lock(oar) + Vec3{Oar::side(oar) * -0.45f, 0.15f, 0.2f};
        o.follow(oar, palm);
        check(length(o.handle(oar) - palm) < 1e-3f && o.away(oar, palm) < 1e-3f, "an oar's handle goes to the hand");
        check(o.depth() > 0.9f && o.tip(oar).z < -0.3f && o.tip(oar).y < Oar::kWater, "the blade goes the other way");
        check(std::fabs(o.tip(oar).x) > 2, "out over its own side");
        check(Oar{}.depth() == 0, "an oar left alone is out of the water");
    }
    Rower calm;
    calm.go(4, 0.25f, 0.25f, 1.8f);
    const float easy = calm.pace(8, 0.25f, 0.25f, 1.8f);
    const float strayed = calm.yaw;
    std::printf("rowing: easy %.1f, turn %.2f\n", easy, strayed);
    check(easy > 3 && easy < 5.5f && std::fabs(strayed) < 0.05f, "an easy pace is Hytale's own, and straight");
    check(!calm.sprinted, "without sprinting");
    check(calm.splashes > 8, "each stroke splashes");
    const float hard = calm.pace(8, 0.33f, 0.33f, 1.1f);
    std::printf("rowing: hard %.1f\n", hard);
    check(hard > 6.5f && hard < 8.4f && calm.sprinted, "rowing harder sprints");
    Rower helped;
    helped.go(4, 0.25f, 0.25f, 1.8f, true);
    check(helped.pace(8, 0.25f, 0.25f, 1.8f, true) > easy * 1.25f, "the sprint button makes strokes count for more");
    Rower back;
    back.go(3, -0.25f, -0.25f, 1.8f);
    check(back.pace(6, -0.25f, -0.25f, 1.8f) < -1.5f, "strokes the other way go back");
    Rower pulled;
    pulled.go(3, 0.25f, 0.25f, 1.8f, false, true);
    check(pulled.pace(6, 0.25f, 0.25f, 1.8f, false, true) > 3, "with pulling to go ahead, a pull does");
    Rower one;
    one.pace(3, 0.25f, 0, 1.8f);
    std::printf("rowing: left oar alone turns %.2f in 3 s, %.1f blocks\n", one.yaw, one.distance);
    check(one.yaw > 0.6f && one.distance > 0.5f, "the left oar alone turns it right");
    one.pace(3, 0, 0.25f, 1.8f);
    check(one.yaw < -0.4f, "the right one left");
    Rower spin;
    spin.pace(4, 0.25f, -0.25f, 1.8f);
    // The strokes take turns here: one blade is down while the other is up.
    check(spin.yaw > 1 && std::fabs(spin.distance) < 4, "one ahead and one back spins it");

    // A blade held in the water stops the boat; one alone also turns it.
    Rower stop;
    stop.go(5, 0.25f, 0.25f, 1.8f);
    const auto hold = [&](Rower& r, bool left, bool right, float seconds) {
        for (float t = 0; t < seconds; t += dt) {
            Rowing::In in;
            in.available = in.measuring = true;
            in.measured = r.boat.speed;
            for (int hand = 0; hand < 2; ++hand) {
                in.valid[hand] = in.free[hand] = in.down[hand] = true;
                in.palm[hand] = Oar::lock(hand) + Vec3{Oar::side(hand) * -0.5f, (hand == 0 ? left : right) ? 0.2f : -0.1f, 0};
            }
            const Rowing::Out out = r.row.step(in, {}, false, dt);
            r.boat.step(out.keys, out.sprint, dt);
            r.yaw += r.boat.turn * BoatLaw::kTurn * dt;
        }
    };
    Rower glide = stop, veer = stop;
    hold(glide, false, false, 2);
    check(glide.boat.speed > 2, "with the blades up it glides on");
    hold(stop, true, true, 2);
    check(std::fabs(stop.boat.speed) < 0.7f, "held in the water they stop it");
    veer.yaw = 0;
    hold(veer, true, false, 1);
    check(veer.yaw < -0.15f, "one held in the water turns it to that side");

    // Letting go: it glides out, and the stick takes over.
    Rowing::In in;
    in.available = true;
    Rowing::Out out = glide.row.step(in, {}, false, dt);
    check(out.rowing, "let go, it glides on");
    MoveKeys stick;
    stick.left = true;
    out = glide.row.step(in, stick, false, dt);
    check(!out.rowing, "the stick takes the boat back");
    for (int i = 0; i < 200; ++i) out = glide.row.step(in, stick, false, dt);
    check(std::fabs(glide.row.oars[1].sweep) + std::fabs(glide.row.oars[1].pitch) > 0.05f, "and its oars row by themselves");

    // Only a grip at a handle takes it, and only while you may.
    Rowing r;
    in.valid[0] = in.free[0] = true;
    in.palm[0] = r.oars[0].handle(0) + Vec3{0, 0.05f, 0};
    r.step(in, {}, false, dt);
    check(r.reach(0) == 0, "a hand at a handle could take it");
    in.down[0] = true;
    in.available = false;
    r.step(in, {}, false, dt);
    in.available = true;
    r.step(in, {}, false, dt);
    check(r.oar_of(0) < 0 && !r.grip[0], "a grip already closed takes nothing");
    in.down[0] = false;
    r.step(in, {}, false, dt);
    in.down[0] = true;
    check(r.step(in, {}, false, dt).took[0] && r.oar_of(0) == 0 && r.grip[0], "a squeeze takes it");
    in.available = false;
    r.step(in, {}, false, dt);
    check(r.oar_of(0) < 0 && r.grip[0], "leaving the boat drops it, and the grip does nothing until it's let go");
    // Facing the stern, the left hand has the right oar.
    Rowing round;
    in = {};
    in.available = in.valid[0] = in.free[0] = true;
    in.palm[0] = round.oars[1].handle(1);
    round.step(in, {}, false, dt);
    in.down[0] = true;
    round.step(in, {}, false, dt);
    check(round.oar_of(0) == 1, "either hand takes either oar");

    BoatTurn view;
    check(view.step(true, 1) == 0 && near(view.step(true, 1.1f), 0.1f, 1e-4f), "the view turns with the boat");
    check(view.step(true, -2) == 0, "but not at a jump");
    check(near(view.step(true, -2.1f), -0.1f, 1e-4f), "and goes on after it");
    check(view.step(false, 0) == 0 && view.step(true, 0.2f) == 0, "getting in doesn't turn it");
    view.step(true, 3.1f), view.step(true, 3.1f);
    check(near(view.step(true, -3.1f), 0.0832f, 1e-3f), "all the way round");

    const Mat4 size = scale({1 / 32.0f, 1 / 32.0f, 1 / 32.0f});
    check(is_own_boat(translation({0.1f, -1.6f, 0.4f}) * rotation_y(2) * rotation_z(0.17f) * size), "your boat");
    check(!is_own_boat(translation({4, -1.6f, 0}) * size), "not another");
    check(!is_own_boat(translation({0, -1.6f, 0}) * scale({1 / 64.0f, 1 / 64.0f, 1 / 64.0f})), "nor a mob");
}

void test_hand_moves() {
    using namespace hvr;
    MoveAnswer a;
    check(parse_move("MOVE 4 3 hold 1", a) && a.id == 4 && a.touch == 3 && a.swim && a.state == MoveAnswer::State::Hold,
          "a move answer");
    check(!parse_move("MOVE 4 3 what 1", a) && !parse_move("MOVE 4", a) && !parse_move("AIM none none", a), "not others");

    const auto answer = [](int id, int touch, MoveAnswer::State state, bool swim = false) {
        MoveAnswer m;
        m.id = id, m.touch = touch, m.state = state, m.swim = swim;
        return m;
    };
    using State = MoveAnswer::State;
    const bool none[2] = {false, false}, left[2] = {true, false}, right[2] = {false, true}, both[2] = {true, true};
    {
        ClimbHands c;
        c.step(left, both, true, 1000);
        check(c.holder == -1 && !c.grip[0], "a grip in the air holds nothing");
        c.take(answer(c.next_id(), 1, State::None), 1010);
        c.step(left, both, true, 1020);
        check(c.holder == -1, "nor does one already held when it gets to a block");
        c.step(none, both, true, 1030);
        c.step(left, both, true, 1040);
        check(c.holder == 0 && c.took[0] && c.grip[0], "pressed at a block it takes hold");
        c.take(answer(1, 0, State::Lost), 1045);
        check(c.holder == 0, "an answer from before doesn't let go");
        c.take(answer(c.next_id(), 3, State::Hold), 1050);
        c.step(both, both, true, 1060);
        check(c.holder == 1 && c.grip[0], "the hand that took hold last pulls");
        c.step(left, both, true, 1070);
        check(c.holder == 0 && !c.grip[1], "and leaves you on the other");
        check(c.take(answer(c.next_id(), 1, State::Lost), 1080) && c.holder == -1 && c.grip[0],
              "a lost hold lets go, and that grip still does nothing else");
        c.step(left, both, true, 1090);
        check(c.holder == -1, "until it's pressed again");
        c.step(none, both, true, 1100);
        check(!c.grip[0], "let go");
    }
    {
        ClimbHands c;
        c.take(answer(1, 3, State::None, true), 1000);
        check(c.swim, "swimming");
        c.step(right, left, true, 1010);
        check(c.holder == -1, "a grip that holds an item doesn't take a block");
        c.step(none, both, true, 1500);
        check(!c.swim && c.touch == 0, "old answers don't count");
        c.take(answer(2, 3, State::None), 1510);
        c.step(right, both, true, 1520);
        c.step(right, both, false, 1530);
        check(c.holder == -1, "off when it can't be used");
    }
    const Vec3 ahead{0, 0, -1};
    Vec3 swum;
    for (int i = 0; i < 45; ++i) swum = swum + stroke_push({0, 0, 1.5f}, ahead, 1 / 90.0f);
    check(swum.z < -4 && swum.z > -7 && near(swum.y, 0), "pulling back swims ahead");
    check(near(length(stroke_push({0, 0, -1.5f}, ahead, 0.01f)), 0), "reaching ahead doesn't swim back");
    check(near(length(stroke_push({0, 0, 0.3f}, ahead, 0.01f)), 0), "nor do still hands");
    check(stroke_push({0, -1.5f, 0}, ahead, 0.01f).y > 0, "pushing down goes up");
    check(near(stroke_push({0, 1.5f, 0}, ahead, 0.01f).y, 0), "lifting your arms doesn't sink you");
    check(stroke_push({0, 1.5f, 0}, normalize({0, -1, -0.5f}), 0.01f).y < 0, "looking down it dives");
    check(near(climb_speed({0, -1, 0}, {}).y, 1), "pulling down takes you up as fast");
    check(climb_speed({}, {0.1f, 0, 0}).x > 0, "and toward where the view is");
    const Vec3 lean = settle_over_character({0.2f, 0.4f, 0}, kLeanReach, 0.1f);
    check(near(lean.x, 0.2f) && near(lean.y, 0.4f), "leaning stays");
    Vec3 walked{0, 0.4f, 1.5f};
    for (int i = 0; i < 180; ++i) walked = settle_over_character(walked, kLeanReach, 1 / 90.0f);
    check(near(walked.z, kLeanReach, 0.01f) && near(walked.y, 0.4f), "where you walked to in your room doesn't");
    check(near(reach_after_hold(0.5f, 0.12f, 0.1f), 0.35f) && near(reach_after_hold(0.13f, 0.12f, 0.1f), 0.12f),
          "after a hold the view eases back");
    check(near((stroke_push({1, 0, 1}, ahead, 0.01f) + stroke_push({-1, 0, 1}, ahead, 0.01f)).x, 0),
          "a breaststroke goes straight");
    check(swings_in_water({0, -1, -2}, ahead) && !swings_in_water({0, 0, 2}, ahead) && !swings_in_water({}, ahead),
          "only a flick ahead swings in water");
    Settings s;
    check(s.climb_mode == 2 && s.swim_strokes, "climbing and strokes are on by default");
    check(s.show_hands_to_others, "so is showing your arms to other players");
    check(s.stay_off_benches, "and so is staying off benches");
    s.stay_off_benches = false;
    s.climb_mode = 1, s.swim_strokes = false, s.show_hands_to_others = false;
    const Settings read = parse_settings(format_settings(s));
    check(read.climb_mode == 1 && !read.swim_strokes && !read.stay_off_benches && !read.show_hands_to_others, "and are saved");
}

void test_teleport() {
    using namespace hvr;
    using Kind = ArcAnswer::Kind;
    ArcAnswer a;
    check(parse_arc("ARC 7 ok 0.500 1.5 -1.6 -2", a) && a.id == 7 && a.kind == Kind::Land && near(a.time, 0.5f) &&
              near(a.landing.y, -1.6f) && near(a.landing.z, -2),
          "a landing is read");
    check(parse_arc("ARC 8 no 0.3", a) && a.kind == Kind::Blocked && near(a.time, 0.3f), "a blocked arc is read");
    check(parse_arc("ARC 9 walk", a) && a.kind == Kind::Walk, "walk is read");
    check(!parse_arc("ARC 9 ok 0.5 1", a) && !parse_arc("ARC", a) && !parse_arc("AIM none none", a) &&
              !parse_arc("ARC 1 ok 0.5 nan 0 0", a),
          "anything else isn't an arc");
    // The same numbers as ArcMathTest.landsOnTheFloor: both ends draw one arc.
    const Vec3 p = arc_offset({1, 0, 0}, 0.5f);
    check(near(p.x, 4) && near(p.y, -1.25f) && near(p.z, 0), "the arc has the plugin's shape");

    const float dz = 0.18f;
    const auto answer = [](int id, Kind kind) {
        ArcAnswer r;
        r.id = id;
        r.kind = kind;
        return r;
    };
    {
        TeleportStick t;
        check(t.step(false, 0, 0.25f, dz, 0).walk && t.step(false, -1, 0, dz, 10).walk, "without the plugin it walks");
        check(t.step(true, 0, 1, dz, 20).walk, "a push that began walking keeps walking");
        t.step(true, 0, 0, dz, 30);
        const auto go = t.step(true, 0, 1, dz, 40);
        check(go.ask && !go.walk, "a new push aims");
    }
    {
        TeleportStick t;
        const auto go = t.step(true, 0, 1, dz, 1000);
        int asks = 1;
        check(t.take(answer(go.id, Kind::Land), 1030) && t.showing(1040), "an answer shows the arc");
        for (uint64_t now = 1010; now < 2000; now += 10) {
            const auto o = t.step(true, 0.9f, 0.1f, dz, now);  // rolled to the side: still aiming
            check(!o.walk && !o.jump, "aiming moves nothing");
            if (o.ask) ++asks, t.take(answer(o.id, Kind::Land), now);
        }
        check(asks >= 10 && asks <= 15, "asks 10 to 15 times a second");
        check(t.step(true, 0, 0.1f, dz, 2000).jump, "letting go jumps");
        check(!t.step(true, 0, 0, dz, 2010).jump, "once");
        const auto again = t.step(true, 0, 1, dz, 2020);
        check(!t.take(answer(again.id - 1, Kind::Land), 2030) && !t.showing(2030), "an old push's answer is ignored");
        t.take(answer(again.id, Kind::Blocked), 2040);
        check(!t.step(true, 0, 0, dz, 2050).jump, "no jump where you can't land");
        const auto third = t.step(true, 0, 1, dz, 3000);
        t.take(answer(third.id, Kind::Land), 3010);
        check(!t.step(true, 0, -0.9f, dz, 3020).jump && !t.step(true, 0, 0, dz, 3030).jump, "pulling back cancels");
        const auto fourth = t.step(true, 0, 1, dz, 4000);
        t.take(answer(fourth.id, Kind::Land), 4010);
        const auto late = t.step(true, 0, 1, dz, 4600);
        check(!late.walk && !t.showing(4600) && !t.step(true, 0, 0, dz, 4610).jump, "a stale answer isn't jumped to");
        const auto fifth = t.step(true, 0, 1, dz, 5000);
        t.take(answer(fifth.id, Kind::Land), 5010);
        const auto menu = t.step(false, 0, 1, dz, 5020);
        check(!menu.jump && !menu.walk && !t.step(false, 0, 0, dz, 5030).jump, "a menu opening cancels");
    }
    {
        TeleportStick t;
        check(!t.step(true, 1, 0, dz, 0).ask && !t.step(true, 0, -1, dz, 10).walk, "sideways and back do nothing");
        const auto go = t.step(true, 0, 1, dz, 20);
        t.take(answer(go.id, Kind::Walk), 50);
        check(t.step(true, 0, 1, dz, 60).walk, "swimming, it walks");
        t.step(true, 0, 0, dz, 70);
        check(t.step(true, 0, 1, dz, 80).ask, "and the next push asks again");
        t.jump_failed();
        t.step(true, 0, 0, dz, 90);
        check(t.step(true, 0, 1, dz, 100).walk, "it walks once jumping has failed");
    }
    {
        // An older plugin never answers.
        TeleportStick t;
        uint64_t now = 0;
        for (int push = 0; push < 2; ++push) {
            check(!t.step(true, 0, 1, dz, now).walk, "the first pushes wait");
            check(t.step(true, 0, 1, dz, now + 600).walk, "then walk");
            t.step(true, 0, 0, dz, now + 700);
            now += 1000;
        }
        check(t.step(true, 0, 0.3f, dz, now).walk, "after two, it walks at once");
        t.step(true, 0, 0, dz, now + 10);
        t.forget_plugin();
        check(t.step(true, 0, 1, dz, now + 20).ask, "a new connection gets another try");
    }
    Settings s;
    check(s.move_mode == 0, "teleporting is off by default");
    s.move_mode = 1;
    check(parse_settings(format_settings(s)).move_mode == 1, "and is saved");
    s.move_mode = 9;
    clamp(s);
    check(s.move_mode == 1, "and clamped");
}

bool read_model(hvr::blocky::Model& model, const std::string& text) { return model.parse(text.data(), text.size()); }

// A box part of a model, with its children.
std::string box_part(const char* name, hvr::Vec3 at, hvr::Vec3 offset, hvr::Vec3 size, const std::string& children = "") {
    char text[600];
    const char* faces = R"("front":{"offset":{"x":0,"y":0},"angle":0},"back":{"offset":{"x":0,"y":0},"angle":0},"left":{"offset":{"x":0,"y":0},"angle":0},"right":{"offset":{"x":0,"y":0},"angle":0},"top":{"offset":{"x":0,"y":0},"angle":0},"bottom":{"offset":{"x":0,"y":0},"angle":0})";
    std::snprintf(text, sizeof(text),
                  R"("name":"%s","position":{"x":%g,"y":%g,"z":%g},"orientation":{"x":0,"y":0,"z":0,"w":1},"shape":{"type":"box","offset":{"x":%g,"y":%g,"z":%g},"stretch":{"x":1,"y":1,"z":1},"settings":{"size":{"x":%g,"y":%g,"z":%g}},"textureLayout":{)",
                  name, at.x, at.y, at.z, offset.x, offset.y, offset.z, size.x, size.y, size.z);
    return "{" + std::string(text) + faces + "}},\"children\":[" + children + "]}";
}

std::string attachment(const char* name, hvr::Vec3 at, const std::string& children) {
    char text[200];
    std::snprintf(text, sizeof(text),
                  R"({"name":"%s","position":{"x":%g,"y":%g,"z":%g},"shape":{"type":"none"},"children":[)", name, at.x,
                  at.y, at.z);
    return text + children + "]}";
}

hvr::held::HeldItem make_item(const char* kind, const std::string& nodes) {
    hvr::held::HeldItem item;
    item.info.kind = kind;
    check(read_model(item.model, R"({"nodes":[)" + nodes + "]}"), "a model reads");
    item.width = item.height = 64;
    item.settle(8.0f / 7.0f);
    return item;
}

hvr::blocky::Bounds posed(const hvr::held::HeldItem& item, const hvr::held::ItemState& state = {}) {
    std::vector<hvr::blocky::Vertex> mesh;
    hvr::held::pose_item(item, state, mesh);
    return hvr::blocky::bounds_of(mesh);
}

void test_item_models() {
    using namespace hvr;
    // A child sits from the middle of its parent's shape, wherever that is.
    {
        blocky::Model model;
        check(read_model(model, R"({"nodes":[)" + box_part("A", {0, 0, 0}, {0, 10, 0}, {2, 2, 2},
                                                     box_part("B", {0, 5, 0}, {0, 0, 0}, {2, 2, 2})) + "]}"),
              "a nested model reads");
        const auto frames = blocky::part_frames(model, {});
        check(frames.size() == 2 && near(position_of(frames[1]).y, 15), "a child is placed from its parent's shape");
        blocky::Model bad;
        check(!read_model(bad, "not a model") && !read_model(bad, "[]"), "a broken model is refused");
    }
    // A boat's oars, drawn longer: from your hand to the water, whichever way
    // the model has them turned.
    {
        blocky::Model boat;
        check(read_model(boat, R"({"nodes":[)" +
                                   attachment("Oar_L_Control", {26, 32, 0},
                                              attachment("Oar_L", {0, 0, 0},
                                                         box_part("Shaft", {17, 0, 0}, {0, 0, 0}, {54, 3, 3}) + "," +
                                                             box_part("Blade", {44, 0, 0}, {0, 0, 0}, {10, 3, 13}))) +
                                   "," +
                                   attachment("Oar_R_Control", {-26, 32, 0},
                                              attachment("Oar_R", {0, 0, 0},
                                                         box_part("Shaft", {-17, 0, 0}, {0, 0, 0}, {54, 3, 3}) + "," +
                                                             box_part("Blade", {-44, 0, 0}, {0, 0, 0}, {10, 3, 13}))) +
                                   "]}"),
              "a boat reads");
        for (int oar = 0; oar < 2; ++oar) {
            std::vector<blocky::Vertex> mesh;
            check(build_oar(boat, oar, 64, 64, mesh), "its oars are found");
            const blocky::Bounds b = blocky::bounds_of(mesh);
            check(near(b.low.x, -Oar::kHandleEnd, 0.02f) && b.high.x > Oar::kBlade * 0.98f && b.high.x < Oar::kBlade * 1.05f,
                  "from the handle's end to the blade's tip");
            Oar held;
            held.sweep = 0.4f, held.pitch = 0.2f;
            const Mat4 frame = oar_frame(held, oar);
            check(length(transform_point(frame, {-held.grip, 0, 0}) - held.handle(oar)) < 1e-3f, "the handle is in the hand");
            float nearest = 9;
            for (const blocky::Vertex& v : mesh)
                nearest = std::fmin(nearest, length(transform_point(frame, {v.x, v.y, v.z}) - held.tip(oar)));
            check(nearest < 0.25f, "and the blade where it pushes the water");
        }
        blocky::Model none;
        std::vector<blocky::Vertex> mesh;
        check(read_model(none, R"({"nodes":[)" + box_part("Hull", {0, 0, 0}, {0, 0, 0}, {40, 10, 60}) + "]}") &&
                  !build_oar(none, 0, 64, 64, mesh),
              "a boat without oars has none");
    }
    // A sword is held where its model says, blade up out of the fist.
    {
        const held::HeldItem sword =
            make_item("weapon", attachment("R-Attachment", {3, 20, 1}, box_part("Blade", {0, 0, 0}, {0, 20, 0}, {4, 60, 4})));
        const blocky::Bounds b = posed(sword);
        check(!sword.rests && !sword.aimed, "a sword goes through the fist");
        check(near(b.low.y, -10) && near(b.high.y, 50) && near(b.center().x, 0) && near(b.center().z, 0),
              "by the grip in its model");
        check(near(sword.reach, 50) && near(sword.tail, 10), "with its reach and tail measured");
        check(near(sword.fist, 1) && held::parts_through_hand(sword, 8.0f / 7.0f) == 0, "inside closed fingers");
        const held::HeldItem thick =
            make_item("tool", attachment("R-Attachment", {0, 0, 0}, box_part("Handle", {0, 0, 0}, {0, 0, 0}, {15, 60, 15})));
        check(thick.fist > 1.2f && held::parts_through_hand(thick, 8.0f / 7.0f) == 0, "the hand opens around a thick handle");
    }
    // With no grip of its own a thing stands on the hand; a mod can say where instead.
    {
        const std::string rock = box_part("Rock", {0, 8, 0}, {0, 0, 0}, {16, 16, 16});
        const held::HeldItem item = make_item("item", rock);
        check(item.rests && near(posed(item).low.y, item.fist_top), "a rock rests on top of the hand");
        held::HeldItem modded;
        check(modded.info.parse(R"({"id":"M","kind":"item","model":"m","scale":2,"vr":{"Grip":{"Position":[0,8,0]},"RestsOnHand":false}})") &&
                  modded.info.vr.has_grip && modded.info.vr.rest == 0,
              "a mod's own grip reads");
        check(read_model(modded.model, R"({"nodes":[)" + rock + "]}"), "and its model");
        modded.settle(8.0f / 7.0f);
        check(!modded.rests && near(posed(modded).center().y, 0) && near(posed(modded).high.y, 16), "and is used");
    }
    // A model's own grip can leave it beside the hand: then it's brought there.
    {
        const std::string skewer = box_part("Stick", {20, 0, -2}, {0, 0, 0}, {2, 44, 2}) + "," +
                                   box_part("Meat", {20, 12, -2}, {0, 0, 0}, {16, 14, 16});
        const held::HeldItem kebab = make_item("food", attachment("R-Attachment", {0, 0, 0}, skewer));
        const blocky::Bounds b = posed(kebab);
        check(!kebab.rests && near(b.center().x, 0) && std::fabs(b.center().z) < 2, "a skewer is held by its stick");
        check(b.low.y < -7 && b.low.y > -12 && near(kebab.regrip.x, -20), "near its lower end");
        const held::HeldItem trapdoor =
            make_item("block", attachment("R-Attachment", {0, 0, 0}, box_part("Board", {0, 18, 0}, {0, 0, 0}, {32, 6, 32})));
        check(trapdoor.rests && near(posed(trapdoor).low.y, trapdoor.fist_top) && near(trapdoor.regrip.x, 0),
              "a board over the hand comes down on it");
        const held::HeldItem sign =
            make_item("block", attachment("R-Attachment", {0, 0, 0}, box_part("Board", {0, 0, 20}, {0, 0, 0}, {32, 24, 4})));
        check(sign.regrip.z < -8 && near(posed(sign).center().y, 0), "one ahead of it comes back against it");
        const held::HeldItem lump =
            make_item("item", attachment("R-Attachment", {0, 0, 0}, box_part("Lump", {40, 0, 0}, {0, 0, 0}, {16, 16, 16})));
        check(lump.rests && near(posed(lump).center().x, 0) && near(posed(lump).low.y, lump.fist_top), "anything else stands on it");
        const held::HeldItem fish =
            make_item("item", attachment("R-Attachment", {0, 0, 0},
                                         box_part("Body", {0, 20, 0}, {0, 0, 0}, {4, 6, 20}) + "," +
                                             box_part("Tail", {0, 20, -12}, {0, 0, 0}, {2, 14, 4})));
        check(fish.rests && near(posed(fish).center().z, -2), "a fish lies on it, not by its tail");
        // Sheets face along any axis: this one is a stick only from the side.
        const std::string sheet = R"({"name": "Stick", "position": {"x": 14, "y": 0, "z": -1},
            "orientation": {"x": 0, "y": 0, "z": 0, "w": 1}, "shape": {"type": "quad", "offset": {"x": 0, "y": 0, "z": 0},
            "stretch": {"x": 1, "y": 1, "z": 1}, "visible": true, "settings": {"size": {"x": 40, "y": 44}, "normal": "+X"},
            "textureLayout": {"front": {"offset": {"x": 0, "y": 0}, "mirror": {"x": false, "y": false}, "angle": 0}}},
            "children": []})";
        const held::HeldItem banner = make_item("item", attachment("R-Attachment", {0, 0, 0}, sheet));
        check(near(posed(banner).center().x, 0) && banner.rests, "a sheet seen edge on isn't a stick");
        // A pickaxe's own grip is near the end of its handle.
        const std::string handle = box_part("Handle", {0, 17, 0}, {0, 0, 0}, {4, 68, 4});
        const auto tool = [&](const char* set, float head_y) {
            held::HeldItem item = make_item("tool", attachment("R-Attachment", {0, 0, 0}, handle + "," +
                                                               box_part("Head", {0, head_y, 0}, {0, 0, 0}, {8, 10, 50})));
            item.info.set = set;
            item.settle(8.0f / 7.0f);
            return item;
        };
        const held::HeldItem pickaxe = tool("Pickaxe", 44);
        check(near(pickaxe.raised.y, -11) && near(pickaxe.tail, 28), "a pickaxe is held higher up, with room for both hands");
        check(near(tool("Sword", 44).raised.y, 0), "a sword at its hilt");
        const float low_head = tool("Pickaxe", 20).raised.y;
        check(low_head < 0 && low_head > -6, "and never on its head");
        const held::HeldItem axe =
            make_item("tool", attachment("R-Attachment", {0, 0, 0}, box_part("Handle", {0, 10, 0}, {0, 0, 0}, {4, 60, 4})));
        check(length(axe.regrip) < 0.01f, "what's already in the hand stays");
    }
    // A plain block, from its faces.
    {
        held::HeldItem block;
        check(block.info.parse(R"({"id":"Rock_Stone","kind":"block","cube":["a","a","a","a","b","b"]})") && block.info.has_cube,
              "a block's faces read");
        block.settle(8.0f / 7.0f);
        const blocky::Bounds b = posed(block);
        check(block.rests && near(b.low.y, block.fist_top) && b.extent().y <= 24.01f, "a block sits on the hand");
        held::ItemInfo none;
        check(none.parse("{}") && !none.drawable() && !none.parse("nonsense"), "an empty hand has nothing to draw");
    }
    // An open glider: each bar goes to its hand.
    {
        const held::HeldItem glider = make_item(
            "glider", attachment("R-Attachment", {0, 0, 0},
                                 box_part("L-Glider-Handle", {20, 0, 0}, {0, 0, 0}, {2, 2, 12}) + "," +
                                     box_part("R-Glider-Handle", {-20, 0, 0}, {0, 0, 0}, {2, 2, 12})));
        Vec3 left, right, ahead;
        check(glider.glider && held::glider_bars(glider, left, right, &ahead) && left.x > 0 && right.x < 0 && ahead.z > 0.9f,
              "a glider has a bar for each hand");
        // Standing space: right is +x and ahead -z.
        const float unit = 0.01f;
        const Mat4 placed = held::glider_pose({-0.2f, 1.6f, -0.3f}, {0.2f, 1.6f, -0.3f}, {0, 1, 0}, left, right, unit);
        check(length(transform_point(placed, left) - Vec3{-0.2f, 1.6f, -0.3f}) < 1e-3f &&
                  length(transform_point(placed, right) - Vec3{0.2f, 1.6f, -0.3f}) < 1e-3f,
              "which land in the hands");
        check(transform_direction(placed, ahead).z < 0 && transform_direction(placed, {0, 1, 0}).y > 0, "facing ahead, right way up");
        const Mat4 fist = held::fist_on_bar({1, 2, 3}, {0, 0, -1}, {0, 1, 0});
        check(length(position_of(fist) - Vec3{1, 2, 3}) < 1e-4f && near(fist.at(2, 1), -1) &&
                  near(dot(cross({fist.at(0, 0), fist.at(1, 0), fist.at(2, 0)}, {fist.at(0, 1), fist.at(1, 1), fist.at(2, 1)}),
                           {fist.at(0, 2), fist.at(1, 2), fist.at(2, 2)}), 1),
              "a fist closes around a bar without mirroring");
    }
    // Items turned around from the menu are kept apart from Hytale's own drawings.
    std::string fixes;
    const int key = item_fix_key("Weapon_Sword_Iron");
    set_item_fix(fixes, 1234, 1);
    set_item_fix(fixes, key, 2);
    check(key >= 1000000000 && item_fix(fixes, 1234) == 1 && item_fix(fixes, key) == 2, "each item keeps its own turn");
    set_item_fix(fixes, key, 0);
    check(item_fix(fixes, key) == 0 && item_fix(fixes, 1234) == 1, "and can go back");
}

void test_wrist() {
    using namespace hvr;
    const HeldState held = parse_held("weapon+hp42.30/100.00+stamina7.5/10.0+mana40.0/100.0+time875");
    const WristFace face = wrist_face(held);
    check(face.health == 43 && face.stamina == 8 && face.mana == 40 && face.minutes == 870 && !face.empty(), "the plugin's numbers reach the wrist");
    check(face.stamina_bar == 42 && face.mana_bar == 23 && !face.low(), "and fill the bars");
    check(wrist_face(parse_held("weapon+hp0.20/100.00")).health == 1 && wrist_face(parse_held("weapon+hp20.00/100.00")).low(),
          "the last bit of health still shows, in red");
    check(wrist_face(parse_held("weapon")).empty() && wrist_face(parse_held("weapon+stamina/10+mana/100+hp/+time")).empty() &&
              draw_wrist({}).rgba.empty(), "nothing from an older plugin or a broken flag");
    check(clock_text(870) == "2:30 PM" && clock_text(0) == "12:00 AM" && clock_text(725) == "12:05 PM", "the time reads like a clock");
    const AmmoPicture full = draw_wrist(face), old = draw_wrist(wrist_face(parse_held("weapon+hp10.00/100.00")));
    check(full.width == old.width && full.height > old.height && full.rgba.size() == static_cast<size_t>(full.width * full.height * 4),
          "it's only as tall as what it knows");
    check(draw_wrist(wrist_face(parse_held("weapon+hp5000/5000"))).width == full.width, "a big number doesn't change its size");

    // Your head looking ahead and down, level with x to the right.
    const Mat4 head = translation({0, 1.6f, 0}) * rotation_x(-0.9f);
    const Vec3 eye = position_of(head);
    // A forearm across your chest, fingers to the other side, palm down.
    const auto watch = [](bool left) {
        const float s = left ? 1.0f : -1.0f;
        Mat4 m;
        const Vec3 columns[4] = {{0, -s, 0}, {0, 0, 1}, {-s, 0, 0}, {0.02f * s, 1.25f, -0.28f}};  // thumb toward you
        for (int c = 0; c < 4; ++c) m.at(0, c) = columns[c].x, m.at(1, c) = columns[c].y, m.at(2, c) = columns[c].z;
        return m;
    };
    for (bool left : {true, false}) {
        const WristSpot wrist = wrist_spot(watch(left), left, 0.0125f);
        check(wrist.out.y > 0.99f && (wrist.at.x < 0) == left, "the back of the wrist is up, behind the hand");
        WristLook look;
        check(look.step(wrist, head, true, 0.05f) == 0, "a glance doesn't bring it up");
        for (int i = 0; i < 20; ++i) look.step(wrist, head, true, 0.05f);
        check(look.shown == 1, "a look does");
        check(look.step(wrist, head, false, 0.01f) == 0, "a menu takes it away at once");
        // Holding a controller at rest, thumb up, it's turned away.
        const WristSpot rest = wrist_spot(translation({left ? -0.2f : 0.2f, 1.2f, -0.3f}), left, 0.0125f);
        for (int i = 0; i < 20; ++i) look.step(rest, head, true, 0.05f);
        check(look.shown == 0, "hands at rest don't show it");
    }

    // Facing you, right way up, on the wrist.
    const WristSpot wrist = wrist_spot(watch(true), true, 0.0125f);
    const Mat4 place = wrist_place(wrist, head, 0.11f, full);
    check(length(position_of(place) - wrist.at) < 1e-5f && near(dot(transform_direction(place, {1, 0, 0}), transform_direction(head, {0, 1, 0})), 0) &&
              dot(transform_direction(place, {0, 1, 0}), transform_direction(head, {0, 1, 0})) > 0 &&
              dot(transform_direction(place, {0, 0, 1}), eye - wrist.at) > 0, "it sits on the wrist and faces you");
    // The hotbar, 13 cm over the controller.
    const Vec3 controller = transform_point(watch(true), {0, 0.025f, -0.07f});
    const auto bar = [&](Vec3 at) { return label_place(at, {0, 0, -1}, {0.25f, 0.05f, 1}, eye); };
    check(in_the_way(bar(controller + Vec3{0, 0.13f, 0}), place, eye), "in the watch pose the hotbar would cover it");
    check(!in_the_way(bar(controller + Vec3{0, 0.13f, -0.3f}), place, eye) &&
              !in_the_way(bar(controller + Vec3{0.4f, 0.13f, 0}), place, eye), "further off it doesn't");
    check(!in_the_way(bar(eye + Vec3{0, 0.1f, 0.1f}), place, eye), "nor behind you");
    const Settings saved = parse_settings("wrist_display = false\nhud_bottom = 1\nwrist_width = 9\n");
    check(!saved.wrist_display && saved.hud_bottom == 1 && near(saved.wrist_width, 0.2f), "its settings are kept");
    check(parse_settings("hotbar_off_hud = true\n").hud_bottom == 0 && parse_settings("hud_bottom = 7\n").hud_bottom == 2,
          "the whole HUD shows unless you say otherwise");
    // Without the hotbar alone, the cut ends between its slots and the health bar.
    const Settings d;
    const float cut = 1080 * (1 - d.hotbar_bottom + kHotbarPart * (d.hotbar_bottom - d.hotbar_top));
    check(cut > 114 && cut < 116, "the health bar stays whole");
}

void test_ammo() {
    using namespace hvr;
    const auto text = [](const char* held) { return ammo_text(parse_held(held)); };
    check(text("crossbow+reload+ammo5/6+spare24+hp10.00/100.00") == "5/6", "what's loaded, not what's in your bag");
    check(text("crossbow+creative+ammo5/6+spare*") == "5/6", "in Creative too, where it still empties");
    check(text("crossbow+reload+empty+ammo0/6+spare24") == "0/6", "an empty one says so");
    check(text("bow+spare24") == "24" && text("gun+spare0") == "0" && text("gun+creative+spare*") == "*",
          "bows and rifles shoot from your bag");
    check(text("gun").empty() && text("crossbow+reload").empty() && text("bow+spare+ammo+ammo/6").empty(),
          "no count from an older plugin or a broken flag");
    check(parse_held("bow+spare24+hp5.00/10.00").max_health == 10, "health still comes through");
    const auto out = [](const char* held) { return ammo_out(parse_held(held)); };
    check(out("crossbow+ammo0/6+spare24") && out("gun+spare0"), "red when it can't shoot");
    check(!out("crossbow+ammo1/6+spare0") && !out("gun+spare*") && !out("gun+spare1"), "not while it can");

    const AmmoPicture one = draw_ammo("1", false), more = draw_ammo("5/24", false), red = draw_ammo("1", true);
    check(one.width > 0 && one.height > 0 && more.width > one.width && more.height == one.height,
          "the picture is as wide as its text");
    check(draw_ammo("", false).rgba.empty(), "no text, no picture");
    check(draw_ammo("RELOAD", false).width == draw_ammo("000000", false).width, "every letter of the reload label is drawn");
    // How far right the bright middle of a row is, bottom row first, and how much of it.
    const auto row = [](const AmmoPicture& p, float up, int channel) {
        const int y = static_cast<int>(up * static_cast<float>(p.height));
        int lit = 0;
        for (int x = 0; x < p.width; ++x) lit += p.rgba[static_cast<size_t>((y * p.width + x) * 4 + channel)] > 150;
        return lit;
    };
    int foot = 0, head = 0;
    for (float up = 0.1f; up < 0.45f; up += 0.02f) foot = std::max(foot, row(one, up, 0)), head = std::max(head, row(one, 1 - up, 0));
    check(foot > head && head > 0, "the right way up");
    check(row(one, 0.5f, 2) > 0 && row(red, 0.5f, 2) == 0 && row(red, 0.5f, 0) > 0, "red when out");
    bool premultiplied = true;
    for (size_t i = 0; i < more.rgba.size(); i += 4)
        for (int c = 0; c < 3; ++c) premultiplied = premultiplied && more.rgba[i + c] <= more.rgba[i + 3];
    check(premultiplied, "premultiplied");

    // Held out ahead at chest height, in either hand.
    const Vec3 palm{0.2f, 1.2f, -0.4f}, eye{0, 1.6f, 0};
    for (bool right : {true, false}) {
        const Mat4 m = ammo_place(palm, {0, 0, -1}, {0, 1, 0}, right, eye, more);
        const Vec3 center = position_of(m);
        check(right ? center.x < palm.x - 0.05f : center.x > palm.x + 0.05f, "on your body's side of the hand");
        check(near(dot(normalize(transform_direction(m, {0, 0, 1})), normalize(eye - center)), 1), "faces you");
        check(transform_direction(m, {0, 1, 0}).y > 0, "upright");
    }
    // Straight up at your eye, and up along the weapon: still a proper panel.
    const Mat4 odd = ammo_place(palm, {0, 1, 0}, {0, 1, 0}, true, palm + Vec3{-0.075f, 1.0f, 0}, more);
    bool finite = true;
    for (float value : odd.m) finite = finite && std::isfinite(value);
    check(finite && length(transform_direction(odd, {1, 0, 0})) > 0.01f, "never collapses");
}

void test_two_hands() {
    using namespace hvr;
    // Taking hold where the item already points doesn't move it; from there it
    // follows the other hand about the main one.
    {
        const Vec3 fist{0, 0, 0}, held{0, -0.05f, 0.3f};
        const Mat4 item = translation({1, 1, 1}) * rotation_y(0.4f);
        const Vec3 other = transform_point(item, held);
        const Mat4 same = point_with_both(item, fist, held, other, 1);
        check(near(length(transform_direction(same, {0, 0, 1}) - transform_direction(item, {0, 0, 1})), 0),
              "taking hold doesn't turn the item");
        const Vec3 moved = other + Vec3{0.05f, 0.1f, 0};
        const Mat4 turned = point_with_both(item, fist, held, moved, 1);
        const Vec3 to = normalize(moved - Vec3{1, 1, 1}), at = normalize(transform_point(turned, held) - Vec3{1, 1, 1});
        check(dot(to, at) > 0.99999f, "both hands point it");
        check(near(length(position_of(turned) - Vec3{1, 1, 1}), 0), "and it stays in the main hand");
        const Mat4 left = point_with_both(item, fist, held, moved, 0);
        check(near(length(transform_direction(left, {0, 0, 1}) - transform_direction(item, {0, 0, 1})), 0), "or not at all");
    }
    check(two_hand_weight(0.05f) == 0 && two_hand_weight(0.2f) == 1, "hands side by side don't steer");
    // A tremble is smaller after steadying, and a real turn gets there.
    {
        SteadyAim aim;
        float most = 0;
        for (int i = 0; i < 200; ++i) {
            const float shake = (i % 2 ? 0.004f : -0.004f);
            const Vec3 out = aim.step(normalize({shake, 0, 1}), 1.0f / 72);
            if (i > 50) most = std::max(most, std::fabs(out.x));
        }
        check(most < 0.0025f, "a tremble is steadied");
        const Vec3 far = normalize({1, 0, 1});
        for (int i = 0; i < 15; ++i) aim.step(far, 1.0f / 72);
        check(dot(aim.way, far) > 0.9999f, "a turn isn't held back");
    }
    // The grip button belongs to the item from the press until it's let go.
    {
        GrabButton grab;
        check(!grab.step(true, false) && !grab.step(true, true), "a grip held before it got there still crouches");
        grab.step(false, true);
        check(grab.step(true, true) && grab.took, "a press on the item takes hold");
        check(grab.step(true, false) && !grab.took, "and keeps the button");
        check(!grab.step(false, false), "until it's let go");
    }
    // Each item keeps its own places.
    {
        std::string edits;
        GripEdit a, b;
        a.grip = {0, 1.5f, -2}, a.tilt = 12, a.second = GripEdit::Always, a.second_at = {1, 2, 3}, a.second_longer = 4;
        b.spot = {0, 0, -5};
        set_grip_edit(edits, 1234, a), set_grip_edit(edits, 234, b);
        const GripEdit back = grip_edit(edits, 1234), other = grip_edit(edits, 234);
        check(near(back.grip.z, -2) && near(back.tilt, 12) && back.second == GripEdit::Always && near(back.second_at.y, 2) &&
                  near(back.second_longer, 4),
              "an item's grips are kept");
        check(near(other.spot.z, -5) && other.second == GripEdit::Auto, "apart from another's");
        check(grip_edit(edits, 34).empty() && grip_edit("junk,5:", 5).empty(), "and others have none");
        Settings s;
        s.item_grips = edits;
        check(parse_settings(format_settings(s)).item_grips == edits, "and are saved");
        set_grip_edit(edits, 1234, GripEdit{});
        check(grip_edit(edits, 1234).empty() && !grip_edit(edits, 234).empty(), "putting one back leaves the rest");
    }
    // A grip moved before items were brought to the hand leaves the item where it was put.
    {
        const std::string old = "1157136539:25.8/-21.3/-2.0/0.0/0/0.0/0.0/0.0/0.0/0.0/0.0/0.0";
        const GripEdit was = grip_edit(old, 1157136539), now = keep_place(was, {-26, 16, 1}, {});
        check(was.since == 0 && near(now.grip.x, -0.2f) && near(now.grip.y, -5.3f) && near(now.grip.z, -1), "an old grip is carried over");
        std::string edits = old;
        set_grip_edit(edits, 1157136539, now);
        const GripEdit again = keep_place(grip_edit(edits, 1157136539), {-26, 16, 1}, {});
        check(again.since == 2 && near(again.grip.x, -0.2f), "once");
        GripEdit tilted;
        tilted.tilt = 10, tilted.since = 0;
        check(near(keep_place(tilted, {-26, 16, 1}, {}).grip.x, 0), "and one only tilted goes to the hand");
        GripEdit newer;
        newer.grip = {0, 5, 0}, newer.since = 1;
        check(near(keep_place(newer, {-26, 16, 1}, {0, -10, 0}).grip.y, -5), "one made in between only takes the handle's move");
    }
    // The other hand goes under a gun's front, clear of its magazine.
    {
        const std::string gun = attachment("R-Attachment", {0, 0, 0},
                                           box_part("Body", {0, 8, 25}, {0, 0, 0}, {6, 8, 70}) + "," +
                                               box_part("Magazine", {0, -5, 24}, {0, 0, 0}, {5, 18, 12}));
        const held::HeldItem rifle = make_item("gun", gun);
        check(rifle.has_second && rifle.second_from.z >= 30 && rifle.second_to.z <= 0.85f * rifle.reach + 1,
              "a rifle's other hand is ahead of the magazine");
        check(near(rifle.second_from.y, 4 - 8), "just under it");
        check(near(rifle.bore.y, 8) && near(rifle.bore.z, 60), "and it shoots from the barrel's middle");
        // Hytale's flash is 0.23 blocks up, above most barrels.
        check(near(held::flash_shift(rifle), 8 - 14.72f), "its flash comes down to the barrel");
        held::HeldItem hook = rifle;
        hook.info.id = "Tool_Hookshot_Scrap";
        check(held::flash_shift(hook) == 0, "a hookshot has none");
        const held::HeldItem sights = make_item(
            "gun", attachment("R-Attachment", {0, 0, 0},
                              box_part("Barrel", {0, 9, 30}, {0, 0, 0}, {6, 10, 60}) + "," +
                                  box_part("Sight", {0, 20, 54}, {0, 0, 0}, {2, 12, 4}) + "," +
                                  box_part("Battery", {0, -2, 30}, {0, 0, 0}, {4, 5, 60})));
        check(near(sights.bore.y, 9), "a sight on the barrel or a part under it doesn't move where it shoots from");
        const held::HeldItem blunderbuss = make_item(
            "gun", attachment("R-Attachment", {0, 0, 0},
                              box_part("Wood", {0, 5, 21}, {0, 0, 0}, {6, 4, 36}) + "," +
                                  box_part("Barrel", {0, 10, 30}, {0, 0, 0}, {6, 7, 54})));
        check(blunderbuss.second_to.z <= 40 && near(blunderbuss.second_from.y, 3 - 8), "on the wood, not the barrel");
        held::HeldItem modded;
        check(modded.info.parse(
                  R"({"id":"M","kind":"gun","model":"m","vr":{"SecondHand":{"Position":[0,1,20],"Length":10},"ReloadSpot":[1,2,3]}})"),
              "a mod's places read");
        check(read_model(modded.model, R"({"nodes":[)" + gun + "]}"), "and its gun");
        modded.settle(8.0f / 7.0f);
        check(near(modded.second_from.z, 15) && near(modded.second_to.z, 25) && modded.has_spot && near(modded.spot.z, 3),
              "and are used");
        held::ItemInfo one;
        check(one.parse(R"({"id":"M","vr":{"SecondHand":false}})") && one.vr.second == 0, "or none");
    }
    // A bow: the string's middle is where your hand takes it.
    {
        const held::HeldItem bow = make_item(
            "bow", attachment("R-Attachment", {0, 0, 0},
                              box_part("Rope-Top", {0, 10, -14}, {0, 0, 0}, {1, 20, 1}) + "," +
                                  box_part("Rope-Bot", {0, -10, -14}, {0, 0, 0}, {1, 20, 1})));
        check(bow.bow && bow.has_spot && near(bow.spot.z, -14) && near(bow.spot.y, 0), "a bow's string is found");
    }
    // Drawn, a shot goes where the arrow points, however the bow is held.
    {
        const held::HeldItem bow = make_item(
            "bow", attachment("R-Attachment", {0, 0, 0},
                              box_part("Rope-Top", {0, 10, -14}, {0, 0, 0}, {1, 20, 1}) + "," +
                                  box_part("Rope-Bot", {0, -10, -14}, {0, 0, 0}, {1, 20, 1}) + "," +
                                  box_part("ARROW-PLACEHOLDER", {0, 0, 0}, {0, 0, 0}, {40, 1, 1})));
        const float unit = 0.01f;
        held::ItemState state;
        state.nocked = true;
        state.nock = {0, 0, -30};
        std::vector<blocky::Vertex> all;
        held::pose_item(bow, state, all);
        const size_t part = all.size() / 3;  // the last of three boxes
        const blocky::Bounds arrow =
            blocky::bounds_of(std::vector<blocky::Vertex>(all.end() - static_cast<std::ptrdiff_t>(part), all.end()));
        // Pointed away from you (-z), its top up, then to the right.
        for (const float roll : {0.0f, 1.5707963f}) {
            const Mat4 held = translation({0.2f, 1.4f, -0.5f}) * rotation_z(-roll) * rotation_y(3.14159265f) *
                              scale({unit, unit, unit});
            const Vec3 grip = position_of(held), fingers = transform_point(held, state.nock);
            const Vec3 shot = arrow_line(grip, fingers, transform_point(held, held::arrow_rest(bow)));
            const Vec3 drawn = normalize(transform_point(held, arrow.center()) - fingers);
            check(near(length(shot - drawn), 0) && shot.z < -0.9f, "a shot goes along the arrow as it's drawn");
            if (roll > 0) check(shot.x > 0.1f && near(shot.y, 0), "right of the line between the hands, held sideways");
        }
    }
}

// Draws a bow for a while at a pull, lets go, and says after how long Hytale's
// button came up and what it had counted by then.
void shoot(float pull, float seconds, float dt, float& late, float& counted, bool quick = false) {
    hvr::BowDraw bow;
    bow.quick = quick;
    float t = 0;
    counted = late = 0;
    bow.step_draw(true, true, true, true, 0.1f, false, true, dt);
    for (; t < seconds; t += dt) {
        const float now = t < 0.25f ? 0.1f + (pull - 0.1f) * t / 0.25f : pull;
        bow.step_draw(true, true, false, false, now, bow.drawn, true, dt);
        if (bow.drawn) counted += dt;
    }
    bow.step_draw(true, false, false, false, 0.1f, bow.drawn, true, dt);
    if (bow.drawn) counted += dt, late += dt;
    while (bow.drawn && late < 5) {
        bow.step_draw(true, false, false, false, 0.1f, true, true, dt);
        if (bow.drawn) counted += dt, late += dt;
    }
    counted -= 0.1f + 2 * dt;  // the arrow, and the press on its way
}

void test_bow() {
    using namespace hvr;
    check(bow_strength(0.05f) == 1 && bow_strength(kFullPower) == 5 && bow_strength(0.6f) == 5 && bow_strength(0.25f) == 3,
          "a longer pull asks for a stronger shot");
    for (const float dt : {1 / 90.0f, 1 / 25.0f}) {
        float late, counted;
        shoot(0.55f, 0.4f, dt, late, counted);
        check(counted + dt >= 1.2f && late < 1.3f, "a full pull let go early still shoots at full strength");
        shoot(0.55f, 2.0f, dt, late, counted);
        check(late == 0, "one held long enough shoots at once");
        shoot(0.16f, 0.35f, dt, late, counted);
        check(late < 0.3f && counted < 0.6f, "a small pull stays a small shot");
        // With bows made quick by the plugin (full strength after kQuickDraw).
        shoot(0.55f, 0.5f, dt, late, counted, true);
        check(late == 0 && counted + dt >= kQuickDraw, "a quick bow shoots a full pull the moment you let go");
        shoot(0.55f, 0.27f, dt, late, counted, true);
        check(late < 0.35f && counted + dt >= kQuickDraw, "even one snapped back waits hardly at all");
        shoot(0.16f, 0.35f, dt, late, counted, true);
        check(late > 0 && late < 0.35f && counted < 0.09f, "a small pull on it is still a small shot");
    }
    const Vec3 short_pull = drawn_string({0, 1, 0}, {0, 1, 0.3f}), long_pull = drawn_string({0, 1, 0}, {0, 1, 0.9f});
    check(near(short_pull.z, 0.3f) && near(long_pull.z, kFullPower) && near(long_pull.y, 1),
          "the string follows your fingers, but stops at a full pull");
    float far_late, far_counted;
    shoot(0.9f, 0.5f, 1 / 90.0f, far_late, far_counted, true);
    check(far_late == 0 && far_counted > kQuickDraw, "and a hand that went further still shoots at full strength");
    BowDraw bow;
    bow.step_draw(true, true, true, true, 0.1f, false, true, 0.01f);
    bow.step_draw(true, false, false, true, 0.1f, false, true, 0.01f);
    check(!bow.drawn && !bow.nocked, "touching the string without pulling shoots nothing");
    bow.step_draw(true, true, true, false, 0.4f, false, true, 0.01f);
    check(!bow.nocked, "and it's taken only where it is");
}

// Health bars and damage numbers, picked out of the HUD and put over their mobs.
void test_world_ui() {
    using namespace hvr;
    using namespace hvr::world_ui;
    const auto image = [](float x, float y, float w, float h, float tw, float th) {
        Quad q;
        q.rect = {x, y, x + w, y + h};
        q.texels_w = tw, q.texels_h = th;
        return q;
    };
    const auto glyph = [](float x, float y, float outline_alpha, float outline_red = 0) {
        Quad q;
        q.rect = {x, y, x + 20, y + 30};
        q.glyph = true;
        q.outline[0] = outline_red, q.outline[3] = outline_alpha;
        return q;
    };
    std::vector<Quad> hud{
        image(0, 0, 300, 40, 300, 40),       // something of the HUD's
        image(400, 200, 82, 6, 164, 12),     // a bar at half size
        image(402, 201, 40, 4, 80, 8),       // half full
        image(700, 300, 164, 12, 164, 12),   // an empty one
        glyph(500, 100, 0.8f), glyph(521, 100, 0.8f),  // "12"
        glyph(900, 100, 0.8f),                         // "3" on another mob
        glyph(100, 1000, 0),                           // the HUD's own text
        glyph(130, 1000, 1, 0.05f),
        image(50, 900, 158, 8, 158, 8),  // a fill with no bar around it
    };
    const std::vector<Element> found = find_elements(hud);
    check(found.size() == 4, "finds the bars and numbers and nothing else");
    if (found.size() == 4) {
        check(found[0].first == 1 && found[0].count == 2 && !found[0].text, "a bar comes with its fill");
        check(found[1].first == 3 && found[1].count == 1, "an empty bar is only its frame");
        check(found[2].first == 4 && found[2].count == 2 && found[2].text, "digits side by side are one number");
        check(found[3].first == 6 && found[3].count == 1, "a number elsewhere is another");
    }
    check(find_elements({hud[2]}, {hud[3].rect, hud[1].rect}).size() == 1, "a fill can come in the next draw");
    check(find_elements({hud[2]}, {hud[3].rect}).empty(), "but only inside a bar");

    // Hytale's camera looking a little down and to the side, two mobs ahead.
    Mat4 projection = projection_from_tangents(-1.2f, 1.2f, -0.7f, 0.7f, 0.1f, 1000);
    const Mat4 view = rotation_x(0.2f) * rotation_y(0.4f);
    const Mat4 vp = projection * view;
    const auto ndc = [](const Mat4& m, Vec3 p, float& w) {
        w = m.at(3, 0) * p.x + m.at(3, 1) * p.y + m.at(3, 2) * p.z + m.at(3, 3);
        const Vec3 c = transform_point(m, p);
        return Vec3{c.x / w, c.y / w, c.z / w};
    };
    const Mat4 back = inverse_rigid(view);
    const auto ahead = [&](Vec3 p) { return transform_direction(back, p); };
    std::vector<Body> bodies{{ahead({0.5f, -0.5f, -5}), 1.8f}, {ahead({6, 0, -12}), 1.8f}, {{0, -1.6f, 0}, 1.8f}};
    for (int i = 0; i < 2; ++i) {
        float w = 0;
        const Vec3 at = ndc(vp, bodies[static_cast<size_t>(i)].feet + Vec3{0, 2.1f, 0}, w);
        const Placed placed = find_body(at.x, at.y, false, projection, view, bodies);
        check(placed.found && near(placed.depth, w, 0.02f), "a bar goes as far as the mob under it");
        const Placed number = find_body(at.x + 0.05f, at.y + 0.08f, true, projection, view, bodies);
        check(number.found && std::fabs(number.depth - w) < 0.4f, "a number beside a mob too");
    }
    check(!find_body(-0.8f, 0.5f, false, projection, view, bodies).found, "a bar over nothing has no mob");

    // Where the middle of a bar lands for an eye off to the side: on the mob's line.
    Mat4 ui;
    ui.at(0, 0) = 2.0f / 1920, ui.at(1, 1) = -2.0f / 1080, ui.at(0, 3) = -1, ui.at(1, 3) = 1, ui.at(2, 3) = -0.05f;
    const Vec3 over = bodies[0].feet + Vec3{0, 2.1f, 0};
    float w = 0;
    const Vec3 mono = ndc(vp, over, w);
    const Vec3 pixel{(mono.x + 1) * 960, (1 - mono.y) * 540, 0};
    for (const float side : {-0.4f, 0.4f}) {
        const Mat4 eye = projection_from_tangents(side - 1, side + 1, -1.1f, 0.9f, 0.1f, 1000) * translation({side, -0.1f, 0.05f}) *
                         rotation_z(0.1f) * view;
        const Mat4 matrix = place(ui, projection, eye * inverse(vp), w);
        float want_w = 0, got_w = 0;
        const Vec3 want = ndc(eye, over, want_w), got = ndc(matrix, pixel, got_w);
        check(near(got.x, want.x, 1e-3f) && near(got.y, want.y, 1e-3f) && near(got_w, want_w, 1e-2f),
              "a bar lands over its mob in each eye");
    }
}

void test_fists() {
    using namespace hvr;
    const Vec3 ahead{0, 0, -1};
    check(throws_punch({0, 0.3f, -3}, ahead) && throws_punch({0.5f, -3, -0.5f}, ahead), "a jab and a blow at the ground");
    check(!throws_punch({0, 0, 3}, ahead) && !throws_punch({0, 2.5f, 1}, ahead) && !throws_punch({0, 3, 0}, ahead),
          "not pulling a string or reaching over your shoulder");
    check(!throws_punch({}, ahead), "nor a still hand");
    FistTrigger trigger;
    int punches = 0;
    for (int i = 0; i < 90; ++i) punches += trigger.step(true, true, 1 / 90.0f);
    check(punches == 3, "a trigger held for a second punches three times");
    trigger = {};
    check(!trigger.step(false, true, 0.1f) && !trigger.step(true, false, 0.1f) && trigger.step(true, true, 0.1f),
          "only with both hands empty, and as it's pulled");
}

void test_swing_trail() {
    using namespace hvr;
    const auto swing = [](SwingTrail& trail, float radians_per_second, int frames, float dt) {
        for (int i = 0; i < frames; ++i) {
            const float a = radians_per_second * dt * static_cast<float>(i);
            const Vec3 way{std::sin(a), std::cos(a), 0};
            trail.step(way * 0.4f, way, 2.8f, dt);
        }
    };
    std::vector<TrailVertex> mesh;
    SwingTrail trail;
    swing(trail, 1.0f, 20, 1 / 72.0f);
    trail.build(mesh);
    check(mesh.empty(), "moving a blade slowly leaves nothing");
    for (const float dt : {1 / 72.0f, 1 / 25.0f}) {
        trail.clear();
        swing(trail, 10, 8, dt);
        trail.build(mesh);
        check(!mesh.empty() && mesh.size() % 3 == 0, "a swing leaves a streak");
        float worst = 0;
        for (const TrailVertex& v : mesh)
            if (v.across > 0.5f) worst = std::max(worst, std::fabs(length(Vec3{v.x, v.y, v.z}) - 1));
        check(worst < 0.03f, "along the arc of the tip, at low frame rates too");
    }
    const Vec3 still{0, 1, 0};
    for (int i = 0; i < 20; ++i) trail.step(still * 0.4f, still, 2.8f, 1 / 72.0f);
    trail.build(mesh);
    check(mesh.empty(), "and it's gone soon after");
    trail.step({5, 0.4f, 0}, {5, 1, 0}, 2.8f, 1 / 72.0f);
    trail.build(mesh);
    check(mesh.empty(), "a jump in tracking leaves none");
}

// Attacks with the trigger: one strike for each pull, however long, and a
// streak where it goes.
void test_trigger_attack() {
    using namespace hvr;
    for (const float dt : {1 / 120.0f, 1 / 72.0f, 1 / 25.0f}) {
        // Pulls the trigger for so long, with the camera late by some frames.
        const auto pull = [&](float seconds, int late, float& longest, bool& charged) {
            TriggerStrike strike;
            bool went = false;
            int waited = 0, struck = 0;
            float held = 0;
            longest = 0, charged = false;
            for (int i = 0; i * dt < 1.5f; ++i) {
                const bool down = i * dt < seconds;
                const TriggerStrike::Out out = strike.step(down, i == 0, went, dt);
                struck += out.struck;
                waited = out.button ? waited + 1 : 0;
                went = out.button && waited > late;
                held = went ? held + dt : 0;
                charged = charged || out.charging;
                if (!out.charging) longest = std::fmax(longest, held);
            }
            check(!went, "the button is up in the end");
            return struck;
        };
        for (const int late : {0, 3, 9})
            for (const float seconds : {0.02f, 0.1f, 0.25f, 0.9f}) {
                float longest;
                bool charged;
                check(pull(seconds, late, longest, charged) == 1, "a pull strikes once");
                check(longest > 0.05f && longest < 0.17f, "too short for a sword to charge, long enough to be seen");
                check(charged == (seconds > 0.6f), "only a trigger kept down charges");
            }
    }
    TriggerStrike twice;
    int struck = 0;
    bool went = false;
    for (int i = 0; i < 60; ++i) {
        const TriggerStrike::Out out = twice.step(i < 2 || i == 3, i == 0 || i == 3, went, 1 / 72.0f);
        struck += out.struck, went = out.button;
    }
    check(struck == 2, "a second pull during the first strike isn't lost");

    const Vec3 way = normalize(Vec3{1, 0.2f, -1});
    std::vector<TrailVertex> mesh;
    for (const bool stab : {false, true}) {
        StrikeStreak streak;
        streak.step({}, way, 1, 1 / 72.0f, mesh);
        check(mesh.empty(), "no streak without an attack");
        for (const float dt : {1 / 90.0f, 1 / 20.0f}) {
            streak.start(stab);
            int shown = 0;
            float furthest = 0, along = 0;
            for (float t = 0; t < 0.6f; t += dt) {
                streak.step({}, way, 1, dt, mesh);
                shown += !mesh.empty();
                for (const TrailVertex& v : mesh) {
                    furthest = std::fmax(furthest, length(Vec3{v.x, v.y, v.z}));
                    along = std::fmax(along, dot(Vec3{v.x, v.y, v.z}, way));
                }
            }
            check(shown >= 3, "an attack's streak shows for a moment");
            check(along > 0.95f && furthest < 1.35f, "ahead of the hand, about as far as the blade");
            check(mesh.empty(), "and goes away");
        }
    }
}

// What Hytale's turned camera covers of your view, and how far it may turn.
void test_view_cover() {
    using namespace hvr;
    const auto tangent = [](float degrees) { return std::tan(degrees * 3.14159265f / 180); };
    // Hytale at 120 degrees up and down on 16:9, and a headset of about 100.
    const float up = tangent(60), wide = up * 16 / 9;
    const Mat4 camera = projection_from_tangents(-wide, wide, -up, up, 0.1f, 500);
    const Mat4 eyes[2] = {projection_from_tangents(-1.25f, 1.0f, -1.15f, 1.1f, 0.1f, 500),
                          projection_from_tangents(-1.0f, 1.25f, -1.15f, 1.1f, 0.1f, 500)};
    const Mat4 head = rotation_y(0.7f) * rotation_x(-0.2f);
    const Mat4 views[2] = {inverse_rigid(head), inverse_rigid(head)};
    const Vec3 gaze = transform_direction(head, {0, 0, -1});
    const auto past = [&](Vec3 look) { return view_past_edge(camera, level_view(look), eyes, views); };

    // The same camera twice changes nothing.
    const Mat4 same = between_pictures(eyes[0], views[0], eyes[0], views[0]);
    check(std::fabs(past_edge(same, 0.5f, -0.25f) + 0.5f) < 1e-4f, "the same camera moves nothing");
    // A direction lands where each full camera puts it.
    const Mat4 to = between_pictures(camera, level_view(gaze), eyes[0], views[0]);
    const Vec3 way = transform_direction(head, {0.3f, -0.4f, -1});
    const Mat4 from_vp = eyes[0] * views[0], to_vp = camera * level_view(gaze);
    const auto on = [&](const Mat4& vp, int row) {
        const Vec3 w{vp.at(3, 0), vp.at(3, 1), vp.at(3, 2)}, r{vp.at(row, 0), vp.at(row, 1), vp.at(row, 2)};
        return dot(r, way) / dot(w, way);
    };
    const float x = on(from_vp, 0), y = on(from_vp, 1);
    const float w = to.at(3, 0) * x + to.at(3, 1) * y + to.at(3, 2);
    check(std::fabs((to.at(0, 0) * x + to.at(0, 1) * y + to.at(0, 2)) / w - on(to_vp, 0)) < 1e-4f,
          "a direction lands in Hytale's picture (x)");
    check(std::fabs((to.at(1, 0) * x + to.at(1, 1) * y + to.at(1, 2)) / w - on(to_vp, 1)) < 1e-4f,
          "a direction lands in Hytale's picture (y)");

    // Looking where you look, Hytale draws all you see; turned far, it doesn't.
    check(past(gaze) < 0, "Hytale draws all you see when it looks along");
    const Vec3 down = transform_direction(head * rotation_x(-0.6f), {0, 0, -1});
    const Vec3 left = transform_direction(head * rotation_y(0.9f), {0, 0, -1});
    check(past(down) > 0, "looking far down leaves some out");
    check(past(left) > 0, "looking far left leaves some out");
    check(past(gaze * -1.0f) > 100, "looking the other way leaves it all out");
    // So a turn for no more than convenience stops before the edge shows.
    for (const Vec3 target : {down, left}) {
        const Vec3 look = turn_within_view(gaze, target, 3.0f, camera, eyes, views);
        check(past(look) <= 0, "a turn for convenience stops before the edge shows");
        check(dot(look, target) > dot(gaze, target), "it still turns toward the target");
        check(std::acos(dot(turn_within_view(gaze, target, 0.1f, camera, eyes, views), gaze)) < 0.101f,
              "it keeps to its limit");
    }
    // A target close by is reached, however little room there is.
    const Vec3 beside = transform_direction(head * rotation_x(-0.05f), {0, 0, -1});
    check(length(turn_within_view(gaze, beside, 0.26f, eyes[0], eyes, views) - beside) < 1e-4f,
          "a target close by is reached");
}

static void test_strings() {
    using namespace hvr;
    const float dt = 1.0f / 72;
    {
        StringPull hand;
        check(!hand.step(true, false, false, true, 0.2f).took && !hand.holding, "touching the string does nothing");
        hand.step(true, true, true, false, 0.2f);
        hand.step(true, true, false, true, 0.2f);
        check(!hand.holding, "nor does a trigger already down on the way there");
        hand.step(true, false, false, true, 0.2f);
        check(hand.step(true, true, true, true, 0.2f).took && hand.holding, "the trigger takes it");
        check(!hand.step(true, true, false, false, 0.14f).locked && near(hand.back, 0.5f), "the string follows the hand");
        CrossbowString x;
        x.step(0, false, true, dt);
        x.step(0, false, true, dt, hand.back);
        check(near(x.back, 0.5f) && !x.arrow, "as it's drawn");
        check(hand.step(true, true, false, false, 0.03f).locked, "all the way back, it reloads");
        check(!hand.step(true, true, false, false, 0.2f).locked && !hand.step(true, true, false, false, 0.0f).locked &&
                  hand.holding && hand.back == 1, "once, and the trigger stays the string's");
        check(x.step(0, true, true, dt, 1).locked && x.back == 1, "the string locks");
        for (int i = 0; i < 80; ++i) x.step(0, false, true, dt);
        check(x.back == 1 && !x.arrow, "let go, it waits there for Hytale's arrow");
        x.step(1, false, true, dt);
        check(x.arrow, "which lands on it");
        hand.step(true, false, false, false, 0.0f);
        hand.step(true, true, true, true, 0.2f);
        hand.step(true, true, false, false, 0.12f);
        hand.step(true, false, false, false, 0.12f);
        check(!hand.holding && hand.back == 0, "let go halfway, nothing is reloaded");
        hand.step(true, true, true, true, 0.2f);
        check(!hand.step(false, true, false, false, 0.0f).locked && hand.holding, "put away meanwhile, the trigger still waits for you to let go");
    }
    {
        CrossbowString x;
        x.step(0, false, true, dt);
        check(x.back == 0 && !x.arrow, "an empty crossbow is taken in hand with its string forward");
        for (int i = 0; i < 72; ++i) x.step(0, false, true, dt);
        check(x.back == 0, "and it stays there until you reload");
        x.step(0, true, true, dt);
        int notches = 0, locked = 0;
        float before = 0;
        bool steady = true;
        for (int i = 0; i < 77; ++i) {
            const auto out = x.step(0, false, true, dt);
            notches += out.notch, locked += out.locked;
            steady = steady && x.back >= before && !x.arrow;
            before = x.back;
            if (i == 35) check(x.back > 0.4f && x.back < 0.6f, "half loaded, the string is half back");
        }
        check(steady && notches == 5 && locked == 1 && x.back == 1, "the string comes back notch by notch and locks once");
        locked = x.step(1, false, true, dt).locked;
        check(!locked && x.arrow && x.back == 1, "then the arrow is on it");
        check(x.step(2, false, true, dt).loaded && x.back == 1, "more arrows leave it back");
        for (int i = 0; i < 100; ++i) x.step(2, false, true, dt);
        check(x.back == 1 && x.glow == 0 && x.arrow, "loaded, it stays back");
        x.step(1, false, true, dt);
        check(x.back == 0 && !x.arrow, "a shot lets it go");
        for (int i = 0; i < 30; ++i) x.step(1, false, true, dt);
        check(x.back == 1 && x.arrow, "with arrows left it's ready again");
        x.step(0, false, true, dt);
        for (int i = 0; i < 100; ++i) x.step(0, false, true, dt);
        check(x.back == 0, "after the last arrow it stays forward");
        x.step(0, true, false, dt);
        for (int i = 0; i < 20; ++i) x.step(0, false, false, dt);
        check(x.back == 0, "nothing pulls it without arrows");
        x.step(0, true, true, dt);
        for (int i = 0; i < 200; ++i) x.step(0, false, true, dt);
        check(x.back == 0, "a reload that was stopped lets it forward again");
    }
    {
        // Hytale is done long before a slow hand: only a real pull is full.
        BowDraw bow;
        bow.quick = true;
        bow.step_draw(true, true, true, true, 0.1f, false, true, dt);
        int stronger = 0;
        for (int i = 0; i < 72; ++i) stronger += bow.step_draw(true, true, false, true, 0.25f, true, true, dt).stronger;
        check(bow.step == kBowStepCount && !bow.full() && stronger == bow_strength(0.25f), "half a pull isn't full");
        check(bow.step_draw(true, true, false, true, kFullPower, true, true, dt).stronger && bow.full(), "a whole one is");
        bow.step_draw(true, true, false, true, kFullPower - 0.02f, true, true, dt);
        check(bow.full(), "a shaking hand doesn't lose it");
        bow.step_draw(true, true, false, true, 0.3f, true, true, dt);
        check(!bow.full(), "letting the string back does");
    }
    for (const float glow : {0.0f, 0.5f, 1.0f})
        for (const float u : {0.0f, 0.4f, 1.0f}) {
            const float carried = blocky::glowing(u, glow), steps = std::floor((carried + 0.5f) * 0.5f);
            check(std::fabs(carried - 2 * steps - u) < 1e-5f && steps == glow * blocky::kGlowSteps, "a glow travels on u");
        }
}

static void test_guard() {
    using namespace hvr;
    check(guards("weapon", "Weapon_Sword_Iron") && guards("weapon", "Weapon_Battleaxe_Iron") && guards("spear", "Weapon_Spear_Iron") &&
              !guards("weapon", "Weapon_Axe_Iron") && !guards("weapon", "Weapon_Longsword_Iron") && !guards("food", "Fish"),
          "only what Hytale blocks with");
    // Item axes in a hand pointing ahead (-z): +x to the left, +y up, +z ahead.
    const Mat4 hand = translation({0.2f, 1.2f, -0.4f}) * rotation_y(3.14159265f);
    const Vec3 ahead = level_ahead(Mat4{});
    const Mat4 shield = guard_shield(hand, ahead, 1);
    check(length(transform_direction(shield, {1, 0, 0}) - ahead) < 1e-4f, "a shield faces ahead");
    check(length(transform_direction(shield, {0, 1, 0}) - Vec3{0, 1, 0}) < 1e-4f &&
              length(position_of(shield) - position_of(hand)) < 1e-5f, "around its handle, in the same hand");
    check(length(transform_direction(guard_shield(shield, ahead, 1), {1, 0, 0}) - ahead) < 1e-4f, "one that does already stays");
    check(length(transform_direction(guard_shield(hand, ahead, 0), {1, 0, 0}) - Vec3{-1, 0, 0}) < 1e-4f, "nothing turns without a block");
    const Vec3 right = transform_direction(guard_blade(hand, ahead, true, 1), {0, 1, 0});
    const Vec3 left = transform_direction(guard_blade(hand, ahead, false, 1), {0, 1, 0});
    check(right.x < -0.5f && right.y > 0.3f && std::fabs(right.z) < 0.1f, "a blade in the right hand crosses to the left");
    check(std::fabs(left.x + right.x) < 1e-4f, "and in the left to the right");
    const Mat4 blade = guard_blade(hand * rotation_x(1.2f), ahead, true, 0.5f);
    const Vec3 x = transform_direction(blade, {1, 0, 0}), y = transform_direction(blade, {0, 1, 0}), z = transform_direction(blade, {0, 0, 1});
    check(std::fabs(length(x) - 1) < 1e-4f && std::fabs(dot(y, z)) < 1e-4f && length(cross(x, y) - z) < 1e-4f, "it only turns on the way");
    check(length(level_ahead(rotation_x(1.5707963f))) == 0, "no way ahead looking straight up");
    // The name of the item you pick, 40 high from 126 up, fits in the hotbar's piece.
    check((1 - Settings{}.hotbar_top) * 1080 > 166, "the item's name fits over the hotbar");
    check(near(parse_settings("hotbar_left = 0.2604\nhotbar_right = 0.69\nhotbar_top = 0.862\nhotbar_bottom = 0.995\n").hotbar_top,
               Settings{}.hotbar_top), "a saved place that cut it off grows");
}

// A pack with a few things in it, as the plugin tells it.
hvr::Backpack filled_pack() {
    using namespace hvr;
    Backpack pack;
    pack.forget(5);
    for (const char* line :
         {"PACK shape 9 36 0 4 4 0", "PACK open 5", "PACK bag {}", "PACK shape 9 36 9 4 4 2", "PACK look 1 {\"id\":\"log\"}",
          "PACK slot -2 0 1 7 100 -1 Oak Log", "PACK slot -2 1 0", "PACK slot -2 2 1 98 100 -1 Oak Log",
          "PACK slot -1 0 2 1 1 40 Iron Sword"})
        check(pack.take(line), "every PACK line is the pack's");
    return pack;
}

// The pack's other pages: Hytale's own crafting, memories and Creative library.
void test_pack_pages() {
    using namespace hvr;
    Backpack pack = filled_pack();
    check(pack.take("PACK pages 7"), "the plugin says which pages there are");
    int id = 20;
    Backpack::Hand hands[2];
    const auto step = [&](Vec3 tip, bool grip, bool trigger, float dt = 0.011f) {
        hands[1] = {true, grip, trigger, tip};
        Backpack::Out out = pack.step(hands, id, dt);
        for (const Backpack::Ask& a : out.asks) id = a.id;
        return out;
    };
    const auto sign = [&](int which) -> const ShelfSign* {
        for (const ShelfSign& s : pack.signs)
            if (s.id == which) return &s;
        return nullptr;
    };
    check(sign(kCraftPage) && sign(kMemoriesPage) && !sign(kItemsPage) && sign(kBagPage)->on, "a sign for each page there is");
    check(sign(kSignActions + 4), "Hytale's buttons for the upgrade");
    // Every sign is what a hand at its middle is at, and none is in the way of a pocket.
    const auto clear = [&] {
        for (size_t i = 0; i < pack.signs.size(); ++i)
            if (sign_at(pack.signs, pack.signs[i].at) != static_cast<int>(i)) return false;
        for (const Pocket& p : pack.pockets)
            if (sign_at(pack.signs, p.at) >= 0) return false;
        return true;
    };
    check(clear(), "signs and pockets keep apart");
    const Vec3 crafting = sign(kCraftPage)->at;
    step(crafting, false, false);
    check(pack.over_sign[1] >= 0 && pack.over[1] < 0, "a hand is at the sign, not the pocket behind it");
    Backpack::Out out = step(crafting, true, false);
    check(out.asks.size() == 1 && out.asks[0].text == "page 1 0 0" && !out.grabbed_bag[1], "squeezed, it turns the page");
    check(step(crafting, true, false).asks.empty(), "once");

    pack.take("PACK look 3 {}"), pack.take("PACK about 3 Common\tBurns for a while.");
    for (const char* line : {"PACK shelf 1 1 2 0 2 2", "PACK tab 0 Tools", "PACK tab 1 Survival Gear", "PACK thing 0 3 4 1 Crude Torch",
                             "PACK part 0 0 1 9 2 Oak Log", "PACK part 0 1 1 0 1 Any Fibre", "PACK thing 1 1 1 0 Crude Bed",
                             "PACK why 1 Recipe not discovered", "PACK note Crafting\tTouch one to see what it takes"})
        check(pack.take(line), "a shelf's lines are the pack's");
    check(pack.pockets.size() == 62, "nothing moves until it's all there");
    pack.take("PACK shown");
    check(pack.pockets.size() == 11 && pack.find({kPackShelf, 1}) && pack.find({kPackHotbar, 0})->item.name == "Iron Sword",
          "the shelf is where the bag was, over the hotbar");
    check(sign(kSignTabs + 1) && sign(kSignTabs + 1)->on && sign(kSignMore) && !sign(kSignActions), "with its tabs and pages");
    check(clear(), "and those keep apart, too");
    check(sign(kSignClose) && sign(kSignClose)->key == "B", "and a way out of it");
    const auto lines = pack.panel();
    check(lines.size() == 2 && lines[0].text == "CRAFTING" && lines[0].ink == PanelLine::Title, "the panel says what to do");
    const Vec3 torch = pack.find({kPackShelf, 0})->at, bed = pack.find({kPackShelf, 1})->at;
    step(torch, false, false);
    const auto read = pack.panel();
    check(read.size() == 6 && read[0].text == "CRUDE TORCH" && read[1].count == "4" && read[2].count == "9/2" &&
              read[2].ink == PanelLine::Good && read[2].item == "{\"id\":\"log\"}" && read[3].ink == PanelLine::Bad &&
              read[5].text == "Burns for a while.",
          "or what a recipe makes and takes");
    // The trigger makes one, held it makes more.
    out = step(torch, false, true);
    check(out.asks.size() == 1 && out.asks[0].text == "make 0 1 3" && pack.carry[1].count == 0, "the trigger makes one");
    check(step(torch, false, true, 0.3f).asks.empty() && step(torch, false, true, 0.3f).asks.size() == 1 &&
              step(torch, false, true, 0.2f).asks.size() == 1,
          "and held, one after another");
    check(step(bed, false, true, 0.3f).asks.empty() && step(torch, false, true, 0.6f).asks.empty(), "but not of what you brush past");
    pack.take("PACK done " + std::to_string(id) + " no");
    check(step(torch, false, false).refused[1], "you feel it when it can't be made");
    check(step(bed, true, false).refused[1], "nor what you can't make");
    pack.take("PACK thing 1 1 1 1 Crude Bed");
    step(bed, false, false);
    check(step(bed, true, false).asks.size() == 1, "until you can");
    // Nothing carried goes on the shelf.
    step(pack.find({-1, 0})->at, false, false), step(pack.find({-1, 0})->at, true, false);
    out = step(bed, false, false);
    check(out.back[1] && out.moves.empty(), "nothing goes on the shelf");
    pack.take("PACK slot -2 0 1 9 100 -1 Oak Log");
    pack.take("PACK shelf 0 0 0 0 1 0"), pack.take("PACK shown");
    check(pack.pockets.size() == 62 && pack.find({-2, 0})->item.count == 9 && pack.find({-2, 2})->item.count == 98,
          "back at the bag, everything is where it was");

    // A tap of the trigger sends a stack along, holding it takes half.
    const Vec3 logs = pack.find({-2, 0})->at;
    step(logs, false, false), step(logs, false, true);
    out = step(logs, false, false);
    check(out.asks.size() == 1 && out.asks[0].text == "quick -2 0 1", "a tap sends it to the hotbar");
    step(logs, false, true), step(logs, false, true, 0.4f);
    check(step(logs, false, false).asks.empty(), "held, it's only half of it, put back");

    // The library in Creative: many tabs, and the grip takes a stack.
    pack.take("PACK pages 15"), pack.take("PACK shelf 3 0 28 0 24 30");
    for (int i = 0; i < 28; ++i) pack.take("PACK tab " + std::to_string(i) + " Specialized Tools");
    for (int i = 0; i < 30; ++i) pack.take("PACK thing " + std::to_string(i) + " 1 1 1 Oak Log");
    pack.take("PACK shown");
    check(clear() && pack.high() < 0.75f, "many tabs keep apart, too, and in reach");
    const Vec3 last = pack.find({kPackShelf, 29})->at;
    step(last, false, false);
    check(step(last, true, false).asks[0].text == "make 29 0 1", "the grip takes a whole stack");
    check(!draw_sign("MORE 2/24", SignLook::Over).rgba.empty(), "signs have a picture");
}

// A chest over the bag, and looking for something by name.
void test_pack_chest() {
    using namespace hvr;
    Backpack pack = filled_pack();
    int id = 20;
    Backpack::Hand hands[2];
    const auto step = [&](Vec3 tip, bool grip, bool trigger) {
        hands[1] = {true, grip, trigger, tip};
        Backpack::Out out = pack.step(hands, id, 0.011f);
        for (const Backpack::Ask& a : out.asks) id = a.id;
        return out;
    };
    const auto sign = [&](int which) -> const ShelfSign* {
        for (const ShelfSign& s : pack.signs)
            if (s.id == which) return &s;
        return nullptr;
    };
    const auto press = [&](int which) {
        const Vec3 at = sign(which)->at;
        step(at, false, false);
        const Backpack::Out out = step(at, true, false);
        step(at, false, false);
        return out;
    };
    const auto clear = [&] {
        for (size_t i = 0; i < pack.signs.size(); ++i)
            if (sign_at(pack.signs, pack.signs[i].at) != static_cast<int>(i)) return false;
        for (const Pocket& p : pack.pockets)
            if (sign_at(pack.signs, p.at) >= 0) return false;
        return true;
    };
    check(!pack.chest_open() && !pack.find({kPackChest, 0}), "no chest");
    for (const int slots : {18, 54}) {
        check(pack.take("PACK shape 9 36 9 4 4 2 " + std::to_string(slots)), "one opens");
        check(pack.chest_open() && pack.find({kPackChest, slots - 1}) && !pack.find({kPackUpgrade, 0}), "over the bag, where the upgrade was");
        check(clear() && pack.high() < 0.95f, "its signs and pockets keep apart, in reach");
    }
    check(pack.take("PACK slot 1 0 1 5 100 -1 Oak Log") && pack.find({kPackChest, 0})->item.count == 5, "with what's in it");
    const Vec3 logs = pack.find({kPackChest, 0})->at;
    step(logs, false, false), step(logs, false, true);
    Backpack::Out out = step(logs, false, false);
    check(out.asks.size() == 1 && out.asks[0].text == "quick 1 0 1", "a tap sends it across");
    check(sign(kSignActions + 5) && sign(kSignActions + 7) && sign(kSignActions + 8) && !sign(kSignActions + 1), "the chest's buttons");
    press(kSignSwap);
    check(pack.find({kPackUpgrade, 0}) && !pack.find({kPackChest, 0}) && clear(), "a sign shows the upgrade instead");
    press(kSignSwap);
    check(pack.find({kPackChest, 0}) != nullptr, "and the chest again");
    check(pack.take("PACK shape 9 36 9 4 4 2 0") && !pack.chest_open() && pack.find({kPackUpgrade, 0}), "until it shuts");

    out = press(kSignFind);
    check(out.find && out.asks.empty(), "SEARCH asks for words");
    std::vector<Backpack::Ask> asks;
    pack.find("Oak l", id, asks);
    check(asks.size() == 1 && asks[0].text.rfind("find ", 0) == 0, "the plugin hears them");
    check(pack.found("Oak Log") && pack.found("Dark Oak Leaves") && !pack.found("Iron Sword"), "each word counts");
    check(clear(), "the sign with the words fits");
    asks.clear();
    pack.find("Oak l", id, asks);
    check(asks.empty(), "and only when they change");
    pack.find(std::string(kFindMost, 'w'), id, asks);
    check(clear(), "also the longest");
    out = press(kSignFind);
    check(!out.find && out.asks.size() == 1 && pack.search.empty() && pack.found("Iron Sword"), "pressed again, it's cleared");
}

void test_backpack() {
    using namespace hvr;
    Backpack pack = filled_pack();
    check(!pack.take("WORK none"), "other lines aren't");
    check(pack.known && pack.pockets.size() == 9 + 36 + 9 + 4 + 4 && pack.active == 2, "a pocket for every slot");
    check(pack.looks[1] == "{\"id\":\"log\"}", "what an item looks like");
    const Pocket* sword = pack.find({kPackHotbar, 0});
    check(sword && sword->item.name == "Iron Sword" && sword->item.wear == 40, "names keep their spaces");
    // No two pockets touch, and the top one is still in reach.
    float nearest = 9, highest = 0;
    for (const Pocket& a : pack.pockets)
        for (const Pocket& b : pack.pockets)
            if (&a != &b) nearest = std::fmin(nearest, length(a.at - b.at));
    for (const Pocket& a : pack.pockets) highest = std::fmax(highest, a.at.y);
    check(nearest > 0.074f && highest < 0.6f && pack.high() >= highest && pack.high() < highest + 0.12f, "pockets don't overlap");
    check(pack.find({kPackBag, 0})->at.y > pack.find({kPackBag, 27})->at.y &&
              pack.find({kPackBag, 27})->at.y > sword->at.y,
          "Hytale's first row is on top, the hotbar in front");
    check(pack.find({kPackBag, 0})->at.x < pack.find({kPackBag, 8})->at.x, "left to right");

    const auto at = [&](int section, int slot) { return pack.find({section, slot})->at; };
    Backpack::Hand hands[2];
    int id = 10;
    const auto step = [&](Vec3 tip, bool grip, bool trigger) {
        hands[1] = {true, grip, trigger, tip};
        Backpack::Out out = pack.step(hands, id, 0.011f);
        for (const Backpack::Move& m : out.moves) id = m.id;
        return out;
    };
    step(at(-2, 0), false, false);
    check(pack.over[1] >= 0 && pack.pockets[pack.over[1]].place == PackPlace{-2, 0}, "a hand is at the pocket it touches");
    check(step(at(-2, 0), true, false).took[1] && pack.carry[1].count == 7, "the grip takes the whole stack");
    check(pack.shown(*pack.find({-2, 0})).key == 0, "and its pocket shows empty");
    step({0, 0.2f, 0.3f}, true, false);
    // The trigger puts one down, twice.
    Backpack::Out out = step(at(-2, 1), true, true);
    check(out.moves.size() == 1 && out.moves[0].count == 1 && out.moves[0].to == PackPlace{-2, 1} && out.moves[0].key == 1,
          "the other button puts one down");
    step(at(-2, 1), true, false);
    out = step(at(-2, 1), true, true);
    check(out.moves.size() == 1 && pack.carry[1].count == 5 && pack.shown(*pack.find({-2, 1})).count == 2,
          "shown before the plugin has answered");
    // The plugin's answer takes the place of the guess.
    pack.take("PACK slot -2 0 1 6 100 -1 Oak Log");
    pack.take("PACK slot -2 1 1 1 100 -1 Oak Log");
    pack.take("PACK done 11 yes");
    check(pack.shown(*pack.find({-2, 1})).count == 2, "one there, one on its way");
    pack.take("PACK slot -2 0 1 5 100 -1 Oak Log");
    pack.take("PACK slot -2 1 1 2 100 -1 Oak Log");
    pack.take("PACK done 12 yes");
    check(pack.shown(*pack.find({-2, 1})).count == 2 && pack.carry[1].count == 5, "both there");
    step(at(-2, 1), true, false);
    // Let go between pockets it goes back; onto a sword it trades places.
    out = step((at(-2, 9) + at(-2, 10)) * 0.5f + Vec3{0, 0, 0.09f}, false, false);
    check(out.back[1] && out.moves.empty() && pack.carry[1].count == 0, "let go beside a pocket it goes back");
    step(at(-2, 0), false, false), step(at(-2, 0), true, false);
    out = step(at(-1, 0), false, false);
    check(out.put[1] && out.moves.size() == 1 && out.moves[0].count == 5 && pack.shown(*pack.find({-2, 0})).key == 2 &&
              pack.shown(*pack.find({-1, 0})).key == 1,
          "a whole stack trades places");
    pack.take("PACK done 13 no");
    check(step(at(-1, 0), false, false).refused[1] && pack.shown(*pack.find({-1, 0})).key == 2, "Hytale's no puts it back");
    // Half a stack doesn't trade places, and stacks don't fit where armor goes.
    step(at(-2, 0), false, false);
    check(step(at(-2, 0), false, true).took[1] && pack.carry[1].count == 3, "the trigger takes half, rounded up");
    check(step(at(-1, 0), false, false).refused[1], "half a stack doesn't trade places");
    step(at(-2, 0), false, false), step(at(-2, 0), true, false);
    check(step(at(-3, 0), false, false).refused[1] && pack.carry[1].count == 0, "logs aren't a helmet");
    // Well away from it all, it's thrown out.
    step(at(-2, 0), false, false), step(at(-2, 0), true, false);
    out = step({0.9f, 0.2f, 0.3f}, false, false);
    check(out.threw[1] && out.moves.size() == 1 && out.moves[0].to.slot == -1 && out.moves[0].count == 5, "or thrown out");
    pack.take("PACK slot -2 0 0");
    pack.take("PACK done 14 yes");
    // One used up while it's in your hand is let go of.
    step(at(-2, 2), false, false), step(at(-2, 2), true, false);
    pack.take("PACK slot -2 2 1 3 100 -1 Oak Log");
    check(step(at(-2, 2), true, false).back[1] && pack.carry[1].count == 0, "what's gone can't be carried");
    step({0, -0.2f, 0}, false, false);
    check(step({0, -0.2f, 0}, true, false).grabbed_bag[1] && pack.holding_bag[1], "the grip takes hold of the bag");
    // A hand out of sight keeps what it has, for a moment.
    step(at(-2, 2), false, false), step(at(-2, 2), true, false);
    hands[1].valid = false;
    pack.step(hands, id, 0.5f);
    check(pack.carry[1].count == 3, "a hand lost for a moment keeps it");
    check(pack.step(hands, id, 0.5f).back[1] && pack.carry[1].count == 0, "but not for long");

    pack.forget(6);
    pack.take("PACK shape 9 36 0 4 4 2");
    check(!pack.known, "lines of the last time don't count");
    pack.take("PACK none");
    check(pack.refused, "the plugin may refuse");

    PackButton button;
    button.step(false, true, 0.01f);
    check(!button.step(true, true, 0.01f).key, "a press waits");
    check(button.step(false, true, 0.01f).toggle, "a tap opens the pack");
    button.step(true, true, 0.01f);
    check(button.step(true, true, 0.5f).key && button.step(true, false, 0.01f).key, "held, it's Hytale's own key");
    check(!button.step(false, true, 0.01f).toggle, "and then no tap");
    check(button.step(true, false, 0.01f).key && !button.step(false, true, 0.01f).toggle, "in a menu it's Hytale's at once");

    // It opens before you, faces you, and hangs where nothing else does.
    const Mat4 before = pack_before_you({1, 1.7f, 2}, 0.7f, 0, 0.4f);
    const Vec3 to_you = normalize(transform_direction(before, {0, 0, 1})), from = Vec3{1, 0, 2} - position_of(before);
    check(dot(to_you, normalize({from.x, 0, from.z})) > 0.999f, "it opens facing you");
    const Mat4 held = pack_in_hand({1, 1.2f, 1.4f}, {0, -0.2f, 0}, {1, 1.7f, 2}, 0.7f);
    check(length(transform_point(held, {0, -0.2f, 0}) - Vec3{1, 1.2f, 1.4f}) < 1e-4f, "carried by where you hold it");
    bool clash = false, any = false;
    for (float x = -0.5f; x <= 0.5f; x += 0.02f)
        for (float y = -0.9f; y <= 0.3f; y += 0.02f)
            for (float z = 0; z <= 0.6f; z += 0.02f)
                if (at_pack_on_back({x, y, z})) any = true, clash = clash || body_place({x, y, z}, 1, 0.65f) >= 0;
    check(any && !clash, "the pack on your back is clear of your shoulders and hips");

    // Every item fits its pocket.
    const auto box = [](Vec3 size) {
        blocky::Bounds b;
        b.add({3, 5, -2}), b.add(Vec3{3, 5, -2} + size);
        return b;
    };
    for (const Vec3 size : {Vec3{4, 60, 9}, Vec3{6, 12, 70}, Vec3{32, 32, 32}, Vec3{30, 2, 30}, Vec3{20, 24, 6}}) {
        const blocky::Bounds b = box(size);
        const Mat4 in = in_pocket(b, 0.06f);
        float most = 0;
        for (int c = 0; c < 8; ++c) {
            const Vec3 p = transform_point(in, {c & 1 ? b.high.x : b.low.x, c & 2 ? b.high.y : b.low.y, c & 4 ? b.high.z : b.low.z});
            most = std::fmax(most, std::fmax(std::fabs(p.x), std::fabs(p.y)));
        }
        check(most > 0.018f && most < 0.037f, "an item fills its pocket and stays in it");
    }
    std::vector<blocky::Vertex> mesh;
    build_pockets(filled_pack(), mesh);
    check(mesh.size() == 62 * 6 && draw_pockets().size() == static_cast<size_t>(kPocketTexels * kPocketTexels * 4 * kPocketLooks), "a square for every pocket");
}

void test_body_grab() {
    using namespace hvr;
    // The hotbar, as the plugin says it.
    HotbarItems bar;
    int slots[kBodyPlaces];
    const int automatic[kBodyPlaces] = {};
    body_slots(bar, automatic, slots);
    check(slots[0] == 0 && slots[1] == 1 && slots[2] == 2 && slots[3] == 3, "without the plugin they're slots 1 to 4");
    check(grab_slot(bar, 2) == 2 && grab_slot(bar, -1) == -1, "and a grab always takes that one");
    check(!parse_hotbar("OFFHAND 0 1 a", bar) && !parse_hotbar("HOTBAR x a b", bar) && !bar.known(), "other lines aren't it");
    check(parse_hotbar("HOTBAR 4 block Dirt|tool Iron Pickaxe|bow Oak Bow|weapon Iron Sword|||tool Iron Axe||", bar) &&
              bar.items.size() == 9 && bar.items[1].name == "Iron Pickaxe" && bar.items[4].kind.empty() && bar.active == 4,
          "nine slots, some empty");
    body_slots(bar, automatic, slots);
    check(slots[kMainShoulder] == 6 && slots[kOtherShoulder] == 2 && slots[kMainHip] == 1 && slots[kOtherHip] == 3,
          "sword, bow and two tools find their places");
    const int chosen[kBodyPlaces] = {7, 5, kPlaceNothing, kPlaceAuto};
    body_slots(bar, chosen, slots);
    check(slots[0] == 6 && slots[1] == -1 && slots[2] == -1 && slots[3] == 3,
          "a chosen slot, an empty one, nothing, and what's left on auto");
    HotbarItems few;
    parse_hotbar("HOTBAR 0 weapon A|weapon B||||||", few);
    body_slots(few, automatic, slots);
    check(slots[kOtherHip] == 0 && slots[kMainShoulder] == 1 && slots[kMainHip] == -1, "a second sword goes over the main shoulder");
    parse_hotbar("HOTBAR 0 bow A|staff B", few);
    body_slots(few, automatic, slots);
    check(slots[kMainShoulder] == 1 && slots[kOtherShoulder] == 0, "a staff takes the main shoulder when a bow has the other");
    // Again puts it back.
    check(grab_slot(bar, 3) == 3, "taking out the sword");
    parse_hotbar("HOTBAR 3 block Dirt|tool Iron Pickaxe|bow Oak Bow|weapon Iron Sword|||tool Iron Axe||", bar);
    check(grab_slot(bar, 3) == 4 && grab_slot(bar, 2) == 2, "the same grab goes back to what was out before");
    HotbarItems fresh;
    parse_hotbar("HOTBAR 0 weapon A|bow B||", fresh);
    check(grab_slot(fresh, 0) == 2, "or to an empty slot");

    // Where your body is. The head looks along its own -z, 1.65 m up.
    const float down = 0.65f;
    const auto place_from = [&](const Mat4& turn, Vec3 hand, int main = 1) {
        const Mat4 head = translation({0, 1.65f, 0}) * turn;
        BodyFacing facing;
        facing.step(head, 0.01f);
        return body_place(on_body(head, facing.yaw, hand), main, down);
    };
    const Vec3 shoulder{0.2f, 1.6f, 0.3f}, hip{0.25f, 1.0f, 0.1f};
    check(place_from({}, shoulder) == kMainShoulder && place_from({}, {-0.2f, 1.6f, 0.3f}) == kOtherShoulder, "shoulders");
    check(place_from({}, hip) == kMainHip && place_from({}, {-0.25f, 1.0f, 0.1f}) == kOtherHip, "hips");
    check(place_from({}, shoulder, 0) == kOtherShoulder && place_from({}, hip, 0) == kOtherHip, "left-handed, they swap");
    check(place_from(rotation_x(-1.2f), hip) == kMainHip, "looking down at your hip leaves it where it was");
    check(place_from(rotation_y(1.5708f), {0.3f, 1.6f, -0.2f}) == kMainShoulder, "they turn with you");
    check(place_from({}, {0.25f, 1.3f, -0.4f}) == -1 && place_from({}, {0.2f, 1.6f, -0.1f}) == -1 &&
              place_from({}, {0.2f, 2.0f, 0.1f}) == -1,
          "a hand out ahead, aiming by your cheek or raised is at neither");
    BodyFacing facing;
    facing.step(Mat4{}, 0.01f);
    facing.step(rotation_y(0.6f), 0.01f);
    check(std::fabs(facing.yaw) < 0.02f, "a glance leaves your body");
    facing.step(rotation_y(2.0f), 0.01f);
    check(near(facing.yaw, 1.2f, 0.02f), "a turn takes it along");
    for (int i = 0; i < 800; ++i) facing.step(rotation_y(2.0f), 0.01f);
    check(near(facing.yaw, 2.0f, 0.02f), "and it catches up");

    // The grips.
    const float dt = 0.01f;
    const Vec3 at_shoulder{0.2f, 0.05f, 0.25f}, at_hip{0.25f, -0.55f, 0.05f}, ahead{0.2f, -0.3f, -0.4f};
    BodyGrab grab;
    BodyGrab::In in;
    in.valid[0] = in.valid[1] = in.free[0] = in.free[1] = true;
    in.at[0] = {-0.2f, -0.3f, -0.4f}, in.at[1] = ahead;
    in.slots[kMainShoulder] = 3, in.slots[kMainHip] = 1;
    in.speed[1] = 3;
    in.at[1] = at_shoulder;
    check(!grab.step(in, true, dt).felt[1], "a hand rushing past a shoulder feels nothing");
    in.speed[1] = 0.5f;
    check(grab.step(in, true, dt).felt[1] && !grab.step(in, true, dt).felt[1], "one that comes to it does, once");
    in.down[1] = true;
    BodyGrab::Out out = grab.step(in, true, dt);
    check(out.place == kMainShoulder && out.hand == 1 && grab.holding[1], "a grip there takes the sword at once");
    in.at[1] = ahead;
    check(grab.step(in, true, dt).place == -1 && grab.holding[1], "just once, and the grip stays taken");
    in.at[1] = at_shoulder;
    check(grab.step(in, true, dt).place == -1, "a grip held on the way there takes nothing");
    in.down[1] = false;
    grab.step(in, true, dt);
    check(!grab.holding[1], "letting go frees it");
    in.at[1] = {-0.2f, 0.05f, 0.25f}, in.down[1] = true;
    check(grab.step(in, true, dt).place == -1 && !grab.holding[1], "where nothing hangs the grip does its usual work");
    in.down[1] = false;
    grab.step(in, true, dt);

    in.at[1] = at_hip;
    check(!grab.step(in, true, dt).felt[1], "a hand hanging at your hip feels nothing");
    in.down[1] = true;
    check(grab.step(in, true, dt).place == -1 && !grab.holding[1] && grab.pulling == kMainHip, "a grip at the hip waits");
    in.at[1] = at_hip + Vec3{0, 0.05f, -0.15f};
    out = grab.step(in, true, dt);
    check(out.place == kMainHip && grab.holding[1], "and takes the tool when you pull");
    in.down[1] = false;
    grab.step(in, true, dt);
    in.at[1] = at_hip, in.down[1] = true;
    for (int i = 0; i < 100; ++i) grab.step(in, true, dt);
    in.at[1] = ahead;
    check(grab.step(in, true, dt).place == -1, "held there for a while, it's only a grip");
    in.down[1] = false;
    grab.step(in, true, dt);
    in.at[1] = at_hip, in.down[1] = true;
    grab.step(in, true, dt);
    grab.leave_be();
    in.at[1] = ahead;
    check(grab.step(in, true, dt).place == -1, "nor after an ability button");
    in.down[1] = false;
    grab.step(in, true, dt);
    in.at[0] = {-0.25f, -0.55f, 0.05f}, in.slots[kOtherHip] = 2, in.down[0] = true;
    grab.step(in, true, dt);
    check(grab.pulling == -1, "your other hand crouches at its hip and takes nothing");
    in.down[0] = false, in.at[1] = at_shoulder;
    grab.step(in, false, dt);
    in.down[1] = true;
    check(grab.step(in, false, dt).place == -1, "nothing while it's off");
    check(grab.step(in, true, dt).place == -1, "and a grip from then doesn't count after");

    // Where things hang: a meter of sword, pickaxe, bow and crossbow, as they sit in a hand.
    struct Gear {
        const char* kind;
        Vec3 low, high, taken;  // taken: a point of it your hand goes to
    };
    const Gear gear[] = {{"weapon", {-4, -13, -14}, {4, 81, 14}, {}},
                         {"tool", {-5, -17, -29}, {5, 51, 29}, {0, 47, 0}},
                         {"bow", {-4, -51, -17}, {4, 51, 6}, {0, 38, 0}},
                         {"crossbow", {-33, -1, -23}, {33, 16, 32}, {0, 0, 18}}};
    const float unit = 0.7f / 64;
    for (const Gear& g : gear)
        for (int main = 0; main < 2; ++main)
            for (int place = 0; place < kBodyPlaces; ++place) {
                blocky::Bounds mesh;
                mesh.add(g.low), mesh.add(g.high);
                const Mat4 hung = gear_pose(g.kind, mesh, unit, place, main, down);
                bool clear = true;
                for (int c = 0; c < 8; ++c) {
                    const Vec3 at = transform_point(
                        hung, {c & 1 ? g.high.x : g.low.x, c & 2 ? g.high.y : g.low.y, c & 4 ? g.high.z : g.low.z});
                    clear = clear && (is_shoulder(place) ? at.z > 0.12f : std::fabs(at.x) > 0.16f);
                }
                check(clear, "what hangs on your body stays out of it");
                // A bow or crossbow only hangs at a hip when it's put there from the menu.
                const Hang hang = hang_of(g.kind);
                if (is_shoulder(place) || hang == Hang::Blade || hang == Hang::Upright)
                    check(body_place(transform_point(hung, g.taken), main, down) == place, "and you take it where it hangs");
            }
    const Mat4 tilted = translation({1, 1.6f, 2}) * rotation_y(0.7f) * rotation_x(-0.5f);
    const Vec3 spot = transform_point(body_frame(tilted, 0.7f), {0.2f, -0.5f, 0.1f});
    check(length(on_body(tilted, 0.7f, spot) - Vec3{0.2f, -0.5f, 0.1f}) < 1e-4f, "to the room and back to the body");

    Settings s = parse_settings("grab_hip = 40\ngrab_other_hip = -3\nhip_drop = 2\nbody_grab = off\n");
    check(!s.body_grab && s.grab_hip == 9 && s.grab_other_hip == -1 && near(s.hip_drop, 0.9f), "settings stay in range");
}

void test_interactions() {
    using namespace hvr;
    const Settings fresh;
    for (const Interaction& it : kInteractions) {
        check((it.on != nullptr) != (it.choice != nullptr) && (it.on || it.choice_on > 0), "an interaction has one switch");
        Settings s;
        it.set(s, !it.get(fresh));
        check(it.get(s) != it.get(fresh), "its switch turns");
        check(it.get(parse_settings(format_settings(s))) == it.get(s), "and is saved");
        int others = 0, same = 0;
        for (const Interaction& other : kInteractions) {
            others += &other != &it && other.get(s) != other.get(fresh);
            same += std::string(other.label) == it.label;
        }
        check(others == 0 && same == 1, "without turning another");
    }
    Settings s;
    s.climb_mode = 1;
    set_all_interactions(s, false);
    for (const Interaction& it : kInteractions) check(!it.get(s), "all off");
    check(s.climb_mode == 0 && s.controller_input && s.wall_fade, "and nothing else with them");
    reset_interactions(s);
    check(format_settings(s) == format_settings(fresh), "back as a new install has them");
    const Settings old = parse_settings("spyglass_zoom = 1\n");
    check(!old.raise_spyglass && near(old.spyglass_zoom, 4.0f), "a spyglass turned off by its zoom stays off");
}

void test_throw_arm() {
    using namespace hvr;
    const float dt = 1.0f / 72;
    const Vec3 ahead{0, 0, -1};
    // Winds up backward, throws forward and lets go at a given moment.
    const auto arm = [&](bool by_itself, int let_go_at, ThrowArm::Out& out) {
        ThrowArm a;
        for (int i = 0; i < 80; ++i) {
            Vec3 v;
            if (i >= 15 && i < 30) v = {0, 1, 3};                                         // back and up
            else if (i >= 30 && i < 48) v = Vec3{0.3f, 0.5f, -4} * std::sin((i - 30) / 18.0f * 3.14159f);
            out = a.step(i < let_go_at, v, ahead, by_itself, 1, dt);
            if (out.threw || out.tapped) return i;
        }
        return -1;
    };
    ThrowArm::Out out;
    int at = arm(true, 80, out);
    check(at > 38 && at < 46, "a throw goes off just past its fastest, not on the wind-up");
    check(out.threw && dot(out.way, ahead) > 0.98f && out.way.y > 0, "the way the hand went");
    check(out.power > 0.75f && out.power < 0.95f, "as hard as it went");
    at = arm(false, 80, out);
    check(at < 0, "it can wait for the trigger");
    at = arm(false, 42, out);
    check(at == 42 && out.threw && out.power > 0.75f, "letting go a little late still throws as hard");
    at = arm(true, 36, out);
    check(at == 36 && out.threw && out.power > 0.5f, "letting go early throws right then");
    at = arm(true, 12, out);
    check(at == 12 && out.tapped && !out.threw, "a short pull with a still hand is a tap");
    {
        ThrowArm a;
        bool kept = true;
        for (int i = 0; i < 60; ++i) kept = kept && !a.step(true, {0, 0.2f, 0}, ahead, true, 1, dt).threw;
        const ThrowArm::Out let = a.step(false, {}, ahead, true, 1, dt);
        check(kept && !let.threw && !let.tapped, "letting go of a held item with a still hand keeps it");
    }
    {
        ThrowArm a;
        int threw = 0;
        for (int i = 0; i < 60; ++i) threw += a.step(i < 40, {0, 0, i > 15 && i < 22 ? -4.0f : 0}, ahead, true, 1, dt).threw;
        check(threw == 1, "one pull throws once");
    }
    {
        CatchHand c;
        int tries = 0;
        for (int i = 0; i < 72; ++i) tries += c.step(true, true, dt);
        check(tries >= 6 && tries <= 12, "a closing hand keeps trying for a moment");
        c.step(false, true, dt);
        check(c.step(true, true, dt), "and tries again with the next squeeze");
        c.caught = true;
        check(!c.step(true, true, dt) && c.caught, "nothing more once it has something");
        CatchHand full;
        check(!full.step(true, false, dt) && !full.step(true, true, dt), "a grip that held something else doesn't catch");
    }
    {
        GuardMotion g;
        check(!g.step(true, {0, 1, 0}, dt), "a weapon just raised isn't moving yet");
        bool moving = false;
        for (int i = 1; i < 10; ++i) moving = g.step(true, {0.03f * i, 1, 0}, dt);
        check(moving && g.velocity.x > 1.5f, "a sweeping one is");
        for (int i = 0; i < 20; ++i) moving = g.step(true, {0.27f, 1, 0}, dt);
        check(!moving, "and held still it isn't again");
    }
    check(parse_held("spear+throws+hp5/10").throws && !parse_held("spear").throws, "what the plugin can throw");
    {
        BowDraw bow;
        bow.quick = true;
        bow.carrying = true;
        BowDraw::Out o = bow.step_draw(true, true, false, false, 0.6f, true, true, dt);
        check(!bow.nocked && !bow.drawn && bow.carrying, "an arrow from your back waits for the string");
        o = bow.step_draw(true, true, false, true, 0.1f, true, true, dt);
        check(o.took && bow.nocked && !bow.carrying, "and goes on as it gets there");
        BowDraw dropped;
        dropped.carrying = true;
        dropped.step_draw(true, false, false, true, 0.1f, true, true, dt);
        check(!dropped.carrying && !dropped.nocked, "letting go on the way puts it back");
    }
}

void test_lunges_and_throwing_pose() {
    using namespace hvr;
    const Vec3 gaze{0, 0, -1};
    const Vec3 up = normalize(Vec3{0.3f, 0.2f, -1}), down = normalize(Vec3{1, -1, 0});
    check(near(length(lunge_way(up, gaze) - up), 0), "a leap aimed up stays as aimed");
    const Vec3 level = lunge_way(down, gaze);
    check(near(length(level), 1) && level.x > 0.99f && near(level.y, -std::sin(kLungeLow)), "a leap aimed down goes level, the same way");
    check(lunge_way({0, -1, 0.01f}, gaze).z < -0.9f, "aimed at your feet, it goes where you look");
    const Mat4 back = translation({1, 2, 3}) * rotation_x(2.5f);  // pointing back over the shoulder
    const Mat4 ready = throwing_pose(back, gaze, 1);
    check(near(length(transform_direction(ready, {0, 1, 0}) - gaze), 0) && near(position_of(ready).x, 1),
          "a spear about to be thrown points where you look");
    bool turned = true;
    for (int i = 0; i <= 20; ++i) {
        const Mat4 at = throwing_pose(back, gaze, static_cast<float>(i) / 20);
        const Vec3 x = transform_direction(at, {1, 0, 0}), y = transform_direction(at, {0, 1, 0}), z = transform_direction(at, {0, 0, 1});
        turned = turned && near(length(x), 1) && near(length(y), 1) && near(dot(y, z), 0) && near(length(cross(x, y) - z), 0);
    }
    check(turned, "and only turns on the way there");
    ThrowArm arm;
    arm.step(true, {}, gaze, true, 1, 0.1f);
    check(!arm.winding(), "a tap isn't a throw being readied");
    arm.step(true, {}, gaze, true, 1, 0.1f);
    check(arm.winding(), "a held trigger is");
    held::ItemInfo daggers, sword;
    check(daggers.parse(R"({"id":"D","dual":true})") && daggers.dual && sword.parse(R"({"id":"S"})") && !sword.dual,
          "daggers are one in each hand");
}

int main() {
    test_lunges_and_throwing_pose();
    test_throw_arm();
    test_interactions();
    test_backpack();
    test_pack_pages();
    test_pack_chest();
    test_body_grab();
    test_guard();
    test_strings();
    test_world_ui();
    test_fists();
    test_swing_trail();
    test_trigger_attack();
    test_two_hands();
    test_bow();
    test_ammo();
    test_wrist();
    test_item_models();
    test_draw_batch();
#ifdef TEST_CALL_GUARD
    test_call_guard();
#endif
    test_wall_fade();
    test_text_entry();
    test_offhand();
    test_game_link();
    test_radial();
    test_damage_buzz();
    test_teleport();
    test_hand_moves();
    test_glider();
    test_leaving_a_boat();
    test_rowing();
    test_comfort();
    test_window_fit();
    test_food_use();
    test_morsel();
    test_anvil();
    test_benches();
    test_hands_on();
    test_held_moves();
    test_plugin_release();
    test_hytale_keys();
    test_talk_button();
    test_first_steps();
    test_stereo_math();
    test_view_cover();
    test_screen_placement_and_hits();
    test_held_map();
    test_map_controls();
    test_hand_hotbar();
    test_ui_skin();
    test_rigid_inverse();
    test_stick();
    test_settings_round_trip();
    test_item_shape();
    if (g_failures == 0) std::printf("all core tests passed\n");
    return g_failures == 0 ? 0 : 1;
}
