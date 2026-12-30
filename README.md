# Hytale VR

Play Hytale in a SteamVR headset. Hytale VR loads inside Hytale itself, the way
shader mods do, and adds an in-game VR menu.

You need Windows, Hytale, SteamVR and a headset that works with it. Touch and Index
controllers have a button for everything; on Vive wands some share the trackpads (see
[Controls](#controls)).

Hytale VR is a fan project. Hypixel Studios doesn't make or support it, and doesn't
support mods of Hytale's client at all, so an update of Hytale can break it, and you
use it at your own risk.

## What it does

- **In-game VR menu.** Press `F6` (or `Y` on the left controller) to open it.
  Start and stop VR, place the screen, and change controls without leaving the game.
- **Standing in the world.** In a world, Hytale's own renderer
  draws each frame once per eye, so you see real 3D around you. Your head aims,
  the right stick turns you (snap or smooth), and the HUD floats on a panel in
  front of you. Your controllers show as gray hands, the hotbar sits
  over your left hand, and swinging the controller hits. The stick walks where
  you look (or where your other hand points), crouching in your room crouches
  your character, and Aim with your hand (optional) has Hytale aim where the
  right controller points. Optional room-scale: the view stays put while your
  character steps after your head.
- **Comfort.** Steady view smooths Hytale's camera sway out of what you see,
  the edges darken while the stick moves or turns you, the world fades to black
  while your head is in a block (with the server plugin), and Hytale's own view
  bobbing, camera shake and sprint zoom are switched off, and its field of view
  raised, in its settings file for you (the original is kept as
  `%LOCALAPPDATA%\HytaleVR\hytale_settings_before_vr.json`, and
  `Uninstall.bat` puts it back). You can also move by teleporting instead of
  walking (World tab, off by default; needs the server plugin on the world).
- **Sharpness.** By default Hytale draws as many pixels as each eye's image in
  the headset has, for a sharp picture that isn't wasteful. Untick "Sharpness to match the headset" in the World
  tab to set it with the slider instead.
- **Hytale on a big screen in VR** for everything else (main menu, loading), in
  a dark room with a floor.
- **Real items in your hands.** With the server plugin, what you hold is drawn
  from its own model, a mod's items included: your fingers close around
  handles, a bow's string follows your pulling hand, and a glider is held by
  both bars. Without it, Hytale's own drawing is moved into your hand.
- **Row boats with real oars.** Take them with your grips and row: each oar
  pushes its own side, and rowing harder goes up to sprint speed. Your view turns
  with the boat (needs the server plugin). The stick still steers, too.
  Hold A to get out.
- **Everyone in VR is seen moving.** Nod, wave, point or hold something up, and
  everyone in the world sees your character do it, without any mod on their side.
  That goes for the host and for friends who join in VR, several at once. The
  host's world needs the server plugin. Your left wrist isn't shown, slow
  arm movements go in small steps, and a held item is always in your character's
  right hand.
- **Vibration.** The controllers buzz as you swing, draw a bow, and take damage
  (harder for a bigger hit; needs the server plugin). The Controls tab sets how
  strongly, or turns it off.
- **Laser pointer.** Point at the screen and pull the trigger to click.
- **Controller play.** Move, look, jump, sprint, crouch, attack, use, inventory and hotbar.
- **Renderer log.** One button writes how Hytale draws a frame (render targets,
  shaders, uniform buffers, draw calls) to `%LOCALAPPDATA%\HytaleVR\logs`.

## Playing with friends

The server plugin works for everyone in VR in a world, not only its host. The
host's PC needs the plugin, and each VR player this mod, all of the same version. The
VR menu says so when they differ.
There's nothing to set up: the mod and the plugin talk through Hytale's own
connection. With it, friends in VR get what the host gets, crafting by hand and
the backpack included. A dedicated server needs `files\HytaleVR.jar` from the
package in its mods folder. On a server without the plugin, VR still works as
described here, less what needs the plugin.

## Install

1. Download `HytaleVR-<version>.zip` from the
   [latest release](https://github.com/Auxdible/hytale-vr/releases/latest) and
   extract all of it.
2. Run `Install.bat`. It finds Hytale (or asks for `HytaleClient.exe`), copies
   `opengl32.dll` next to `HytaleClient.exe`, and puts everything else in
   `%LOCALAPPDATA%\HytaleVR`. The server plugin goes in
   `%APPDATA%\Hytale\UserData\Mods`, for the worlds you host. The files aren't
   signed, so Windows may ask first.
3. Start Hytale, press `F6`, and choose **Enter VR**.

`Uninstall.bat` removes it and puts back Hytale's own view bobbing, camera
shake, sprint zoom and field of view settings. A Hytale update replaces
Hytale's game folder and with it `opengl32.dll`; run `Install.bat` again if VR
stops showing up. Your VR settings are outside that folder, so they're kept.
To update, run the new version's `Install.bat` over the old one.

Aurora Shaders uses the same `opengl32.dll` file name, so the two can't run
together yet. The installer asks before setting Aurora aside and the uninstaller
puts it back.

## If something goes wrong

- **F6 does nothing.** A Hytale update removed `opengl32.dll`. Run `Install.bat` again.
- **Much is missing in VR** (backpack, climbing, real items): the world doesn't have
  the server plugin, or has another version. Turn on HytaleVR in the world's mods, and
  look for a red line at the top of the VR menu.
- **Anything else.** Open an
  [issue](https://github.com/Auxdible/hytale-vr/issues) with what you did, your headset
  and `hytalevr.log` ("Open logs folder" in the VR menu's General tab). Hytale VR
  sends nothing anywhere by itself. The log has your Windows user name in its folder
  paths, so look it over first.

## Controls

| Control | Action |
| --- | --- |
| Laser + right trigger | Click what you point at |
| Right trigger | Attack / break (left click). A weapon strikes at once, with a streak where it goes |
| Left trigger | Use / place (right click) |
| Left stick | Move (a light push walks slowly), click to sprint |
| Left stick click in menus | SteamVR's keyboard, to type in the text box you clicked (B or another click closes it) |
| Left stick forward, then let go, with Move by teleporting | Aim an arc, then go where it lands (pull back to cancel) |
| Right stick | Turn (in the world; flick up/down for the hotbar), look, or scroll in menus |
| A | Jump |
| B | Back (Esc) |
| X (tap), or either grip with that hand at the small of your back | Open your inventory as a backpack in front of you. X or B closes it |
| X (hold) | Hytale's own inventory screen |
| In the backpack: grip | Take a whole stack out; let go at another pocket to put it there or swap, away from the pack to throw it out |
| In the backpack: trigger | Hold it to take half of a stack; a quick pull sends the stack to the hotbar or back, or puts armor on you. While you carry something, the other button puts one down |
| In the backpack: a sign (BAG, CRAFTING, MEMORIES, ALL ITEMS, SEARCH, SORT BAG, CLOSE...) | Touch it and squeeze either button. In Crafting, touching a recipe shows what it takes and the trigger makes it, over and over while held. All Items is Creative's library: trigger for one, grip for a stack |
| In the backpack: SEARCH | Type part of a name on SteamVR's keyboard. In the bag everything else dims; Crafting, Memories and All Items show only what matches. CLEAR ends it |
| Open a chest | Its slots stand over your bag's, and your hands move things between them. A quick pull of the trigger sends a stack across, and signs sort the chest, take all or put all. X or B closes it |
| In the backpack: grip on the bag itself | Move the pack |
| Y (tap) | VR menu |
| Y (hold), right stick toward an action, let go of Y | Chat, map, player list, drop item, off hand, creative tools, a command, voice chat on or off, or emotes. "Choose the actions" (Controls tab) adds game mode, screenshot and inventory, or takes some away |
| Emotes: laser + trigger | Pick one from Hytale's wheel; B closes it |
| Left grip | Crouch (or crouch for real) |
| Either grip, with that hand on a block | Hold on and pull yourself along; let go while pulling to leap. Pull up until you look over a ledge, and you get up on it, also when you let go there |
| In water, pull your hands back or down | Swim where you look, or up |
| Gliding, lower one hand | Turn that way |
| Gliding, point both hands ahead, or pull them well back | Dive, or slow down (a relaxed hold flies level) |
| Other hand's grip, on the yellow area of a weapon or tool | Hold it with both hands: both point it, until you let go |
| Right trigger on a bow's yellow string | Take the string; pull back, let go to shoot |
| Right trigger behind a shoulder, with a bow out | Take an arrow; keep the trigger down and bring it to the string |
| Bring the food or drink itself to your mouth, or hold left trigger | Eat or drink (not in Creative) |
| Left grip + left trigger with food | Place it |
| Either grip, with that hand behind a shoulder | Take out what hangs there: a bow, gun or staff on the left, and what your sides had no room for on the right. The same grab again puts it back and takes out what you held before |
| Right grip at your side, then pull your hand away | Take out what hangs there: your sword from the left, a pickaxe or other tool from the right. Again to put it back |
| Either grip, with that hand at a door, chest, bench, lamp or plant | Use it, or pick the plant. Your hand lights up there |
| Right grip looking at a bench, or either grip with that hand at it | Craft by hand there. Reach for one of the things that float up and grip it; what it takes shows on the right. The signs on the left go back (so does B), make more at once and make the bench better, and those along its front turn pages. Hytale's menu for it stays shut |
| Either grip at the bench, once you've picked something | Hold the tool while you squeeze, and do the work: hammer (anvil, armor, tools, furniture, blocks), chop (Chef's Stove), shake (alchemist) or stir in circles (arcanist, farmer) |
| A metal bar in your hand, touched to the anvil or Armorer's Workbench | Lay that one down right away |
| Either grip on something floating at a furnace, campfire, tanning rack or salvager | Carry it. Let go low over the bench to put it in, or away from it to take it out. The sign in front lights the fire or puts it out |
| Right grip (tap) | Interact (F) with what you look at: benches, doors, chests, mount and dismount (Shift in menus) |
| Right grip + A / B / X / Y | Hytale's Ability 1 / 2 / 3 / 4 (signature moves, runes, crossbow reload) |
| Right grip + right stick click | Pick block (middle click) |
| Right grip + right stick left or right | Rotate the block you're placing |
| Right grip + right stick up or down | Next item in your other hand (shield, torch), from the utility slots in your inventory |
| Right grip + left stick click | Open chat and the keyboard; Enter sends |
| Hold right trigger, throw, let go | Throw a spear, bomb, kunai or stone the way and as fast as your hand moved. A tap throws where you point, or stabs with a spear |
| Punch with either empty hand | Hit and break things, also beside a bow or anything else the other hand holds |
| Left trigger with both hands empty | Punch with the left hand; hold it to keep going |
| Hold right trigger, then swing | Let go of a charged move: a sword's thrust (after its first strike), a staff's cast |
| Move your weapon or shield into a blow | Parry it, without spending stamina |
| Grip of an empty hand, as something thrown flies past it | Catch it |
| Raise your other hand with a shield | Block; the shield turns to face ahead |
| Other hand's trigger on a crossbow's yellow spot, then pull back | Reload it: the string comes back with your hand and locks |
| Point a crossbow at the floor for a moment, standing up | Reload it (Ability 4) |
| Turn the back of your other wrist to your eyes | Health, stamina, mana and the time of day show on it, like a watch, and the hotbar over that hand makes way. Reach for the hotbar to bring it back |
| Open the map | It's a sheet in your other hand; point at it with your main hand and hold the trigger to drag it |
| On the map: left stick, right stick up or down | Move it, zoom |
| On the map: hold both triggers, move your hands apart or together | Zoom in or out |
| On the map: A, X, other trigger, B | Find yourself, put a marker where you point, Hytale's menu there, close |
| Raise a spyglass to your eye | Look through it (zooms, and reveals map markers) |
| Touch the hotbar | Pick that slot. The off hand's slot at the left only shows what's in it; hold Y to change that. Does nothing while both hands hold a weapon or a bow's string, and it's hidden while the VR menu is open |
| Off hand items: push the right stick toward one, let the stick go | Take it out, or "Nothing" to put it away. Y or B closes |
| Right stick click (tap) | Recenter |
| Right stick click (hold) | Talk to other players (Hytale's Push to Talk), until you let go |

Your gear hangs on your body, where you can see it: your sword at your left side,
a tool at your right one, and your bow, gun or staff on your back with its end
over your left shoulder. A second weapon or tool goes over the right one. It
lights up when your hand can take it, and it's gone from there while you hold it.
"Show them on your body" (Interactions tab of the VR menu) hides it. "Grab items off your
body" there turns the grabs off too, or picks a hotbar slot for each place. If
your sides are too high or low for you, "Hips below your eyes" moves them.
Without the server plugin nothing shows, and the places hold hotbar slots 1 to 4:
right shoulder, left shoulder, right side, left side.

The wrist display needs the server plugin on the world. So does the
hotbar on your hand; without the plugin it's a piece of Hytale's HUD, health bar
included. The HUD in front of you shows the hotbar and health bar as well; "Bottom of
the HUD in front of you" (World tab) can leave out the hotbar, or both.

Bows, crossbows and guns show how many shots are left beside your hand: the
arrows loaded in a crossbow ("3/6"), or the arrows on you for a weapon that
shoots straight from your bag ("24"). It needs the server plugin on the world.

An empty crossbow says RELOAD over the yellow spot. Pulling its trigger empty
reloads it too.

A bow shoots as hard as you pulled it, the moment you let go. That needs the
server plugin on the world. Without it, or with "Bows are ready as fast as you
pull" (Interactions tab) off, a full shot leaves once Hytale has counted its own 1.2
seconds, even if you let go sooner.

Climbing and arm strokes need the server plugin on the world, and don't work on
servers without it. Your hand lights up a little at a block it can hold. Doors,
chests and benches can't be held, so the right grip still opens them. "Climb
with your hands" and "Swim with your arms" (Interactions tab) limit climbing to ladders
and vines, or turn either off.

Walking up to a bench or chest leaves you standing at it; jump to get up on it.
Moving in your room doesn't lift you onto blocks either, but a push of the stick
walks you up them as in Hytale. That needs the server plugin too. "Stay off
benches and chests" (Interactions tab) turns it off.

Each of these moves of your hands and body has its own switch in the VR menu's
Interactions tab: climbing, swimming, using blocks by hand, crafting by hand at
benches, grabbing items off your body, eating at your mouth, throwing, catching,
parrying and the rest. "All off" leaves the buttons, "Back to normal" sets them as
a new install has them.

With "Swap the sticks" (Controls tab), the left and right stick trade places in
this list, clicks and the right grip's pick and rotate included. "Left-handed"
swaps the triggers, laser and item hand.

On Vive wands the menu buttons are Y (left) and B (right). Clicking the lower part
of the left trackpad is X and the rest of it sprints; the lower part of the right
one is the stick's click and the rest is A.

Your first world greets you with a list of the main controls, ticked off as you try
them. B closes it for good; the Controls tab can show it again.

Bindings can be changed in SteamVR's controller settings. The controllers press
the keys you've set in Hytale's own controls, also when you change them while
playing. A control needs a plain keyboard key for that: one with only a mouse
button, or a key together with Ctrl, Shift or Alt, keeps the key from
`settings.ini` (the `key_` lines, SDL scancodes).

Hytale has no keyboard key for Ability 4 (the crossbow's manual reload), so Hytale
VR binds it to F13 in Hytale's settings, from the next time Hytale starts. It gives
Push to Talk F14 and Toggle Voice Chat F15 in the same way, in place of the key
Hytale gave them. If you've set a key for one of these yourself, that one stays.
`key_talk = 0` and `key_voice = 0` leave them alone, and uninstalling puts them back.
Talking needs Hytale's voice chat on, and set to Push to Talk; its Voice Activity
mode needs no button.

Walking slowly holds Hytale's Walk key: keep Walk Behavior on Hold in Hytale's
controls. Switching your other hand's item goes
through the server plugin. On a server without it, it taps Z (`key_offhand`) with
Hytale's Utility Quick Swap, which Install.bat turns on. While you ride a boat or mount, the left stick steers it as it is
(A and D turn) instead of walking where you look.

## How it works

Windows loads `opengl32.dll` from the game's folder before System32, so Hytale
loads Hytale VR's `opengl32.dll`. It forwards every OpenGL call to the real
driver and watches a few: the end of each frame (`wglSwapBuffers`), shader and
program creation, framebuffer binds and draw calls. At the end of each frame it
draws the VR menu with Dear ImGui, copies the finished frame to a texture, and
draws the VR view for SteamVR. Controller input reaches Hytale as ordinary
keyboard and mouse input. Hooks on Hytale's SDL3 let the menu take the mouse and
keyboard while it's open.

In a world, Hytale VR also renders per eye. Every draw call into one of
Hytale's full-screen render targets runs a second time into a twin target with
the right eye's camera. The camera comes from Hytale's SceneData uniform block,
copied per eye with the headset's view and projection, plus the loose camera
uniforms some passes use. The final composite into the window also goes to the
right eye's texture, and what Hytale draws after it (HUD and menus) is copied
onto a transparent panel. Mouse motion sent through SDL keeps Hytale's own
camera pointed where your head is (or your hand, with Aim with your hand), so
aiming and culling follow you. That correction closes part of the gap each
frame and learns the mouse's speed over many frames, so a camera that answers
late or bobs while walking can't make it sway. The stick's push is turned into
Hytale's camera facing before it becomes movement keys, so you walk where you
look even while the camera catches up.

Files at runtime:

- `opengl32.dll` next to `HytaleClient.exe`, Hytale VR itself
- In `%LOCALAPPDATA%\HytaleVR`, which Hytale updates don't touch:
  - `openvr_api.dll` and the SteamVR `actions.json` and bindings
  - `settings.ini`, written by the menu
  - `hytale_settings_before_vr.json`, Hytale's settings from before view
    bobbing and camera shake were turned off
  - `logs\hytalevr.log`, the session log
  - `logs\renderer_*.txt` and `logs\shaders\`, from the renderer log

## For mod authors

Items from mods are held in VR by the grip in their model: the first part named
`R-Attachment` or `L-Attachment` is where the hand goes, as in Hytale's own
items. If that leaves the item beside the hand, it's brought to the hand, by its
stick if it has one. To change it for VR only, put a file beside the model with the same name
and `.hytalevr.json` at the end (`Sword.hytalevr.json` for
`Sword.blockymodel`). Every key is optional:

```json
{
  "Grip": { "Position": [0, 8, 0], "Rotation": [0, 0, 0] },
  "RestsOnHand": false,
  "Scale": 1.0,
  "Kind": "weapon",
  "SecondHand": { "Position": [0, 4, 30], "Length": 12 },
  "ReloadSpot": [0, 14, 20]
}
```

- `Grip`: the middle of the fist in the model's own units, and how the model is
  turned about it in degrees. In the hand, +Y goes up out of the fist and +Z
  points ahead.
- `RestsOnHand`: true sits it on the hand, false puts it through the fist.
- `Scale`: its size in VR.
- `Kind`: how the model is held. `crossbow` and `gun` point ahead; `weapon`,
  `tool`, `staff` and the like go through the fist.
- `SecondHand`: the middle of the other hand's fist, in the model's units, and
  how far that hand can slide along the item (0 for one spot). `false` keeps
  the item one-handed. Without it, the other hand slides along a handle, or
  goes under the front of what points ahead.
- `ReloadSpot`: where the other hand reloads a crossbow. For a bow it's
  `StringSpot`: where the other hand takes the string.

Players can move all of these for any item from the VR menu, under "Set the
grips of the item you're holding".

## Building

Windows, Visual Studio 2022 and CMake 3.24 or newer:

```
cmake --preset vs2022-x64
cmake --build --preset release
ctest --preset release
cmake --install build --config Release --prefix dist/HytaleVR
```

`tools/gen_proxy.py` regenerates the export forwarding files in
`src/proxy/generated` from `tools/opengl32_exports.txt`.

The server plugin needs Java 25 and Gradle 9.1, and lands in `plugin/build/libs`:

```
gradle -p plugin build
```

### Releasing

1. Set `version.txt`. The mod, the plugin and the package all take it from there.
2. Give `CHANGELOG.md` a `## <version>` section. It becomes the release's text.
3. Once that's on `main`, run the Build workflow there with "Draft a release" ticked.
4. Check the draft under Releases and publish it, which also makes the tag.

## License

Apache 2.0. See `LICENSE` and `NOTICE`.
