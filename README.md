# ESP32-PlasmaBall

A plasma globe in your pocket: an M5StickC Plus draws a glowing glass ball full of crackling electric filaments. Touch the glass, tilt it, shake it.

<p align="center">
  <img src="docs/images/demo.gif" alt="Plasma globe on an M5StickC Plus: violet filaments crackle from a glowing electrode to the glass, gather at one point and follow the tilt of the device, flare up when it is shaken, and change to blue, orange and green palettes" width="300">
</p>

<p align="center">
  <img alt="Platform: ESP32" src="https://img.shields.io/badge/platform-ESP32-E7352C">
  <img alt="Device: M5StickC Plus" src="https://img.shields.io/badge/device-M5StickC%20Plus-FF6A13">
  <img alt="Framework: Arduino" src="https://img.shields.io/badge/framework-Arduino-00979D">
  <img alt="License: Apache-2.0" src="https://img.shields.io/badge/license-Apache--2.0-blue">
</p>

Everybody has played with a plasma ball: put a finger on the glass and the lightning jumps to it. This sketch fakes one on a 135x240 screen, with no images or recorded frames. Every pixel comes from a small renderer: discharges that wander, branch and fade, light that piles up and turns from coloured glow to white-hot, and a glass globe on a pedestal around it. The buttons and the accelerometer give it the same tricks as the real thing.

## Features

- Eleven filaments that wander around the globe, crackle, fork into fine fingers where they touch the glass, and now and then die out and come back somewhere else.
- A 3D touch: filaments that point towards you or away from you end inside the disc and leave their spot on the front of the glass.
- Touch the glass with button B and the filaments gather at your "finger". Tilt the device to drag it around the globe.
- Shake it for a power surge: brighter, more jagged, more branches.
- Four palettes: Classic, Arctic, Solar and Toxic.
- About 30 fps: only the square around the globe is drawn and sent each frame, with integer maths in the inner loops.
- The free-running animation repeats exactly every 10 seconds, so a recording of it loops without a seam.
- Layout computed from the screen size, so it also fits the 240x320 portrait screen of a Core2, where you touch the globe with your real finger.
- A PC simulator that runs the same code and generates the images of this README.

<p align="center">
  <img src="docs/images/palettes.png" alt="The four palettes: Classic violet and pink, Arctic blue and cyan, Solar orange and red, Toxic green and yellow, with the name of each one under the globe" width="760">
</p>

## How it works

The renderer (`PlasmaGlobe`) works like light on a long exposure: each frame it **deposits energy** into a buffer, then turns energy into colour.

**1. A static scene, drawn once.** The glass (rim, inner haze, reflections), the pedestal and the light on the table are computed pixel by pixel when the sketch starts or the palette changes. After that only the square around the globe (127x127 pixels on the StickC Plus) is redrawn and sent to the screen, a bit more than half the screen.

**2. Where each filament goes.** Every filament has a point on the sphere where it meets the glass, given by an angle around the globe and a depth towards or away from the viewer. Both drift with smooth random signals (Catmull-Rom curves through hashed values), and one in three filaments also orbits the globe slowly. A third signal makes filaments fade out and come back. All of them repeat after `CYCLE_MS`, which is why the animation loops.

**3. The path.** From the electrode to that point the filament is a straight line bent sideways by two noises: large slow bends, and a jagged detail that changes 14 times a second and grows towards the glass, the way real discharges get more ragged at the end. Near the tip it splits into three or four fingers that spread over the glass, and a short side twig comes and goes along the way.

**4. Depositing light.** The path is drawn as a chain of small Gaussian dots into a 16-bit energy buffer. The dots are precomputed at 4x4 sub-pixel offsets, so filaments slide smoothly instead of jumping from pixel to pixel, with no floating point per pixel. A quarter-resolution haze buffer collects a wide, soft glow around each filament and the faint light of the gas. Bright spots go where the filaments touch the glass, and a corona around the electrode.

**5. Energy to colour.** A lookup table gives the colour for each energy level and distance from the centre: centre colour near the electrode, body colour along the filament, tip colour at the glass. Low energy is a coloured glow and high energy burns towards a pale core, as in a real globe where the brightest channels look almost white. The light is added to the glass background, and the electrode is drawn over it as a shaded sphere.

**Interaction.** Touching the glass blends every filament's end point towards the touch point (most of them all the way, one in four only partly), straightens them a little and makes them brighter. A shake sets a surge level that decays in 0.7 s and raises the brightness, the jaggedness and the number of fingers.

This is an artistic effect, not a simulation of a gas discharge.

<p align="center">
  <img src="docs/images/interaction.png" alt="Left: the filaments gathered at the upper right of the glass while button B is held. Right: a surge after shaking, with brighter and more branched filaments" width="400">
</p>

## Hardware

| Device | Status | Notes |
|---|---|---|
| M5StickC Plus | 🟡 compiles, not tested on hardware | Main target, 135x240 |
| M5Stack Core2 | 🟡 compiles, not tested on hardware | Portrait 240x320, touch screen. Tilt axes may not match, see `TILT_SIGN` |

It uses only the built-in screen, buttons, accelerometer and, on the Core2, the touch screen. It uses [M5Unified](https://github.com/m5stack/M5Unified), so the board is detected at run time; other M5Stack devices with a screen should work as well, but they have not been compiled or tested.

The globe needs about 120 KB of heap on the StickC Plus (frame, background and energy buffers), allocated once at start. No PSRAM is needed. If the memory is not there, the screen says so.

## Controls

| Input | Action |
|---|---|
| Button A (front) | Next palette. Its name shows for a moment under the globe |
| Hold button B (side) | Touch the glass: the filaments jump to the upper right |
| Tilt while holding B | Move the touch point around the globe |
| Shake | Power surge |
| Touch screen (Core2) | Touch the globe where you like; tap outside it for the next palette |

## Getting started (Arduino IDE)

1. **ESP32 core.** In *File → Preferences → Additional boards manager URLs* add
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`,
   then install **esp32** by Espressif Systems from *Tools → Board → Boards Manager*. Built with version 4.0.0.
2. **Libraries.** From *Sketch → Include Library → Manage Libraries*, install:
   - **M5Unified** by M5Stack, 0.3.1 or later
   - **M5GFX** by M5Stack, 0.3.1 or later (normally installed with M5Unified)
3. **Board.** *Tools → Board → esp32 → M5StickCPlus* (or `M5Core2`).
4. Open `PlasmaBall/PlasmaBall.ino`, select the port and upload.

With `arduino-cli`:

```bash
arduino-cli compile -b esp32:esp32:m5stack_stickc_plus PlasmaBall
arduino-cli upload  -b esp32:esp32:m5stack_stickc_plus -p <PORT> PlasmaBall
```

## Configuration

In `PlasmaBall/Config.h`:

| Constant | Default | Meaning |
|---|---|---|
| `BRIGHTNESS` | `200` | Screen backlight, 0..255 |
| `FRAME_MS` | `33` | Frame time, about 30 fps |
| `FILAMENTS` | `11` | Number of main filaments (up to 16) |
| `CYCLE_MS` | `10000` | The free-running animation repeats after this time |
| `TOUCH_EASE_MS` | `180` | How fast the filaments gather when you touch the glass |
| `SURGE_DECAY_MS` | `700` | How long a shake surge lasts |
| `TOUCH_ANGLE_DEG` | `-60` | Where button B touches the glass before tilting (0 = right, -90 = top) |
| `TILT_GAIN` | `1.6` | How far the touch point turns per degree of tilt |
| `TILT_SIGN` | `1` | Set to `-1` if tilting moves the touch point the wrong way on your board |
| `SHAKE_G`, `SHAKE_COOLDOWN_MS` | `0.9`, `350` | Acceleration change that counts as a shake, and the minimum time between two |
| `LABEL_MS`, `LABEL_FADE_MS` | `1400`, `400` | How long the palette name stays, and its fade out |

The palettes are at the top of `PlasmaBall/PlasmaGlobe.cpp`: four colours each (centre, body, tip and core), so adding one is adding a line.

## Simulator

`tools/simulator` compiles the real sketch for the PC against a minimal fake of M5Unified, plays a short script with the buttons and the accelerometer, and records the screen to GIF and PNG. To regenerate `docs/images` (needs CMake, a C++17 compiler and, optionally, ImageMagick to shrink the files):

```bash
bash tools/simulator/make_images.sh
```

See [tools/simulator/README.md](tools/simulator/README.md) for details.

## Project structure

```
PlasmaBall/
├── PlasmaBall.ino     setup() and loop(): buttons, accelerometer, touch, palette name, frame timing
├── Config.h           settings
└── PlasmaGlobe.*      the renderer: layout, filaments, light, colour, static scene
tools/simulator/       PC simulator that generates the README images
docs/images/           README images
```

## License

[Apache License 2.0](LICENSE).

Made by [Luis Llamas](https://www.luisllamas.es).
