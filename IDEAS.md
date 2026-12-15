# Ideas (branch `ideas`, local, not pushed)

Five built ideas and two proposals. Each built idea has native tests, and each test failed under a
one-line break of the code it guards. ASan/UBSan is clean and all five device envs build. An
independent review found four bugs, all fixed (0159817). Only F has run the branch: the other bench
boards are in a watch.

## How to try them

- F (5B91044947) runs this branch. The new modes sit after Fermat Spiral (55) in the cycle: Level 56,
  Dice 57, Hourglass 58, Maze 59. Jump to one with `tools/flash.py s3-touch --anim 57 --port <F>` or
  `{"cmd":"anim","id":57}`.
- Level: tilt it. On the flat view, tap to zero; tap again after half a turn on the same spot.
- Dice: shake it or tap it. From the bench: `{"cmd":"roll"}`.
- Hourglass: tap to fill; tap a full glass to change its length; turn it over; lay it down to pause.
- Maze: tilt it; tap for a new maze. It grows every 3 solves; `{"cmd":"mazelevel","n":2}` jumps to
  the largest.
- Any eye mode: rest a finger and the gaze follows; hold it 1.2 s to pet; 2.5 s calms a scared or
  annoyed eye.
- Previews without a board: the GIFs in `tmp/ideas-gifs/`, and the stills in the notes store under
  `docs/ideas/`.

## Taking one idea alone

The fixes landed after the features, so an idea is its feature commits plus parts of shared fixes:
- Level: 92018ea, e38c80c, fbf4bf4; then 0159817 (NaN guard, the boot rotation lock).
- Dice: eca9676 (also renames gQrDirty to gStaticDirty, which Hourglass and Maze rely on), c11d979.
- Finger gaze and petting: a86a730, cf1328f; then 0159817 (pet release, reset on mode change,
  touchLastHoldMs).
- Hourglass: 388c627, c11d979, 794766b; then 0159817 (the boot rotation lock).
- Maze: 6eb2a34; then 0159817 (play time, the boot rotation lock).
The ids are sequential (56 to 59), so taking a later one without an earlier one means moving its id
and the id tests (`test_anim_select`, `test_greetz`).

## Built

### 1. Level (id 56)
A spirit level on the round panel (`level.h`, `test/test_level`).
- **Flat:** a bubble floats uphill over rings at 1, 2, 5 and 10 degrees (8 px per degree). Past ~11
  degrees it rests against the wall. The readout is the tilt in degrees.
- **On edge:** the liquid's surface becomes a horizon line. The readout is the angle off the nearest
  quarter turn, so the board reads 0 upright, sideways or upside down. Hysteresis on |gz| (0.45/0.55 g)
  stops the two views from flickering.
- Inside 0.5 degrees the markings and the readout turn green.
- The bubble moves on a critically damped spring. It glides to rest in about 0.6 s with no overshoot,
  and the motion is the same at any frame rate.
- It draws straight into the framebuffer (no GFX calls). Rotation is locked to 0 on entry, like Fluid.
  With no IMU it shows a centred bubble and "no IMU".

**Zeroing.** The QMI8658 reads a few mg off flat, a different amount per chip, and one degree is about
17 mg. Without zeroing, a unit may never read 0.0 on a level table.
- Tap the flat view once and the current reading becomes zero, which is right on a level surface.
- Then, within 60 s, turn the unit half a turn on the same spot and tap again. The surface's own tilt
  reverses in the board's frame while the chip's offset does not, so the average of the two taps is
  the offset alone. That makes any flat surface good enough.
- A reading more than ~5.7 degrees off flat is refused ("too tilted"): it is a tilted unit, not a
  chip. A tap on the edge view says "lay it flat".
- The zero lives in its own NVS key (`lvlzero`, like `lastid`), not in the config. The log prints
  `[level] zero tap|flip <ox> <oy> g` on each accepted tap.
- The readout now reads a low-passed gravity (0.3 s), so the tenths do not flicker. The bubble keeps
  its own spring on the raw reading.

To check on hardware:
- Bubble direction. The bubble must go to the HIGH side. It uses `screenGravity`, the mapping Fluid's
  pool already proves on hardware, so only a look at a tilted board is missing. The `az` sign cannot
  matter: Level uses only |gz|.
- Zeroing (above). It has run on no board: F stands on edge, so a tap there only says "lay it flat".

Measured on F (a ship board standing on edge, so mostly the edge view):
- The first cut drew pixel by pixel and cost **26 ms** a frame. That gave 25 fps, pinned the flush
  clock at 240 MHz and lost the nap. Row spans, a shade table and the squared distance for the bubble
  brought it to **5.1 ms** on edge. It now holds 31 fps with the flush clock at 80, and the frames are
  pixel-identical to the first cut except for ties at exact quarter turns.
- The flat view measured 6.1 ms in a timing build (rows 4.0, bubble 1.7, text 0.4), before the bubble
  dropped its per-pixel square root. Not measured since, because F would have to lie flat.
- A look at the panel is still needed: nothing here can see the screen.

### 2. Dice (id 57)
Shake the unit, or tap the panel, and a d6 tumbles on green felt and lands (`dice.h`, `test/test_dice`).
- The face comes from `esp_random()`, never from the motion. The motion only starts the roll.
- A roll lasts 1.4 s of wall clock, 6 to 10 quarter turns with an ease-out. The die changes face at
  each quarter turn and shows its result one quarter turn early, so it settles onto the result instead
  of changing face at rest. It always lands square to the screen, even when re-rolled mid-tumble.
- It hops three times as it rolls: it grows a little and its shadow drifts away from it.
- The 1 is a larger red pip. The bevel and pips are anti-aliased (four sub-rows per row on the outline).
- "shake or tap" shows until the first roll after boot.
- A shake arrives the way it does for Boids and Starfield (`g_disturbGen`). A touch tap sets a flag in
  the touch handler. A knock on the case (the IMU tap engine) does NOT roll it: idle boards log about
  one stray knock every 4 min, and a die that re-rolls itself would read as broken.

To check on hardware: the render cost, and whether a shake reliably rolls it (the shake detector
needs 4 alternating peaks within 700 ms).

### 3. Look at my finger, and petting (eye modes)
Rest a finger on the panel in any eye mode and the gaze follows it (`finger_gaze.h`,
`test/test_finger_gaze`).
- The gaze glides to the finger (about 0.2 s to settle, the same at any frame rate) and reaches only as
  far as the eye's own wander does. Let go and the eye lingers where the finger left, blinks, and
  wanders on.
- It runs in the wander branch only, so the eye events and the tap jitter keep priority. A finger
  also holds off new events while it is down.
- The carousel owns the finger while it is open.
- A finger-down bit held for 30 s counts as a wedged I2C bus, the case the carousel already guards
  against. The eye takes its gaze back until the bit clears, so a stuck bit cannot hold the gaze or
  keep the unit awake.
- Touch arrives already in screen space, so it works at either flip.

Petting. A finger held on the eye for 1.2 s, resting or stroking, makes it cheerful: the smile lids
and a cheerful pupil. The log prints `[eye] mood cheerful`, so petting shows in a passive log. After
2.5 s, petting calms a scared or annoyed eye at once, with no grumpy eye roll
(`EyeTemper::soothe`). It also forgives the jostles the eye remembers, so the next single knock
starts from calm. A tap or a swipe ends far short of 1.2 s and never counts.

To check on hardware: all of it. A finger is the only test, and nobody here has one on a board.

### 4. Hourglass (id 58)
A sand timer that obeys gravity (`hourglass.h`, `test/test_hourglass`).
- Stand the unit up and the sand runs down. Turn it over and it runs back from wherever it was, as a
  real hourglass does: turned over a minute into a 3-minute run, it runs that minute back.
- Lay it on its side or flat and the sand stops, which pauses the timer.
- A tap refills the top bulb. A tap on a full bulb steps to the next length: 1, 3, 5, 10, 25 min.
- The time left shows beside the neck, upright for whoever holds it. When the top empties, the sand
  glows for 8 s. An empty glass shows, dimmed, the length a tap would start.
- The sand piles taller in the narrow neck than at the wide cap, because the area is summed row by
  row, and a stream falls through the neck while it runs.
- A glass with nothing moving (empty or lying down) is drawn once and held, like Dice at rest.

Limits: the sand only runs while the mode is on screen, and nothing sounds or buzzes at the end.

To check on hardware: the render cost while it runs, and the feel of turning it over.

### 5. Maze (id 59)
Tilt the unit to roll a marble through a round labyrinth to the centre, where a small eye watches it
come (`maze.h`, `test/test_maze`).
- Each maze is carved fresh by a randomized depth-first search over rings of 6 to 24 cells. The
  tests check 199 seeds per size: every maze has exactly one path between any two cells and one gap
  into the goal.
- It grows as you solve: 5 rings (78 cells), then 6 (102) after 3 solves, then 7 (126, with an r4
  marble in place of r5) after 6. Seven is the cap: every gap leaves the marble at least 3 px, and an
  8th ring would leave 1.4 px even with the smaller marble. The count is RAM only, so a power-off
  starts again at 5 rings. A tap's new maze does not count. The solve screen says "bigger maze next"
  when the next one grows.
- The marble starts in the outer cell farthest from the goal along the maze, not a random one. That
  makes the way home 1.8x as long on average (5 rings: 22 to 40 cells, 1000 seeds).
- A steered marble (the GIF preview's BFS steering, at most 0.45 g) solved 200 of 200 seeds at each
  size, in 33, 40 and 50 s on average (at the current speed). It solved none with a marble too big for the gaps, and all with
  only 1.1 px of slack, so the physics does not set the cap. The 3 px rule is a guess at what a hand
  can do.
- The marble rolls on gravity (875 px/s^2 per g), with friction and a top speed (275 px/s), in
  substeps of 1/300 s. Each substep moves it under a px, well under a wall's thickness (2.6 px), so it
  cannot pass through one. The owner played 7 rings on F at 700 and 220 and found it "a touch too
  slow"; all three were scaled by 1.25. Hitting a wall bounces it back
  30%; resting against one does not, so it lies still instead of buzzing.
- One wall test serves both the drawing and the collisions, so what you see is what stops the marble.
- Reach the centre and the time shows for 3 s; then a new maze. A tap deals a new maze at once.
- The maze stays in the framebuffer. A frame repaints only the marble's old box, the marble and the
  eye, about 0.7 ms on F, and a marble at rest holds the frame. A full maze draw (new game or mode
  entry) took 145 ms; a polynomial atan2 and no float divides brought it to 68 ms, one hitch per maze.

Limits: no sound or haptics at the goal; the full draw is still a two-frame hitch.

To check on hardware: the feel at 875 and 275. At the old 700 and 220, 7 rings played "pretty good"
by hand.

## Proposed, not built

### 6. Firefly sync
Units in radio range blink in unison. Each eye's blink becomes a pulse-coupled oscillator
(Mirollo-Strogatz): when a unit hears a neighbour blink over ESP-NOW, it nudges its own blink phase
forward. A shelf of units drifts into lockstep within a few minutes, and each still blinks on its own
when alone. The cost: the radio must listen, which stops the frame-gap nap. So make it USB-only or a
config toggle, off by default. Testing it needs two free boards. A native simulation can test that
the phases converge.

### 7. Pick up to wake
Use the QMI8658's wake-on-motion as a deep-sleep wake source: pick the unit up and the eye opens. Two
risks:
- Deep-sleep wake sources are sticky. `ext1` also turns off the pull-ups on the pins it is given (see
  the CLAUDE.md gotchas).
- It conflicts with `imu-poweroff`, which turns the IMU off in deep sleep for power.

The cost in sleep current decides between the two.
