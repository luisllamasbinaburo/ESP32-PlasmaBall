# Simulator

Runs the real `PlasmaBall` sketch on a PC and records the screen, to generate the images of the README.

## Build and run

Needs CMake and a C++17 compiler (Visual Studio, GCC or Clang). From the repository root:

```bash
bash tools/simulator/make_images.sh
```

or by hand:

```bash
cmake -S tools/simulator -B tools/simulator/build
cmake --build tools/simulator/build --config Release
tools/simulator/build/Release/plasma_sim docs/images      # tools/simulator/build/plasma_sim with GCC/Clang
magick docs/images/demo.gif -layers Optimize docs/images/demo.gif   # optional, shrinks it to ~1.5 MB
```

It writes:

| File | Content |
|---|---|
| `demo.gif` | 12 seconds inside a drawn M5StickC Plus body: idle, touch and tilt, a shake, the palettes |
| `palettes.png` | The four palettes side by side, with their names |
| `interaction.png` | Touching the glass, and a shake surge |

The PNG files are written uncompressed; `make_images.sh` recompresses them with ImageMagick if it is installed.

It also prints a loop check: how many pixels change from the end of one animation cycle to the start of the next, next to the same count for an ordinary frame step. If they are alike, the animation loops without a seam.

## How it works

- `main.cpp` includes `PlasmaBall.ino`, and `PlasmaGlobe.cpp` is compiled as it is.
- `fake/M5Unified.h` implements only what the sketch uses: a 135x240 RGB565 display with `pushImage` and text, the accelerometer, buttons A and B and an empty touch screen. Text uses the classic 5x7 font (`fake/glcdfont.h`, from Adafruit GFX, BSD license), the same as the default font on the device.
- `fake/Arduino.h` gives a simulated `millis()` that only moves with the sketch's own `delay()`, so every run produces the same frames.
- The script presses the buttons and sets the accelerometer frame by frame: a slow rocking tilt while B is held, a 2.4 g spike for the shake.
- The GIF keeps one frame out of two (15 fps) and uses one 255-colour palette for the whole animation, chosen with median cut, so colours do not shimmer between frames. `GifWriter.h` is a tiny GIF encoder (from [ESP32_Faces](https://github.com/luisllamasbinaburo/ESP32_Faces)).
