Hytale VR
=========

Play Hytale in a SteamVR headset. Hytale VR loads inside Hytale itself and adds
an in-game VR menu.

Install
  1. Extract this whole zip.
  2. Close Hytale and double-click Install.bat. It finds Hytale on its own, or
     asks you to pick HytaleClient.exe.
  3. Start Hytale and press F6 for the VR menu. Choose Enter VR.
  To update, do the same with the new version. Your settings are kept.

First steps
  - Tap Y on the left controller for the VR menu, hold it for chat, the map and
    more. Its World tab has comfort presets.
  - Left stick walks, right stick turns, right trigger attacks, left trigger
    uses or places, right grip interacts.
  - Tap X for your inventory as a backpack. Chests open in it too.
  - Hold the right stick's click to talk to other players.
  - Your first world shows a list of the controls. B closes it.
  - Every hand feature has a switch in the VR menu's Interactions tab.
  - All controls: https://github.com/Auxdible/hytale-vr#controls

Playing with friends
  The host's world needs the server plugin (Install.bat adds it; turn on
  HytaleVR in the world's mods if Hytale asks). Friends in VR need the same
  version of Hytale VR. Friends without VR need nothing.

Uninstall
  Double-click Uninstall.bat. It removes your VR settings and logs too, and puts
  back Hytale's own camera settings and voice chat keys.

Notes
  - Hytale VR uses the same file name as Aurora Shaders (opengl32.dll), so the
    two can't run together yet. The installer asks before setting Aurora aside,
    and Uninstall.bat puts it back.
  - A Hytale update can remove Hytale VR. Run Install.bat again.
  - Settings and logs are in %LOCALAPPDATA%\HytaleVR.
  - Hytale VR is a fan project, not made or supported by Hypixel Studios. Use it
    at your own risk. Licenses: LICENSE, NOTICE and the licenses folder.
