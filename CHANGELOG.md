# Changelog

## 1.0.0

The first release. Hytale VR loads inside Hytale and lets you stand in its worlds
with a SteamVR headset and play it with your hands.

**See and move**
- Real 3D: Hytale's own renderer draws each eye. Menus and loading show on a big
  screen in a dark room.
- Walk with the stick, by teleporting or by moving in your room. Climb walls,
  swim, fly a glider and row a boat with your own arms.
- Comfort presets, a vignette, and Hytale's camera shake and view bobbing off.
  Uninstalling puts those settings back.

**Hands**
- What you hold is its real model in your hand, a mod's items too. Swing, punch,
  throw, catch, block, parry, draw a bow, reload a crossbow, and hold tools and
  weapons with both hands.
- Your gear hangs on your body, your inventory is a backpack you sort by hand, the
  map is a sheet in your hand, and health, stamina and mana are on your wrist.
- Doors, chests and plants work by grabbing them, and benches by doing the work:
  hammer, chop, shake and stir.
- A chest you open stands over your backpack, and you move things between them by
  hand. SEARCH finds items, recipes and memories by name.
- Each of these has its own switch in the VR menu's Interactions tab.

**Playing together**
- Hold the right stick's click to talk, and turn voice chat on or off by holding Y.
- Everyone in the world sees your head and arms move, without any mod of their own.
- Friends in VR get everything the host gets. The host needs the server plugin,
  which `Install.bat` adds, and everyone in VR needs the same version. The VR menu
  says so when the world's plugin is from another version.

**Controls**
- The controllers press the keys you set in Hytale's own controls.
- Holding Y also has emotes, and you choose which actions it shows: game mode,
  screenshot and inventory are there too.
- Vive wands have every control: the right grip uses what you look at and gives
  abilities, and the lower parts of the trackpads open the backpack and recenter.
- Your first world shows a list of the main controls that ticks itself off.

**Known issues**
- Chests by hand, search, talking, followed keys, the new Vive layout and the first
  steps are new, and nobody has tried them in a headset yet.
- Several people in VR in one world has only been tested with test players on
  Hytale's server, not in the game itself. Some newer hand features haven't had much
  play either. Please report what you find.
- Hytale VR gives Push to Talk and Toggle Voice Chat keys of its own (F14, F15) from
  Hytale's second start with it, unless you chose keys yourself. Their usual keys
  don't work meanwhile.
- Hytale VR can't run together with Aurora Shaders.
- High view distances take a strong graphics card.

## Test builds before 1.0

What changed from build to build after 2.3.2. The builds before 1.0 were numbered
2.0 to 2.3.2, but none of them was a release.

- Friends who join your world in VR get all that needs the server plugin too:
  everyone sees their head and arms move, and crafting by hand, the backpack,
  climbing, throwing and real item models work for them. Several can play in VR
  at once. Before, all of it was only for the player on the host's own PC. There's
  nothing to set up, but host and friends need this same build. Tried with
  Hytale's network library and server code, not in the game yet.
- Mana shows on your wrist too, under health and stamina. Needs the server plugin
  of this same build. Not tried in a headset yet.
- Gliders fly level with your hands in a relaxed hold, pointing about 35 degrees
  up. Pointing them straight ahead dives, without bending your wrists, and only
  pulling them well back slows you down. Before, level was however you held your
  hands when it opened. "Hands when level" under "Fly gliders with your body"
  (Interactions tab) moves all of it. Not tried in a headset yet.
- Pickaxes, axes, shovels, hoes, battleaxes and maces are held higher up the
  handle, a little under its middle, instead of near its end. That leaves room
  for your other hand below, for a two-handed swing. Your hand stops short of the
  head, and a grip you moved yourself stays where you put it. Not tried in a
  headset yet.
- Rowing takes you along with the boat. The view stayed fixed in your room while
  the oars moved the boat, and you fell behind out of it. You now sit in the seat
  as you get in, and can lean up to half a block from it. Not tried in a headset
  yet.
- Hold A for a moment to get out of a boat; a sign over the bow says so. A grip
  that misses an oar no longer throws you out or crouches. Not tried in a
  headset yet.
- The hotbar on your hand is drawn by the mod in Hytale's look, instead of being
  cut out of the HUD: the items are their real models, with how many there are,
  how worn they are, a gold frame around the one in your hand and its name for a
  moment when you take it out. The HUD's place on your monitor no longer matters
  for it. Needs the server plugin of this same build; without it, it's still the
  piece of the HUD. Not tried in a headset yet.
- The HUD in front of you is whole again: the hotbar and health bar show there
  too, while the hotbar is on your hand. "Bottom of the HUD in front of you" (VR
  menu, World tab) can show the health bar without the hotbar, or neither. This
  replaces "Leave the hotbar off the HUD in front of you", and everyone starts
  with the whole HUD. Not tried in a headset yet.
- Health and stamina on your wrist are long bars like on Hytale's own HUD, with
  the numbers on them. Not tried in a headset yet.
- Other players see your head and arms move more like yours. Your character's
  head follows the headset now, tilt included. Before, it followed Hytale's
  camera, which also turns to whatever your hand points at, so it twitched. Your
  body stays steady through Hytale's own attack, hurt and running movements,
  the left arm no longer drops for a moment after each attack, looking up or
  down with a weapon no longer swings your arms along, and arms move more evenly
  from pose to pose. Needs the mod and server plugin of this same build. Not
  tried in the game yet.
- Everything the mod draws itself looks like Hytale's own interface now: the
  panels and signs at benches, the backpack, the ammo count, the wrist display,
  the map's hints, the radial menus and the VR menu. Fonts, frames, buttons and
  icons come from your own Hytale's files as it starts; if an update moves them,
  plain shapes stand in. Not tried in a headset yet.
- Going back is easier to find. At a bench its sign hangs lower, near your
  hands, and shows the button that does the same: B. The backpack has a CLOSE
  sign, and the VR menu a Back button and a cross. Not tried in a headset yet.
- Walking in your room keeps your character much closer under your head. It
  starts after you've moved 12 cm instead of 22, holds Hytale's Walk key for the
  pace of real steps, and lets go early enough to stop where you do instead of
  running past and back. In a simulation of Hytale's walking it stays 4 to 8 cm
  off on a walk, where it was 12 to 25 before. It also stops
  walking in place against a wall you've stepped through. Not tried in a headset yet.
- After walking in your room, turning with the stick turns you on the spot.
  Before, it swung you around the place where you had started or last recentered,
  and your view hopped every 2 blocks you walked.
- Letting go of the stick, being knocked back and riding carry your view along
  until your character stops. Before, the view stopped at once and your character
  ran on and came back. Not tried in a headset yet.
- A boat you row keeps its size. Hiding Hytale's oars also shrank the boat to
  half in your own game, so you floated outside it and couldn't take the oars.
  Not tried in the game yet.
- Pulling yourself up over a ledge takes much less: once your eyes are just over
  its edge you go up onto it, where the edge had to be down at your chest before.
  Letting go there takes you up too, instead of dropping you back to where your
  character still hung. It also works holding the wall's side up to about half a block
  below its top, or with the hand beside you. Push down or away to drop. Needs the
  server plugin of this same build. Not tried in the game yet.
- Your other hand can hold a pickaxe or axe right under your main hand, also
  when its handle ends there: crude and copper ones, copper clubs and more. The
  handle slides up a little until both hands fit, and back when you let go. If
  you moved where your main hand holds an item, the other hand's place goes by
  that now. Not tried in a headset yet.
- Rowing a boat, and someone being near you in multiplayer, no longer ends in
  "Internal server error". The server plugin left out a list in the animations it
  sends, and Hytale drops whoever such a message is for. Not tried in the game yet.
- Row boats with the oars. Squeeze a grip with your hand on an oar and it's in
  your hand; hands up puts its blade in the water. You sit facing ahead, so push
  both handles away from you to go and pull them back over the water ("Pull to
  go forward" turns that around, and so does turning around in your seat). One
  oar turns the boat, one each way spins it, and blades held still in the water
  stop it. An easy pace is Hytale's normal speed; row harder and it goes up to
  its sprint speed, or click the sprint stick to make each stroke count for more.
  The stick still steers whenever your hands are off the oars, and they row by
  themselves then. Everyone else sees Hytale's own rowing. Needs the server plugin, the same
  version as the mod. Not tried in a headset yet.
- Your view turns along with the boat you're in, also as a passenger. Before, the
  boat turned underneath you and you ended up sitting sideways in it. "Turn along
  with your boat" (Interactions tab) turns it off.
- Thrown spears, darts and stones fly again. They dropped right where they left
  your hand, because the server plugin asked for their speed a moment before
  Hytale sets it. Hold the trigger and a tick in the hand says it's ready; a spear
  then lies along the way you look, tip ahead, and your hand is empty for a moment
  after the throw. Needs the server plugin. Not tried in a headset yet.
- Both daggers stay in your hands. One went missing whenever Hytale's own
  animation brought both to one side, and a shield in the off hand took its place;
  Hytale leaves the shield out with daggers, and so does this now. Not tried in a
  headset yet.
- Charged moves carry you as far as they do without VR. Hytale leaps the way its
  camera looks, which was down along your hand, and a dagger's pounce went about
  half as far that way. Now the camera looks level as you let go, then at your
  target. Not tried in a headset yet.
- Walking up to a workbench, chest or anything else you can use no longer puts
  you on top of it. That was Hytale's Auto Step-Up, which now leaves those out,
  and with "Walk when you move in your room" on it takes a push of the stick to be
  walked up any block. Jump to get up on purpose. "Stay off benches and chests"
  (Interactions tab) turns it off. Needs the server plugin of this same build. Not
  tried in the game yet.
- Your inventory is a backpack. Tap X, or squeeze a grip at the small of your
  back, and it stands open in front of you with everything in it as real things
  in pockets: the hotbar in front, the bag's rows behind it, Hytale's backpack
  upgrade at the top, armor on the left and the off hand's slots on the right.
  Grip takes a stack out and letting go puts it down, swaps it or, away from the
  pack, throws it out. The trigger takes half, and the other button puts down one
  at a time. Hold the bag itself to move it. You can still walk and turn. Holding
  X opens Hytale's own inventory. "Open your inventory as a backpack"
  (Interactions tab) turns it off, with a size under it. Needs the server plugin
  of this same build. Not tried in the game yet.
- The backpack does what Hytale's inventory screen does. Signs along its front
  turn it to crafting without a bench, your memories and, in Creative, every
  item. Touching a recipe shows what it makes and takes, green for what you have
  enough of and red for what you lack; the trigger makes one, and more while you
  hold it. Memories shows the ones you carry and, by category, which are
  restored. The bag has signs to sort it and, with the backpack upgrade, to quick
  stack, put all in or take all out. A quick pull of the trigger sends a stack to
  the hotbar or back, or puts armor on you. Touching anything shows its quality,
  wear, armor values and description. Searching for an item by name is still only
  in Hytale's own screen. Not tried in the game yet.
- Reload a crossbow by hand: hold your other hand's trigger at the yellow spot,
  pull the string back until it clicks, and Hytale loads the arrows. That trigger
  does nothing else until you let go. Just touching the spot, squeezing the grip
  there or crouching no longer reloads. "Pull a crossbow's string back to reload"
  (VR menu) turns it off. Not tried in a headset yet.
- A bow held sideways shoots where its arrow points. The arrow lies on top of the
  bow hand, but shots went from hand to hand, so they landed to the left of it
  (and a little low with the bow upright). Not tried in a headset yet.
- Both fists hit and break things. Your other hand punches whenever it's empty,
  with nothing in the main one or beside a bow, a sword or anything else, and it
  counts as a bare hand then: it doesn't wear out what you hold. With both hands
  empty, each trigger punches with its own hand. Drawing a bow, reaching over your
  shoulder, riding and gliding don't punch. "Hit with either fist"
  (Interactions tab) turns it off. Needs the server plugin. Not tried in the game yet.
- A switch for everything you do with your hands and body, in one place: the VR
  menu's new Interactions tab. It gathers those that were spread over the World
  tab (climbing, swimming, using blocks by hand, crafting, body grabs, throwing,
  catching, parrying, reloading and more) and adds ones for eating and drinking
  at your mouth, touching the hotbar, and raising a spyglass to your eye. "All
  off" and "Back to normal" set them together, and those that wait for the server
  plugin are marked while it isn't connected. What you had set stays as it was.
  Not tried in a headset yet.
- Controls for the map: the left stick moves it, the right stick zooms, and so do
  your hands while you hold both triggers (apart zooms in, together zooms out). A
  brings you back to the middle, X puts a marker where you point, the other
  trigger opens Hytale's menu there and B closes it. You can zoom while you hold
  the map with the trigger. The buttons are written along the top of the map;
  "Button hints on the map" (VR menu) hides them. Not tried in a headset yet.
- Craft by hand at every bench that has recipes. Squeeze the right grip while looking
  at one, and what it works with floats over it with names: metals at the anvil and
  the Armorer's Workbench, the blocks you have at the Builder's Workbench, the
  bench's own tabs elsewhere. Grip one, then what you want to make; what it takes
  shows on a panel on the right, with how much you have. Hold a grip for the tool and
  do the work, one stroke for each second Hytale would take: hammer it, chop it at
  the Chef's Stove, shake the bottle at the alchemist's, stir in circles at the
  arcanist's and farmer's. A sign makes 5, 10 or as many as you can at once, and the
  next one starts by itself. A panel on the left tells the bench's tier, the chests
  nearby and what the next tier needs, and with enough for it, you make the bench
  better by hammering too. Materials are only used on the last stroke, so walking
  off loses nothing.
- Furnaces, campfires, tanning racks and salvagers show what's in them and what you
  have for them: carry stacks in and out by hand, see what they'd become, and light
  the fire or put it out with a sign.
- Recipes, costs, times and levels are Hytale's own. The menus of all these benches
  stay shut meanwhile; "Craft by hand at benches" (VR menu, Interactions) turns it off
  and brings them back. Needs the server plugin. Not tried in a headset yet.
- Items that floated beside or above your hand are held now. Skewers, roasted
  corn, a candy cane and meat on the bone are held by their stick or bone, and
  trapdoors, shelves, signs, helmets, armor and the like touch the hand. All of
  Hytale's items were checked against their models. A grip you moved yourself
  stays where you put it. Not tried in a headset yet.
- Other players see your arms move: wave, point or hold something up, and your
  character does it too. They need no mod. Your left wrist isn't shown. "Other players see your arms
  move" (VR menu) turns it off. Needs the server plugin. Not tried in the game yet.
- Use blocks by grabbing them: squeeze either grip with your hand at a door,
  chest, bench, lamp or a lever that does something, and it's used, whatever you
  look at. At a plant you can gather, or food standing on a table, it's picked.
  Your hand lights up there. Chairs and beds still take a tap of the right grip,
  and Hytale's decorative Lever does nothing in Hytale either. "Use blocks by
  grabbing them" (VR menu) turns it off. Needs the server plugin. Not tried in a
  headset yet.
- Eating and drinking start when the food or drink itself reaches your mouth, not
  the hand that holds it. Meat on a bone and bottles go by the end out of your
  fist. Not tried in a headset yet.
- Health, stamina and the time of day on your wrist: turn the back of your other
  wrist to your eyes, like looking at a watch. The rim turns red when your health
  is low. The hotbar over that hand makes way meanwhile. "Health, stamina and
  time on your wrist" (VR menu) turns it off or sizes it. Needs the server
  plugin. Not tried in a headset yet.
- Throwing goes by your arm: hold the trigger, throw, and let go. A spear, bomb,
  kunai, dart or stone leaves your hand, the way and as fast as the hand moved,
  where it used to start at your eyes and always fly as hard. Spears no longer
  need a full second of charging first, bombs no longer leave before your arm
  does, and a wind-up doesn't set the throw off. A tap of the trigger throws
  where you point, or stabs with a spear; holding it and letting go with a still
  hand keeps the item. Needs the server plugin. Not tried in a headset yet.
- Parry by moving: swing or push your weapon or shield into a blow to stop it,
  with a spark and a buzz, and no stamina spent. One blow at a time. Holding it
  still in front of you is Hytale's own block, as before. Needs the server
  plugin. Not tried in a headset yet.
- Arrows from your back: with a bow out, pull the trigger behind your shoulder,
  keep it down and bring the arrow to the string. Taking the string itself still
  works. Not tried in a headset yet.
- Catch what's thrown: squeeze the grip of an empty hand as a spear, axe, bomb or
  stone flies past it. It goes in your hand, or your bag when that's full. Arrows
  are too quick. Needs the server plugin. Not tried in a headset yet.
- Grab items off your body, where you now see them hanging: your sword at your
  left side, a pickaxe or other tool at your right one, and your bow, gun or staff
  on your back, its end over your left shoulder. Squeeze the right grip at your
  side and pull your hand away, or a grip with that hand behind a shoulder. The
  item lights up when your hand can take it, and behind your back a light buzz
  says so. The same grab again puts it back and takes out what you held before.
  "Show them on your body" and "Grab items off your body" (VR menu) turn it off or
  pick what hangs where. Needs the server plugin to show; without it the places are
  hotbar slots 1 to 4. Not tried in a headset yet.
- Playing again after leaving a world, or joining another one, should no longer
  stay slow until you restart Hytale. The mod could take one of Hytale's big
  buffers for the old world's camera data and keep copying all of it. Not tried
  in a headset yet.
- Charged moves glow where they should: Hytale's rings, sparks and trails sit on
  the blade, bow or barrel in your hand, where they used to float above it (half
  a meter up on a bow), and each dagger gets its own. They also match the item's
  size in your hand.
- Blocking holds things in front of you: your shield turns around its handle to
  face ahead, where it used to stay edge-on, and a sword, dagger, mace,
  battleaxe or spear crosses in front of you. A weapon held in both hands stays
  as you hold it. "Hold it in front of you while blocking" (VR menu) turns it off.
- The item's name over the hand's hotbar is no longer cut off at the top.
- A bow's string and arrow stop at a full pull, 38 cm back, and your hand stays
  on the string when your real one goes further. That's also all the pull a full
  strength shot needs.
- The Combat Shortbow and a few other test bows of Hytale's need a real arrow
  even in Creative, and don't shoot without one. The count beside them now says
  how many you carry, red at 0, instead of endless.
- The hotbar floats higher over your hand, 13 cm instead of 7.5, and touches
  count on it and just above it, no longer below, so hands passing each other
  don't switch items. "Hotbar height above your hand" (VR menu) changes it.
- The hotbar on your hand is hidden while the VR menu is open. It shows for a
  moment when you change how it looks.
- The map and the chapters screen show on the panel in front of you, like the
  other menus, instead of stretched over your whole view.
- The map is a sheet of paper in your other hand: open it as before, bring it
  closer or tilt it, and point at it with your main hand to drag, zoom and place
  markers. "Hold the map in your other hand" turns it off, and "Map size" sets
  how big it is.
- Guns shoot from the middle of their barrel. The muzzle flash was a little above
  it, the aim was thrown off by sights and rails, and with the server plugin
  bullets now leave the barrel too, not your eye.
- Touching the off hand's slot on the hand's hotbar no longer opens its menu, as
  it kept opening by accident. Hold Y and choose "Off hand", or hold the right
  grip and flick the right stick.
- Fly gliders with your body: an open glider goes the way you hold it, wherever
  you look. Lower one hand to bank and turn that way, tip your hands down to
  dive, level out to turn that speed into height, and tip them up to slow down.
  The stick still works. "Fly gliders with your body" (World tab, on) turns it
  off. Needs the server plugin.
- Both eyes get their own shadows and corner shading again. At some shading
  settings the right eye was given the left eye's, so shadows looked like dark
  or gray blobs floating close to your face.
- The world should no longer vanish where you look while you attack something
  else: Hytale now draws what's where your head points, and its camera turns to
  your target for less time. "Keep the world drawn while you attack" (World tab,
  on) turns the first part off. Not tried in a headset yet.
- After walking around in your room, grabbing a wall, swimming or opening a menu
  no longer slides you away from where you stand. Your character now comes under
  your head while you climb.
- Attacking with the trigger shows: a streak goes out from your hand the way the
  attack does, with a thump in the controller and a stronger one when it hits.
  A stab's streak goes straight ahead. With the server plugin it also shows for
  each blow while you hold the trigger, and when a charged move goes off. The
  streak setting covers both swings and the trigger.
- A pull of the trigger strikes at once with a weapon. Hytale only struck as you
  let go, and turned a pull longer than about 0.17 seconds into a sword's charged
  thrust, so the same pull did one or the other. Keep the trigger down after the
  strike to charge the held move. "The trigger strikes at once" turns it off.
- Shadows close to you should look less like soft gray patches: their blurry
  edges are narrower, and shadows and corners are smoothed so the faint grain
  that moved with your head doesn't show. "Crisp shadows" (World tab, on) turns
  the narrower edges off, and "Smoother shading" (on) the smoothing, which is
  more work for the graphics card.
- "Save what my eyes see" (General tab) saves both eyes' pictures and their
  shading to the logs folder once the menu is closed, to track down things that
  only look wrong in the headset. It also happens by itself 45 seconds and 4
  minutes into a world. The pictures stay on your computer.
- The comfort vignette stays at the edge of your view unless you set it strong.
  At its usual strength it reached well into the view while you moved.
- A crossbow's string shows what it's doing: it snaps forward when you shoot,
  comes back notch by notch while you reload, lights up as it locks, and stays
  back with the arrow on it while the crossbow is loaded.
- A bow's string lights up, with a strong buzz in both hands, once you've pulled
  it far enough for a full strength shot. The bow is bent all the way there too.
  The clicks on the way follow your pull instead of Hytale's timer.
- Climbing is snappier: your view now hangs from the hand that holds on, so it
  moves with your arm at once and your character follows. You can also climb
  sideways along a wall and around its corners, and going sideways at the top no
  longer pulls you up over it.
- Swimming with your arms works: a stroke with both arms takes you about three
  blocks, and you don't sink while you keep swimming. Hytale slowed each stroke down before it could show.
- Pick your off hand's item from its own radial menu: hold Y and choose "Off
  hand". Push the right stick toward an
  item and let the stick go, or choose "Nothing" to put it away. The right grip
  with a flick of the right stick still goes to the next one.
- Switching the off hand no longer flashes Hytale's item wheel. The server
  plugin does it, with no second start of Hytale. Needs the plugin from the same
  build. On other servers Hytale's own key is still used, and Install.bat now
  sets it up before Hytale's first start.
- Touching the hotbar does nothing while both hands hold a weapon or you're
  drawing a bow, and a finger at a slot's edge no longer presses it repeatedly.
- Reloading a crossbow by hand works: touching the yellow spot, pointing it at
  the floor and right grip + Y all press Ability 4, whose key (F13) never
  reached Hytale while its window had focus. An empty crossbow now also says
  RELOAD over the spot to touch.
- A fully pulled bow shoots at full strength the moment you let go, instead of
  waiting for Hytale's 1.2 second draw. The server plugin makes the draw quick
  for you alone; other players' bows stay as they are. "Bows are ready as fast
  as you pull" (World tab) turns it off. Needs the server plugin from the
  same build.
- Climb with your hands: hold a grip with that hand on a block and pull yourself
  along, hand over hand. Let go while pulling to leap, and pull a ledge down to
  your chest to get up on it. "Climb with your hands" (World tab) allows any
  block, only ladders and vines, or nothing. Doors, chests and benches still
  open with the right grip. Needs the server plugin from the same build.
- Swim with your arms: pull your hands back to swim where you look, or down to
  go up. Only a flick ahead is a swing while you're in water. "Swim with your
  arms" (World tab, on) turns it off. The stick still swims too.
- High view distances draw less: far terrain hidden behind hills is skipped
  again. Hytale works it out from the last picture it drew, which in VR is your
  left eye's, so this used to be left out. "Draw hidden terrain too" still turns
  all of it off.
- New switch "Shadows where blocks meet", on by default. Turn it off if you see
  dark outlines around blocks.
- The view no longer trails a step behind, or jumps with the frame rate, while
  you walk.
- Attacking, mining or using something away from where you look no longer blanks
  out part of your view. Hytale's camera turns to what your hand points at so
  the hit lands there, and Hytale only draws what its camera faces. The missing
  part now shows what was last there until the camera is back, so things in it
  stand still for that long. What you hit doesn't change.
- Enemy health bars and damage numbers sit over the enemy, at its distance, in
  both eyes. They used to float on the HUD panel, away from what they belong to.
- The hotbar on your hand shows your off hand's slot too, and touching it
  switches to the next item. The tops of the heart and mana are no longer cut
  off. Hotbar edges you set yourself stay as they are.
- Swinging a weapon or tool leaves a streak behind the blade again, along the
  path you swung it, also when you hit nothing. Hytale only draws its own with
  its swing animation, which a real swing doesn't play. "Streak behind a swung
  blade" (World tab, on) turns it off.
- Two-handed crossbows and guns shoot where the barrel points. Shots used to
  follow the main controller while the weapon followed both hands. Taking hold
  no longer makes the weapon jump, small trembles are steadied, and the camera
  stays on the target until the shot has left.
- Hold a weapon or tool with both hands by holding your other hand's grip button
  on the yellow area, instead of its trigger. That grip doesn't crouch or
  interact while it holds the weapon, and the trigger does its usual work. For
  crossbows and guns the area sits under the front of the stock.
- A bow pulled all the way shoots at full strength. Hytale goes by how long the
  bow is drawn, so its draw starts as soon as you pull, and an arrow let go
  before Hytale has caught up leaves a moment later, at the strength you pulled,
  along the line you let go on. The limbs bend and both hands click as the
  strength is really reached.
- A bow's string is marked yellow as your hand comes near it.
- Set where your hands go on any item, from mods too: "Set the grips of the item
  you're holding" (World tab). It moves your grip, your other hand's place, a
  bow's string and a crossbow's reload spot, and keeps them for that item. Mods
  can set them as well ("SecondHand", "StringSpot" and "ReloadSpot" in the README).
- Switch your other hand's item from the controllers: hold the right grip and
  flick the right stick up or down for the next shield, torch or whatever is in
  your utility slots. It uses Hytale's Utility Quick Swap, which is turned on
  from the next time Hytale starts, so restart Hytale once after installing.
- Raising your other hand only blocks while your shield is really out, not with
  a bow or pickaxe that takes both hands. Install the server plugin from the
  same build.
- Sleeves and cuffs fit your character's arms in VR. They sat a little off, so
  a dark cuff could stick up as a block on top of your wrist.
- The hotbar on your hand hides while the inventory, a chest or another of
  Hytale's screens is open.
- Going through a portal or joining a server no longer leaves the loading screen
  broken in the headset, with the last world frozen in one eye and the cursor
  smeared across it. The loading screen shows on the big screen, in front of
  wherever you're facing.
- A portal within the same world no longer shows one frame from the wrong place.
- The log's "Stutters" line also says how long the slowest frame spent sending
  textures and buffers, building shaders, waiting for the graphics card and
  getting the next frame ready, to find what lags while a world loads.
- Hold Y in the world for a radial menu of things that had no button: chat, a
  command, the map, the player list, dropping an item, your other hand's next
  item and the creative tools.
  Push the right stick toward one and let go of Y; let go with the stick in the
  middle to pick nothing. A tap of Y still opens the VR menu. "Hold Y for more
  actions" (Controls tab, on) turns it off, and `key_map`, `key_players`,
  `key_drop` and `key_creative` in the settings file are for keys you moved in
  Hytale.
- Chat is easier to find: pick Chat in the radial menu, or press "Open chat now"
  in the VR menu's Controls tab. The keyboard comes up with it, and Enter sends.
  Command starts the message with "/" for you.
- Bows, crossbows and guns show how many shots are left, floating beside the
  hand that holds them. A crossbow shows the arrows loaded in it ("3/6"); bows
  and Hytale's rifles shoot straight from your bag, so they show the arrows
  you carry ("24"), endless in Creative. It turns red when there's nothing to
  shoot. It needs the server plugin from the same build. "Ammo count beside
  bows, crossbows and guns" in the VR menu turns it off.
- What you hold is a real object in your hand now. The server plugin says which
  item it is, and it's drawn from its own model, by the grip Hytale's artists
  gave it, instead of moving Hytale's first-person drawing around. Your fingers
  close around handles, opening wider for a thick one, and blocks and big things
  rest on your hand instead of going through it. Install the server plugin from
  the same build. Anything that can't be loaded, and servers without the
  plugin, still show Hytale's drawing. "Draw items from their own models"
  (World tab, on) turns it off.
- Bows: the string and arrow follow your pulling hand all the way back, the
  limbs bend, the bow turns to point along the arrow, and both hands click as
  each charge step is reached. How hard it shoots still goes by how long you
  draw, as in Hytale.
- An open glider is held by its two bars, one in each hand.
- Other items move as they're used: food is bitten, guns, drills and staffs
  charge and fire, and a crossbow's string is back while it's loaded.
- Your other hand sits on the handle of a weapon you hold with both hands, or
  under a crossbow or gun.
- Items from mods work too, and a mod can set how its item is held in VR (see
  "For mod authors" in the README).
- Your character's hands sit at the end of the forearm instead of partly inside it.
- High world distances run much better. Hytale draws far terrain in thousands of
  pieces; each went to one eye and then the other, and switching eyes is slow
  for the processor and the graphics card. Runs of them now go to one eye and
  then all together to the other. The picture is the same. "Faster drawing" in
  the VR menu turns it off, and the log says how many draws ran together and
  what ended the runs.
- Type in the headset with SteamVR's keyboard. In a menu, click a text box and
  then the left stick; in the world, right grip + left stick click opens chat
  with the keyboard. B or another click closes it, and the controllers don't
  play while it's up. "Type with SteamVR's keyboard" (Controls tab, on) turns
  it off. If you moved Hytale's Toggle Chat off Enter, set `key_chat` in
  settings.ini to that key's SDL scancode.
- "Swap the sticks" (Controls tab): the right stick moves you and the left one
  turns, along with their clicks, for playing left-handed.
- "Vibration strength" (Controls tab) sets how strongly the controllers buzz,
  or turns it off.
- Both controllers buzz when you take damage, harder for a bigger hit ("Buzz
  when you take damage", Controls tab, on). Install the server plugin from the
  same build.
- A light push of the left stick walks slowly; push it further to run. It holds
  Hytale's Walk key (Left Alt; `key_walk` in settings.ini if you moved it) and
  needs Walk Behavior on Hold in Hytale's controls, the default. "Light push
  walks slowly" (World tab, on) turns it off.
- Move by teleporting (World tab, off): push the left stick forward to aim an
  arc from that hand, let go to land on the ring. Pull back to cancel. The
  server plugin decides where you can land: up to 8 blocks away, one block up
  or four down, with room to stand and not in water. Without the plugin, and
  while you swim, climb, ride or glide, the stick walks. Install the server
  plugin from the same build.
- Comfort presets (World tab): Comfortable, Balanced (what a new install has)
  and Off set turning, the vignette, the fade inside blocks and steady view in
  one tap.
- The world fades to black while your head is in a block, at its very edge, or
  through a wall, instead of showing the inside of the block. The HUD, the menu
  and your hands stay visible. "Fade to black inside blocks" (World tab, on)
  turns it off. Install the server plugin from the same build.
- The comfort vignette also darkens the edges when you fall, glide or get
  knocked back, not only while you push the stick. "Vignette when you fall or
  glide" (World tab, on) turns that off.
- The Controls tab says what the right grip really does.
- You no longer see into a block when you lean past its edge. Hytale drops the
  faces that point away from its own camera; the faces are now picked by where
  each eye is.
- Things no longer vanish when you look past or through something close, like a
  drawer that doesn't fill its block. Hytale's check for what's hidden now
  allows for where your eyes are, which also means it stays on when you lean.
- Blocks right at your face aren't cut open by Hytale's near distance.
- Your hands and the item in them go behind blocks instead of showing through.
  Copying Hytale's depth failed when its format wasn't ours, and only worked
  with an item in hand. The laser shows faintly through blocks.
- Bows, crossbows, guns and shields are held the right way around: a bow's
  string toward you, crossbows and guns the right way up, and a shield upright
  by its bar with its front facing out. They now go by how Hytale models them
  instead of a guess from their shape. A turn you saved in the menu for one of
  these is dropped, since it's no longer needed.
- Reload a crossbow by hand: a yellow spot over its stock shows where to put
  your other hand, and touching it loads the crossbow. It shows while the
  crossbow is empty, or partly loaded once you point it down or bring your
  hand near. Pointing it at the floor and firing it empty still reload too.
  Install the server plugin from the same build.
- Water no longer shows through blocks in the right eye. Hytale keeps a list,
  per pixel, of the water, glass and particles drawn there and empties it every
  frame; the right eye's list was never emptied, so old water stayed in view.
- Water's reflections, glints, light patterns, tint and shore foam are worked
  out from each eye. They came from Hytale's camera, so both eyes got the same
  ones, and they slid as you moved your head.
- The ripple over the picture underwater lines up between your eyes.
- The soft shadows in corners land in the right place. Hytale sampled around
  each pixel as if the picture were centered, which an eye's isn't.
- Shadows no longer slide over the ground as you move your head or walk. They
  were looked up from Hytale's camera instead of from your eye.
- One likely cause of random stutters is gone: when Hytale made or dropped any texture (an icon, a
  map tile), the mod looked at all of its framebuffers again, waiting for the
  graphics driver each time. It now only does so when one of them changed.
- The log's 5-second lines count stutters and say where the slowest frame's
  time went: draws, shadows, SteamVR, the mod or Hytale.
- Menu buttons can be clicked when Hytale isn't full screen. In VR, Hytale is
  now told its window is 16:9 whatever its real shape, so its menus are laid
  out as they are full screen and the laser lands on what you see.
- The laser also works where the Windows cursor can't: with another window or
  the taskbar over Hytale, part of its window off the monitor, or another
  window in focus. It used to click whatever was on top, or stop moving.
- Eating no longer puts the food down. Hytale places berries and other food
  as a block when you use them crouched, and in Creative, and crouching or
  sitting down in your room counted as crouched. Your character now stands up
  to eat: always with food at your mouth, and with the use trigger unless you
  hold the crouch button (which still places food). In Creative, where Hytale
  can't eat, food at your mouth does nothing. Raising a shield with food in
  your other hand no longer uses the food either. Install the server plugin from
  the same build.
- Your hands are half the size they were. A Hand size you had set is halved
  too, and the slider (World tab) now goes down to 0.2x. Held items keep
  their size and stay in your fist.
- Sharper picture: Hytale now draws as many pixels as each eye's image in the
  headset has, instead of the window's 1920x1080. "Sharpness to match the
  headset" (World tab, on by default) sets it; untick it to use the slider.
- Faster 3D where there's a lot to see:
  - Terrain hidden behind other terrain is skipped again, as Hytale does on a
    monitor. The copy of last frame's depth that hid chunks in view stays off,
    and leaning well away from your character draws everything. "Draw hidden
    terrain too" (World tab, off) replaces "Stop pop-in".
  - Drawing each thing for both eyes switches between them half as often.
  - The brightness check that lights your hands no longer waits for the GPU.
- The log's 5-second lines add how long frames take, on the GPU and waiting
  for SteamVR, and how many draws are made for both eyes.
- Swings with an empty hand or a tool hit what your hand points at again.
  Since the last build they went up the held item's axis, out of the top of
  your fist, so they missed what was in front of you (a plant, say).
- Two-handed holds show where to grab: bring your other hand near a weapon,
  tool, crossbow or gun and a yellow area appears around the handle. It
  slides along with your hand and brightens once you're close enough to hold
  the trigger and take hold.
- Axes and other one-sided tools are held on the handle itself, not beside it.
- A weapon swing still clicks with a server plugin older than this build:
  if the plugin doesn't answer within a moment, Hytale's own click happens.
- Particles from a held item (a torch's embers, an item's glow) follow the
  item into your hand instead of hanging in front of your face.
- No more hitch every 5 seconds: leftover diagnostic logging read Hytale's
  buffers back from the GPU. It's now off unless the
  `HYTALEVR_LOG_FIRST_PERSON` environment variable is set.
- Hytale's ability buttons: hold the right grip and press A, B, X or Y for
  Ability 1 to 4 (weapon signature moves, rune casting, crossbow reload).
  Right grip with the right stick's click picks a block, and with a push of
  the right stick left or right rotates the block you're placing. A tap of
  the right grip still interacts; it now goes on release (or once held a
  moment) so it doesn't fire along with an ability. Hytale has no keyboard
  key for Ability 4, so it's bound to F13 in Hytale's settings (from
  Hytale's next start), unless you bound it yourself.
- Raise a spyglass to your eye to look through it: the view zooms (4x by
  default, set in the VR menu) inside a round lens, and Hytale's own
  spyglass use, which reveals map markers, is held while it's there.
- Point a crossbow at the floor for a moment to reload it, as a real one is
  cocked with its front on the ground.
- Charged moves come from your arm: hold the trigger to charge, then swing
  or throw to let it go. Swords thrust, daggers lunge, longswords, axes and
  claws do their charged swings, spears, bombs, kunai, darts and throwing
  arrows are thrown, and staffs, wands and spellbooks cast. Thrown items fly
  the way your hand threw them (an upward throw lobs a bomb further).
- Hoes, sickles, shears, watering cans, feedbags, fertilizer and the farming
  collar do their own work on a swing (the drill runs on the held trigger
  and is no longer swung), and
  a shield bashes; before, a swing was a bare-handed hit.
- A shield raised in front of you blocks (with a shield in your off-hand
  slot, or held).
- On a boat or mount the stick steers what you ride as it is, instead of
  turning it toward where you look, and room-scale walking doesn't steer it.
- An open glider is drawn above your head as Hytale draws it, not stuck to
  your hand, and opening it no longer turns the camera to your hand.
- The plugin no longer takes a Rainbow Trout for a bow, a Moray Eel for a
  gun or the map for a tool, and holds the flamethrower pointed like a gun.
  Spears, staffs, thrown weapons, shields, gliders and farming tools are
  told apart, and the plugin reports riding, gliding and an off-hand
  shield. Needs the server plugin from this build.

- Held items are measured from their actual model instead of where their
  parts pivot, and held where Hytale's own hand holds them, so swords and
  tools sit by the handle instead of the tip or head. Each item is measured
  again once the equip animation is over. Items that share a size are no
  longer mixed up (the cache was keyed by the previous draw's size). Spin
  held item and Swap its ends fixes saved before this need setting again.
- Sword swings hit the mob the blade passes through, not the one your hand
  points at: the swing is sent as it ends, with where the blade began and
  how long it is, and Hytale's camera turns to that mob for the click. Needs
  the server plugin from this build.
- A fast flick only swings with a weapon, a tool or an empty hand, so it no
  longer fires a crossbow or gun, eats food or places a block.
- Clicks no longer turn to where your hand pointed up to half a second ago:
  the plugin's aim is only used while your hand still points the same way,
  and is asked for twice as often while a trigger is held.
- Settings, item fixes, logs and the backup of Hytale's own settings now live
  in %LOCALAPPDATA%\HytaleVR instead of inside Hytale's game folder, so a
  Hytale update no longer wipes them. Only opengl32.dll stays next to
  HytaleClient.exe; after an update, run Install.bat again. Installing moves
  an older install's settings and logs over, and the game does it too if the
  installer wasn't used.
- Uninstall.bat puts back Hytale's own view bobbing, camera shake, sprint zoom
  and field of view settings from before VR, for each one still at its VR
  value.

## 2.3.2

- Slender food, like meat on a bone, is held through your fist by its end
  like a handle; round food still sits on your hand. Swap its ends (World
  tab) if the wrong end is in your fist.
- Held items no longer show through your hand: Hytale squashes the depth of
  what you hold so it never dips into walls, and your hands now get the same
  squash.
- Tabbed out on the desktop, the controllers still play Hytale: keys and
  clicks go straight into the game, and it isn't told it lost focus.
- With a dagger in each hand, a swing of either hand attacks.
- Two-handed holds: bring your other hand to the handle of a weapon, tool,
  crossbow or gun and it lights up (with a tick); hold that hand's trigger to
  take hold, and the item points along the line between your hands. Let go of
  the trigger to let go. While held, that trigger doesn't use or place.
- Crossbows lie flat with their limbs out to the sides and the stock along
  your hand, even when the limbs are wider than the stock is long.
- Crossbows, guns, the hookshot and the like aren't drawn like a bow anymore:
  they point where your hand points, held by the grip, and the trigger fires
  them (reloading is Hytale's own). Server plugin 1.3.2 tells them apart and
  aims them as far as a bow.
- Spin held item and Swap its ends (World tab) fix the odd item held the
  wrong way round, like some shovels and scythes; it's remembered for that
  item (by its number of parts and length, so one fix turns all of that item and
  no other).
- Bows face the right way: the string toward you.
- With an item in each hand (two daggers, say), each one goes in its own
  hand instead of both in one.
- Hold weapons and tools with both hands (World tab, on by default): put your
  other hand on the handle above or below your grip and the item points along
  the line between your hands, with a buzz when it takes hold.
- Your hands are drawn in Hytale's own depth for the held item, so the item
  sits inside your fingers instead of behind your hand. Turn off Items in
  front of your hands (World tab) if your hands disappear; the log says
  "Hands: couldn't copy Hytale's depth" if it can't work on your setup.
- Held items sit steady in your grip, through your closed fingers where
  your character holds things, and they don't wobble with Hytale's
  animations. They stand up out of the fist, leaning a little forward, with
  the head or blade facing ahead. Each item's shape is read from its parts the first time you hold it: its long side goes up through your fist, its head or blade faces ahead, tools are held near the handle's end and bows, food and blocks by their middle (Bow grip nudges a bow up or down). Item lean and
  Item turn (World tab) adjust how they sit. Food sits on top of your hand.
- Between clicks, Hytale's camera leans toward what your hand points at
  (up to about 15 degrees off your gaze), so its block outline sits under
  your line instead of where you look.
- Breaking, placing and using hit what the line points at, not the block
  behind it. The server plugin (1.3.1) now works out the way to look from
  Hytale's eye into the middle of the targeted block or mob, and the click
  waits until the camera is within about a degree of it.
- Your arms are rebuilt when you change your avatar: the new skin and
  clothes show within a couple of seconds, with no restart.
- A quick tap of a trigger now always clicks. The click is held until
  Hytale has seen it, after its camera turns to where your hand points.
  The camera turns twice as fast while a click waits on it.
- Toggle sprint (on by default, World tab): click the left stick once to
  sprint, and you keep sprinting until you stop moving or click again.
- After your character's arms load, HytaleVR\logs gets arm_texture.png and
  arm_left.obj / arm_right.obj: exactly what the arms were built from, for
  checking the skin texture against Hytale's own.
- Interact (F) is on the right grip in the world, for workbenches, doors and
  chests. The right stick flicked up or down picks the previous or next
  hotbar slot (and touching the hotbar still works).
- Each controller shows your character's own forearm and hand, built from
  Hytale's player model in Assets.zip and colored with the skin Hytale saved
  for you, with the clothes and gloves you wear on your arms (Your
  character's arms, World tab; Hand size adjusts it, now smaller by default).
  Hytale's first-person arms aren't shown. If the files can't be read, the
  log says why and the blocky hands below are used instead.
- The hands take on the world's light: they follow how bright the view in
  front of you is, so they no longer glow at night or in caves.
- Held items sit where your character's hand holds them in Hytale, read from
  Hytale's own first-person hand each frame: a bow is held by its middle,
  and eating, drawing a bow and placing blocks keep Hytale's own motion in
  your hand. Item size scales it from there.
- A faint line runs from your hand to what it points at (the block or mob
  within reach), with a mark on it. It needs the server plugin (updated to
  1.3.0); Line to what you'll interact with turns it off.
- Placing, using and attacking go where your hand points, not your head:
  for the moment a trigger is held, Hytale's camera turns to the spot your
  hand's line reaches and the click waits for it to arrive (Use and place
  where your hand points, World tab).
- Bows draw like real ones, as in Vivecraft. The bow goes in your other
  hand. Bring your main hand to the string, just behind the bow hand (within
  about 20 cm), and squeeze its trigger to take the
  string, pull back (the draw starts once you've pulled about 12 cm) and let
  go to shoot. The arrow flies from your pulling hand through the bow. The
  string hand creaks harder the further you pull, and both hands kick on
  release. Squeezing the trigger away from the bow does nothing. With the
  server plugin, arrows fly from Hytale's eye toward whatever the bow's line
  hits, so they land where the line points (they still drop over distance).
- Holding food up to your mouth eats it.
- Fixed the plugin link filling up with unterminated requests, which could
  stall swings and drop the connection.
- Each controller shows a blocky hand (fist, thumb and sleeve cuff) in place
  of the gray block, and Hytale's own model of your held item sits in the
  right one (Held item in your hand, World tab). Hytale's first-person arms
  are all hidden: Hytale draws each arm as a single model, so its hand can't
  be taken on its own. Item size, Item tilt and Item turn adjust the fit.
- With the server plugin connected, Aim with your hand is set aside and Hytale
  aims with your head: Hytale only draws what its camera faces, so pointing
  your hand behind you blanked out the view in front.
- Swinging a weapon uses Hytale's own attack (its real damage, knockback and
  combos): the plugin sees the weapon and the swing becomes a click. Tools and
  bare hands still hit where your hand goes, and a mob within 1.6 blocks of
  your hand is hit whichever way the controller points.
- Fixed the headset going black after lowering Sharpness: the right eye's
  copies of Hytale's targets asked for more mip levels than the smaller size
  allows, and a failed copy was never retried.
- Swings through the plugin start where your hand shows in the world, not
  where it is from your headset, and the steady view stays within 12 cm of
  Hytale's camera (it reached 58 cm while walking at low frame rates), so hits
  land where you swing.
- The Hytale VR server plugin (HytaleVR.jar) is back and the installer puts it
  in Hytale's Mods folder. With it on, a swing hits whatever your hand moves
  through, with Hytale's own damage and block rules and no swing animation.
  Without it, a swing is still a left click.
- Touch a slot on the hotbar over your hand with your other controller's tip
  to pick it, with a buzz.
- A light tick in your hand when you pull a trigger in the world.
- Steadier laser: small hand tremor is smoothed out of the cursor, quick
  moves go straight through, and it holds still as you pull the trigger so
  clicks land where you aimed.
- Seated (World tab, off): for playing sitting down. Leaning doesn't crouch
  or walk your character.
- In menus (chests, furnaces, inventory) the right grip holds Shift, for
  shift-clicks.
- Lights (torches, glowing blocks) no longer go missing or show up in the wrong
  spots in 3D. Hytale sorts its lights into a grid over its own camera's view;
  each eye now looks lights up through that camera's view instead of its own.
  Lights outside Hytale's own view still can't be found, so the field of view
  is raised too (below).
- Less wobble while moving. Hytale's camera is turned to follow your head by
  sending it mouse motion; that correction now closes less of the gap each
  frame (the camera answers a frame or two late, and closing half of it
  overshot and swayed), ignores tiny errors, and learns the mouse's speed
  over many frames so walking bob can't teach it the wrong direction.
- The stick walks exactly where you look, or where your other hand points
  (World tab), even while Hytale's camera is still catching up.
- Steady view (World tab, on): smooths Hytale's camera sway out of the view
  while following walking, jumping and falling.
- Hytale's own settings are set for VR (World tab, on): view bobbing, camera
  shake and the sprint zoom off, and, if VR starts with Hytale, field of view
  raised to 120 so Hytale draws what the headset's wider eyes see, with room
  to spare while your head turns ahead of Hytale's camera. Set in
  Hytale's settings file when it starts and again as it
  closes, so they're off from the next start. The original file is kept once
  as HytaleVR\hytale_settings_before_vr.json.
- Crouch for real (World tab, on): crouching in your room holds Hytale's
  crouch key, and the view is lifted by however far Hytale lowers its camera
  so it doesn't drop twice.
- Aim with your hand (Hands, off): Hytale aims, breaks and places where the
  right controller points.

## 2.3.1

- Faster 3D: blend, scissor and rasterizer-discard state is tracked from
  Hytale's own calls instead of asked of the driver on every HUD draw. The first
  few hundred answers are checked against the driver, and any mismatch goes
  back to asking.
- Comfort vignette: the edges of your view darken while the stick moves or
  smoothly turns you, and briefly on a snap turn. Strength in the World tab (0 turns it off).

## 2.3.0

- Hands, first pass. In the world:
  - Your held item and arm follow the right controller (left if left-handed),
    pointing where it points. Sliders in the World tab line the item up with
    your grip.
  - The hotbar is cut out of the HUD and floats above your other hand, facing
    you. Its size and where it's cut from are adjustable.
  - Swing to hit: a quick flick of the attack hand clicks once, with a buzz.
    The trigger still works too.

## 2.2.6

- Changing Sharpness while playing no longer turns the screen black. Resizing
  made a new window buffer under a new name, and Hytale kept drawing into the
  old one; the buffer now keeps its name when it changes size or turns off.

## 2.2.5

- Sharpness: checks whether Hytale picked up the bigger size from its 3D
  render size too, gives up only when Hytale is clearly still at the window's
  size, and tries again when you move the slider after it gave up.

## 2.2.4

- The headset stayed frozen on the last big-screen frame in 3D. World frames are
  now copied into the same headset-sized images the big screen uses before
  they're sent to SteamVR, and any frame SteamVR refuses is logged with its
  error.

## 2.2.3

- Faster 3D: Hytale's render targets were re-examined every frame, and each
  question to the driver made it wait for the GPU. They're now looked at again
  only after Hytale changes a texture or framebuffer (or every 600 frames).
- Frames without the world while playing submit nothing, so SteamVR turns the
  last frame with your head instead of showing a stale frame stuck to your view.
- The 5-second log line adds the time spent in our draw hooks per 3D frame.

## 2.2.2

- Fixes chunks missing in the middle distance: besides its occluders, Hytale
  copies the last frame's depth into its occlusion map, and that depth came
  from the eyes, so it hid chunks that were in view. That copy is skipped too
  when "Stop pop-in" is on.
- The log notes every 5 seconds how many frames were drawn per eye and why
  not, to track down 3D dropping out.

## 2.2.1

- Sharpness is off by default (it broke 3D in 2.2.0); the slider is still in
  the World tab to try.
- The switch between the big screen and the world looks at the last 32 frames:
  the world shows once about a third of them drew it, so a world drawn only
  every other frame no longer leaves you on a flashing big screen.

## 2.2.0

- Sharpness: while VR runs, Hytale is told its window has more pixels and
  draws at that size (up to 2.5x), then it's scaled down for
  the monitor. If Hytale keeps drawing at the window's size, it turns itself off
  and says so in the World tab.
- Head height follows your head 1:1 again (within half a meter of where it was
  when 3D started or you last recentered).
- Room-scale walking reworked: the view stays fixed in the world while your
  character catches up, instead of moving with it, so it no longer wobbles.
  Now off by default; turn it on in the World tab.

## 2.1.4

- No more flicker between the big screen and the world while chunks load.
  The headset switches to the world only after it has been drawn for a moment,
  and holds the last world frame through short gaps.
- 3D stays on while you're waiting for chunks with mouse look still on.

## 2.1.3

- Stops pop-in: Hytale's occluder pass is skipped in 3D, so chunks aren't
  hidden because Hytale's own camera thought something blocked them.
  Switchable in the World tab.
- Height: standing up or sitting down no longer puts your eyes through
  ceilings or floors; small head dips still show.
- Leaving a world for the main menu returns to the big screen.

## 2.1.2

- Fixed 3D never starting in a world: Hytale doesn't use SDL's relative mouse
  mode, so "playing" is now also detected from the hidden cursor. The same
  check drives the head-follows-camera and room-scale walking.
- Head-follow mouse motion also carries an absolute position.
- World tab: a "Switch to 3D now" button, and the log notes mouse-look and 3D
  changes.

## 2.1.1

- Room-scale walking: when your head moves away from your character, it steps
  after you, so leaning and walking around no longer show things Hytale culled.
- The main menu's 3D background stays on the big screen. 3D starts once you're
  playing in a world and ends at the next loading screen.
- World tab: the room-walk switch and a note to raise Hytale's field of view.

## 2.1.0

Real 3D in the world, drawn by Hytale's own renderer once per eye.

- Every draw into Hytale's full-screen render targets runs twice: the left eye
  as usual, the right eye into twin targets, each with the headset's camera.
  Shadows and other view-independent passes still run once.
- Hytale's camera block (SceneData) and its loose camera uniforms are rewritten
  per eye: view, projection, reprojection, frustum corners and first-person
  projection.
- The headset steers Hytale's camera, so aiming, movement and what Hytale
  loads follow your head. The right stick turns you (snap or smooth).
- The HUD, game menus and the VR menu float on a panel in front of you.
- Falls back to the big screen whenever there's no world (main menu, loading)
  or if Hytale's renderer doesn't look as expected.
- New World tab in the VR menu: 3D on or off, turning, HUD size and distance,
  world scale.

## 2.0.0

A fresh start. Hytale VR now loads inside Hytale instead of being injected.

- Loads as `opengl32.dll` next to `HytaleClient.exe`, forwarding to the real driver.
- In-game VR menu (F6 or the controller's Y button): VR on and off, screen
  distance, size and height, controller options, menu key, and the renderer log.
- Big-screen VR view of Hytale, menus included, with a floor and a laser pointer.
- Controller play through ordinary keyboard and mouse input.
- Renderer log: one frame of Hytale's render targets, programs, uniform buffers
  and draw calls, plus every shader source, for building real stereo next.
- Small package with `Install.bat` and `Uninstall.bat`.
