Hytale VR
=========

Play Hytale in a SteamVR headset. Hytale VR loads inside Hytale itself and adds
an in-game VR menu.

Install
  1. Extract this whole zip.
  2. Double-click Install.bat. It finds Hytale on its own, or asks you to pick
     HytaleClient.exe.
  3. Start Hytale and press F6 for the VR menu. Choose Enter VR.

What you get in this version
  - In a world: real 3D, drawn by Hytale once per eye. Your head aims, the
    right stick turns you, and the HUD floats in front of you. This is new and
    experimental; turn it off in the VR menu's World tab if it misbehaves.
  - Everywhere else (main menu, loading): Hytale on a big screen in VR.
  - Point a controller at the screen and pull the trigger to click.
  - Play with the controllers: move, look, jump, attack, use, inventory.
  - The VR menu (F6, or Y on the left controller) to start and stop VR,
    move the screen, and change controls.
  - Next: your hands and held item on the controllers.

Uninstall
  Double-click Uninstall.bat.

Notes
  - Hytale VR uses the same file name as Aurora Shaders (opengl32.dll), so the
    two can't run together yet. The installer asks before setting Aurora aside,
    and Uninstall.bat puts it back.
  - A Hytale update can remove Hytale VR. Run Install.bat again; your
    settings are kept.
  - Logs and settings are in %LOCALAPPDATA%\HytaleVR. Uninstall.bat removes
    them and puts back Hytale's own view bobbing and camera shake settings.
