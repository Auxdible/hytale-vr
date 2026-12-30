# Hytale VR: notes for AI assistants

A VR mod for Hytale, in two parts that ship together:

- **The mod** (`src/`, C++20, Windows only): an `opengl32.dll` that Hytale loads from
  its own folder. It forwards OpenGL to the real driver, draws Hytale once per eye,
  shows it through SteamVR and turns the controllers into keyboard and mouse input.
- **The server plugin** (`plugin/`, Java 25): runs in the world's Hytale server and does
  what the client can't: hits along your hand, real item data, climbing, crafting, the
  backpack, arm poses that others see.

`README.md` explains what it does for players and how it works. Read its "How it works"
before touching rendering.

## Where things are

| Path | What |
| --- | --- |
| `src/core/` | Logic without Windows, OpenGL or SteamVR, mostly headers. Everything here can be tested on any OS |
| `src/proxy/` | The DLL: hooks, rendering, input, menus |
| `src/proxy/vr_runtime.cpp` | Each VR frame: controllers, hands and most features. Very large |
| `src/proxy/stereo.cpp`, `gl_hooks.cpp` | Two eyes: every world draw runs a second time for the right eye |
| `src/proxy/vr_scene.cpp` | What the mod draws itself in 3D: hands, items, panels, screen |
| `src/proxy/menu.cpp`, `hytale_style.h` | The VR menu (Dear ImGui) in Hytale's look |
| `src/proxy/plugin_bridge.cpp`, `net_hooks.cpp`, `src/core/game_link.h` | The link to the plugin |
| `src/proxy/generated/` | Written by `tools/gen_proxy.py`. Don't edit; CI checks it |
| `plugin/src/main/java/.../HytaleVrPlugin.java` | The plugin's start, and `onLine`, which takes every message from mods |
| `steamvr/` | SteamVR actions and one binding file per controller |
| `package/` | Installer and the players' README |
| `tests/` | `core_tests.cpp` for `src/core`, `install_test.ps1` for the finished package |
| `third_party/` | Copies of libraries. Leave as they are |

## Building and checking

Only Windows builds the DLL (commands in the README). The plugin needs
`maven.hytale.com`. CI does both on every pull request, runs all tests, and leaves an
installable `HytaleVR-windows-x64` on the run.

What works on Linux:

```
cmake -S . -B build && cmake --build build -j && ./build/core_tests
```

Before pushing from Linux, also check what these tests can't see:

- The DLL's code, for syntax: `x86_64-w64-mingw32-g++-posix -std=c++20 -fsyntax-only
  -DHVR_VERSION='"x"' -DWIN32_LEAN_AND_MEAN -DNOMINMAX -Isrc -Ithird_party
  -Ithird_party/imgui -Ithird_party/minhook/include -Ithird_party/openvr/headers <file>`
  (`avatar.cpp` and `asset_files.cpp` always fail there: MinGW can't open a `wstring` path)
- Each header you changed in `src/core`, by itself: `g++ -std=c++20 -fsyntax-only -x c++
  <header>`. The tests include others before it, which hides a missing include.
- Windows defines `near` and `far` as macros, so nothing can have those names.
- The plugin compiles against a real `HytaleServer.jar` with `javac --release 25`.

New logic goes in `src/core` or in a plugin class without Hytale's types where it can,
with tests. Nobody can test in a headset from here: never say something works in VR
because it compiles or its tests pass.

## Rules that aren't obvious

- **One version.** `version.txt` sets it for the mod, the plugin and the package. Mod and
  plugin only work together from the same one.
- **Messages between mod and plugin are text lines**, a word in capitals and values
  (`AIM`, `SWING`, `PACK`...). A change needs both sides: `plugin_bridge.cpp` or
  `vr_runtime.cpp`, and `onLine`. On the host's PC they go over 127.0.0.1:47823. For
  friends who join they travel inside Hytale's own connection (`GameLink` on both
  sides), so test both ways in.
- **Several players can be in VR.** Keep plugin state per player (`VrPlayer`, or the
  `Client`), never in one field for everyone.
- **Exceptions in the plugin can throw players out.** Packet filters run on Hytale's
  network thread. Catch, log once and carry on. Leaving a list or field of a packet
  null, or a text longer than Hytale allows, disconnects whoever receives it.
- **`ServerVersion` in the plugin's `manifest.json` stays a range** (`*`). Hytale warns
  players about a missing one, and doesn't load a plugin with a bare `0.8.3`.
- **World changes run on the world's thread**: `world.execute(...)`.
- **Our own GL calls go through `glr`**, not the exports Hytale uses, and put back all
  the state they change. Reading back from the GPU stalls the frame.
- **Nothing heavy in `DllMain`**, and things the DLL makes are never torn down there.
- **Everything has to work without the plugin**, or say in the menu that it needs it.
  A Hytale update can also move or rename what we hook: fail to Hytale's own behavior.
- **A new hand or body feature gets a switch**: a bool in `Settings`, a line in
  `visit_fields` (`settings.cpp`) and one in `kInteractions` (`interactions.h`).
- **Names saved on players' PCs stay**: keys in `settings.ini`, SteamVR action names
  (`hotbar_next` is really the right grip), the plugin's `Group` and `Name`. If a
  setting's meaning changes, give it a new key.
- **A control change** goes in all of `steamvr/bindings_*.json`, the README's controls
  table and the menu's Controls tab.
- **What the mod draws looks like Hytale's own interface**, with fonts, frames and
  colors read from the player's Hytale at runtime and plain shapes as a fallback.
- **Never commit Hytale's files**, its server jar included, or bundle them in the
  package.
- **Change nothing of the player's for good.** What the mod sets in Hytale's settings is
  backed up, and `Uninstall.bat` puts it back. If you add one to `hytale_settings.h`,
  add it to `$vrValues` in `package/install.ps1` too, and a key from `hytale_keys.h` to
  `$vrKeys`.
- **Logs and pictures stay on the PC**, and nothing is sent anywhere.

## Finding out what happened in a headset

Ask for `%LOCALAPPDATA%\HytaleVR\logs\hytalevr.log`. Its first line has the version and
commit: check it before you debug, as reports are often about an older build. "Capture
renderer log" and "Save what my eyes see" (VR menu, General tab) write how a frame is
drawn and both eyes' pictures to the same folder.

## Style

- Match the code around you: 4 spaces, short comments that say why, in plain words.
  Names in C++ are `snake_case` (globals `g_`, constants `k`), in Java `camelCase`.
- Text players read is plain and short: "your other hand", not "the off-hand controller".
- Commit titles say what changes for the player, in the imperative.
- Everything a player notices gets a line in `CHANGELOG.md`, in a section for the next
  version. If nobody has tried it in a headset, say so there.
- Releases: see "Releasing" in the README. Never publish one unless asked.
