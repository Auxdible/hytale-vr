// Draws the VR view in cinema mode: Hytale's window on a big screen in a dark
// room with a floor, plus the controllers and their laser pointers.
#pragma once

#include "../core/ammo_label.h"
#include "../core/blocky_model.h"
#include "../core/swing_trail.h"
#include "../core/vrmath.h"
#include "gl_api.h"

#include <cstdint>
#include <vector>

namespace hvr {

// The palm, from a controller's pose: where a hand closes around the grip.
constexpr Vec3 kPalm{0, -0.025f, 0.07f};

struct HandView {
    bool valid = false;
    Mat4 pose;              // standing space
    bool laser = false;
    float laser_length = 0;
    bool hovering = false;  // laser is on the screen
    float glow = 0;         // lit up: 0.5 near a handle it can take hold of, 1 holding it
    // Closed around an item: where the palm is drawn instead (standing space),
    // and how the hand itself turns and grows about it (meters).
    bool placed = false;
    Mat4 palm;
    Mat4 fist;
};

// An item drawn from its own model.
struct ItemView {
    bool shown = false;
    Mat4 model;                                          // its mesh to standing space
    const std::vector<blocky::Vertex>* mesh = nullptr;
    uint64_t mesh_serial = 0;                            // changes with the mesh
    const uint8_t* rgba = nullptr;                       // top row first
    int width = 0, height = 0;
    uint64_t texture_serial = 0;                         // changes with the texture
};

// An item of its own in the world, not in a hand.
struct LooseItem {
    ItemView view;
    float light = 1;  // times the light on the hands
};
// A few letters floating in the world.
struct LooseLabel {
    Mat4 model;
    const AmmoPicture* picture = nullptr;
    uint64_t serial = 0;  // changes with the picture
};

struct SceneView {
    Screen screen;
    bool sheet = false;  // the screen is a map held in a hand: paper around and behind it
    const AmmoPicture* sheet_hints = nullptr;  // what's written along its top
    uint64_t sheet_hints_serial = 0;           // changes with the picture
    bool floor = true;
    Vec3 eye;
    HandView hands[2];
    ItemView items[2];  // in the left and right hand
    std::vector<LooseItem> loose;  // what's on the anvil and floats over it
    std::vector<LooseLabel> loose_labels;
    bool dot = false;
    float dot_u = 0, dot_v = 0;
    // A piece of the HUD (the hotbar) on a small panel, in the world view.
    bool hotbar = false;
    Mat4 hotbar_model;
    float hotbar_uv[4] = {0, 0, 1, 1};  // u, v of the bottom-left corner, then width, height
    bool hud_cut = false;               // a piece is left out of the HUD's own panel
    float hud_cut_uv[4] = {0, 0, 1, 1};
    // The hotbar drawn by the mod itself: what's behind the items, the items and what's in front.
    // It's seen through walls, as the HUD is, and your hands go over it.
    struct Hotbar {
        bool shown = false;
        Mat4 model;  // for both pictures
        const AmmoPicture* back = nullptr;
        const AmmoPicture* front = nullptr;
        uint64_t back_serial = 0, front_serial = 0;  // change with the pictures
        std::vector<LooseItem> items;                // as bright as their light says, by day and night
    } own_hotbar;
    float blackout = 0;  // 0..1: how black the world is (your head is in a block); the HUD and hands stay
    float vignette = 0;  // 0..1: how dark the edges of the view are (comfort while moving)
    // 0..1: looking through a spyglass: all but a round lens in the middle goes dark, and the hands are hidden.
    float scope = 0;
    // Your character's arms on the controllers (else blocky hands), and meters per model unit.
    bool character_arms = true;
    float arm_scale = 1.0f / 32.0f;
    float light = 1.0f;  // how lit the hands are: 1 in daylight, lower at night and in caves
    // Where your other hand can take hold of the item: a yellow sleeve around
    // its handle (standing space, a unit cube scaled to size). 0 hides it.
    float grip_area = 0;  // 0..1: how strongly it shows
    Mat4 grip_area_model;
    // Where your other hand goes to reload a crossbow or take a bow's string, marked the same way.
    float reload_area = 0;
    Mat4 reload_area_model;
    // How many shots are left, on a small panel beside the weapon.
    bool ammo = false;
    Mat4 ammo_model;
    const AmmoPicture* ammo_picture = nullptr;
    uint64_t ammo_serial = 0;  // changes with the picture
    // Health, stamina, mana and the time, on the back of your wrist.
    bool wrist = false;
    Mat4 wrist_model;
    const AmmoPicture* wrist_picture = nullptr;
    uint64_t wrist_serial = 0;  // changes with the picture
    // The word over an empty crossbow's reload spot.
    bool reload_label = false;
    Mat4 reload_label_model;
    const AmmoPicture* reload_picture = nullptr;  // never changes
    // Behind the blade in each hand while it's swung (standing space).
    std::vector<TrailVertex> trails[2];
    std::vector<TrailVertex> strike;  // and the one for an attack with the trigger
    // A line from the item hand to what Hytale will interact with.
    bool target = false;
    int target_hand = 1;
    Vec3 target_from, target_point;  // from the palm, or the front of something pointed
    // The teleport arc (standing space), and the ring where you'd land.
    static constexpr int kArcDots = 18;
    bool arc = false;
    bool arc_lands = false;  // else it's drawn red, without the ring
    Vec3 arc_dots[kArcDots];
    Vec3 arc_landing;
    float arc_ring = 0.35f;  // meters across, halved
};

class EyeTarget {
public:
    bool resize(int width, int height);
    void destroy();
    GLuint fbo() const { return fbo_; }
    GLuint texture() const { return color_; }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    GLuint fbo_ = 0, color_ = 0, depth_ = 0;
    int width_ = 0, height_ = 0;
};

class Scene {
public:
    bool init();
    void destroy();
    // Copies the game window's finished frame into the screen texture.
    void capture_window(int width, int height, GLuint source_fbo);  // source 0 = the window
    float screen_aspect() const { return height_ > 0 ? static_cast<float>(width_) / height_ : 16.0f / 9.0f; }
    void render(const EyeTarget& target, const Mat4& projection, const Mat4& view, const SceneView& scene);
    // Over an eye image already drawn by Hytale: the HUD panel (premultiplied
    // texture on scene.screen) and the controllers.
    // Hytale's depth of the world and the held item, for the hands to be drawn
    // in, so blocks and the item can be in front of your fingers.
    struct HandDepth {
        GLuint fbo = 0;
        int width = 0, height = 0;
        GLint depth_func = 0;
        Mat4 view_projection;  // standing space to that depth's clip space
    };
    void render_overlay(GLuint fbo, int width, int height, const Mat4& projection, const Mat4& view,
                        const SceneView& scene, GLuint hud_texture,
                        const HandDepth* depth = nullptr);
    // How bright the middle of an eye image is (0..1, perceived), from a small
    // copy read back a frame later so nothing waits on the GPU. Negative
    // until the first reading arrives.
    float measure_brightness(GLuint fbo, int width, int height);

private:
    void draw_hands(const Mat4& vp, const SceneView& scene, bool in_world = false);
    void draw(int first, int count, const Mat4& view_projection, const Mat4& model, int mode, const float color[4]);

    GLuint program_ = 0, vao_ = 0, vbo_ = 0;
    bool depth_ok_ = true;  // sharing Hytale's depth hasn't failed
    GLint u_light_ = -1, u_mvp_ = -1, u_model_ = -1, u_mode_ = -1, u_color_ = -1, u_eye_ = -1, u_tex_ = -1, u_size_ = -1, u_uv_ = -1;
    GLuint screen_fbo_ = 0, screen_texture_ = 0;
    bool upload_arms();
    GLuint arm_vao_ = 0, arm_vbo_ = 0, arm_texture_ = 0;
    const void* arm_model_ = nullptr;  // the character model on the GPU
    int arm_first_[2] = {}, arm_count_[2] = {}, arm_hand_[2] = {};  // arm_hand_: where the hand starts
    struct ItemBuffers {
        GLuint vao = 0, vbo = 0, texture = 0;
        uint64_t mesh = 0, image = 0;  // the serials of what's on the GPU
        int count = 0;
    } items_[2];
    std::vector<ItemBuffers> loose_items_;  // as many as were ever shown at once
    void draw_item(ItemBuffers& buffers, const ItemView& item, float light, const Mat4& vp);
    void draw_trails(const Mat4& vp, const SceneView& scene);
    GLuint trail_vao_ = 0, trail_vbo_ = 0;
    struct Label {
        GLuint texture = 0;
        uint64_t image = 0;  // the serial of what's on the GPU
    } ammo_label_, reload_label_, wrist_label_;
    std::vector<Label> loose_labels_;
    std::vector<ItemBuffers> hotbar_items_;
    Label hotbar_back_, hotbar_front_;
    Label sheet_label_;
    void draw_label(Label& label, const Mat4& vp, const Mat4& model, const AmmoPicture* picture, uint64_t serial);
    GLuint light_fbo_ = 0, light_texture_ = 0, light_pbo_ = 0;
    bool light_pending_ = false;
    int light_age_ = 0;  // frames since it was copied
    int width_ = 0, height_ = 0;
    Vec3 eye_;
};

}  // namespace hvr
