// Everything you do with your hands and body in VR, each with its own switch:
// the VR menu's Interactions tab shows this list, in this order. A new one
// needs a bool in Settings, a line in visit_fields (settings.cpp) and a line
// here. Settings that belong to one (a size, a choice) go in the menu's
// interaction_details, which shows them under it while it's on.
#pragma once

#include "settings.h"

namespace hvr {

struct Interaction {
    const char* group;  // the heading it's under; those of one group are next to each other
    const char* label;
    const char* hint;
    bool Settings::*on;       // its switch, or null when it's a choice where 0 is off:
    int Settings::*choice = nullptr;
    int choice_on = 0;        // what switching it on picks
    bool needs_plugin = true;  // does nothing without the server plugin

    bool get(const Settings& s) const { return on ? s.*on : s.*choice != 0; }
    void set(Settings& s, bool value) const {
        if (on) s.*on = value;
        else s.*choice = value ? choice_on : 0;
    }
};

inline constexpr Interaction kInteractions[] = {
    {"Moving", "Climb with your hands",
     "Hold a grip with that hand on a block and pull yourself along. Let go while pulling to leap. Pull up until "
     "you look over a ledge to get up on it. Doors, chests and benches still open.",
     nullptr, &Settings::climb_mode, 2},
    {"Moving", "Swim with your arms",
     "In water, pull your hands back to swim where you look, or down to go up. The stick swims too.",
     &Settings::swim_strokes},
    {"Moving", "Fly gliders with your body",
     "Lower one hand to turn that way. A relaxed hold flies level: point your hands ahead to dive, or pull them "
     "well back to slow down. Off, the stick flies them.",
     &Settings::glider_lean},
    {"Moving", "Row boats with the oars",
     "Squeeze a grip with your hand on an oar. Hands up puts its blade in the water: push both ahead to go, one to turn, "
     "or hold them still to stop. Rowing harder sprints. Off, or with your hands off the oars, the stick steers.",
     &Settings::row_boats},
    {"Moving", "Turn along with your boat",
     "Your view turns as the boat does, so you stay facing its bow. Off, it turns underneath you.",
     &Settings::turn_with_boat},
    {"Moving", "Crouch for real", "Crouching in your room crouches your character. Not while Seated is on (World tab).",
     &Settings::real_crouch, nullptr, 0, false},
    {"Moving", "Walk when you move in your room",
     "Your character steps to where your head is, so leaning and walking around work. Not while Seated is on.",
     &Settings::room_walk, nullptr, 0, false},
    {"Moving", "Stay off benches and chests",
     "Walking up to one leaves you standing at it, and moving in your room never lifts you onto a block. Jump to get up. "
     "Off, Hytale walks you up onto anything a block high.",
     &Settings::stay_off_benches},

    {"Blocks and crafting", "Use blocks by grabbing them",
     "Squeeze either grip with your hand at a door, chest, bench or lever to use it, or at a plant to pick it. Your hand "
     "lights up there.",
     &Settings::grab_blocks},
    {"Blocks and crafting", "Craft by hand at benches",
     "Squeeze the right grip looking at a bench, grip what you want to make, then hold a grip for the tool and do the "
     "work. Furnaces and campfires: carry things in and out. Off: the benches' own menus, which stay shut while this is on.",
     &Settings::hand_craft},
    {"Blocks and crafting", "Use and place where your hand points",
     "Hytale's camera turns to your hand's target for the moment you click. Off, things go where you look.",
     &Settings::aim_actions_by_hand, nullptr, 0, false},

    {"Items", "Grab items off your body",
     "Squeeze the grip with a hand behind your shoulder to take out what hangs there. At your side, squeeze and pull it "
     "out. The same grab again puts it back and takes out what you held before.",
     &Settings::body_grab, nullptr, 0, false},
    {"Items", "Open your inventory as a backpack",
     "Tap X, or squeeze a grip at the small of your back. Grip takes things out, the trigger half of them. The signs "
     "on it are for crafting, memories and sorting. Hold X for Hytale's own inventory. Off, X always opens that one.",
     &Settings::backpack},
    {"Items", "Go through chests by hand",
     "A chest you open stands as rows over your backpack's, and your hands move things between them. A tap of the trigger "
     "sends a stack across. Needs the backpack above. Off, chests open on Hytale's own screen.",
     &Settings::chest_by_hand},
    {"Items", "Touch the hotbar to pick a slot",
     "With the hotbar on your other hand. Off, it only shows, and the stick switches items.",
     &Settings::touch_hotbar, nullptr, 0, false},
    {"Items", "Eat and drink at your mouth",
     "Bring the food or drink itself to your mouth. Off, hold the use trigger to eat.", &Settings::eat_by_hand},
    {"Items", "Hold the map in your other hand", "Off, it opens on the panel in front of you.", &Settings::held_map,
     nullptr, 0, false},
    {"Items", "Raise a spyglass to your eye", "It zooms while you look through it.",
     &Settings::raise_spyglass},
    {"Items", "Health, stamina, mana and time on your wrist", "Turn the back of your other wrist to your eyes, like a watch.",
     &Settings::wrist_display},

    {"Fighting", "Swing to hit", "Off, only the trigger attacks.", &Settings::swing_to_hit, nullptr, 0, false},
    {"Fighting", "Hit with either fist",
     "Your other hand hits and breaks things too while it's empty, whatever the main one holds. With both empty, each "
     "trigger punches with its own hand. Off, only the main hand hits.",
     &Settings::both_fists},
    {"Fighting", "The trigger strikes at once",
     "With a weapon. Keep the trigger down to charge its held move after that. Off, Hytale strikes as you let go.",
     &Settings::trigger_strikes},
    {"Fighting", "Swing or throw to let go of a charge",
     "Hold the trigger to charge a sword's thrust, a throw or a cast, then swing or throw to let it go.",
     &Settings::swing_releases_charge},
    {"Fighting", "Hold weapons and tools with both hands",
     "Put your other hand on the yellow area, hold its grip button, and both hands point the item.",
     &Settings::two_hand_grip},
    {"Fighting", "Throw with your arm",
     "Hold the trigger, throw, and let go: a spear, a bomb or a kunai leaves your hand the way and as fast as it moved.",
     &Settings::throw_by_hand},
    {"Fighting", "Catch thrown things",
     "Squeeze the grip of an empty hand as a spear, a bomb or a stone flies past it.", &Settings::catch_thrown},
    {"Fighting", "Raise a shield to block", "Hold it up in front of you. Off, the use trigger blocks.",
     &Settings::raise_shield},
    {"Fighting", "Parry by moving", "Move your weapon or shield into a blow to stop it. It costs no stamina.",
     &Settings::parry},
    {"Fighting", "Hold it in front of you while blocking",
     "Your shield turns to face ahead and your weapon crosses in front of you, as Hytale's characters block.",
     &Settings::guard_pose},

    {"Bows and crossbows", "Take arrows from over your shoulder",
     "With a bow out, pull the trigger behind your shoulder, keep it down and bring the arrow to the string. Taking the "
     "string itself still works too.",
     &Settings::back_arrows},
    {"Bows and crossbows", "Bows are ready as fast as you pull",
     "Off, a full shot takes Hytale's own 1.2 seconds, however fast you pull.", &Settings::quick_bow},
    {"Bows and crossbows", "Point a crossbow at the floor to reload", "Hold it there for a moment.",
     &Settings::crossbow_floor_reload},
    {"Bows and crossbows", "Pull a crossbow's string back to reload",
     "Hold your other hand's trigger at the yellow spot over its stock and pull back.",
     &Settings::crossbow_string_reload},

    {"Playing with others", "Other players see your arms move",
     "Wave, point or hold something up. They need no mod. The world you play in needs the server plugin.",
     &Settings::show_hands_to_others},
};

inline void set_all_interactions(Settings& s, bool on) {
    for (const Interaction& it : kInteractions) it.set(s, on);
}

// Each as a new install has it.
inline void reset_interactions(Settings& s) {
    const Settings fresh;
    for (const Interaction& it : kInteractions) {
        if (it.on) s.*it.on = fresh.*it.on;
        else s.*it.choice = fresh.*it.choice;
    }
}

}  // namespace hvr
