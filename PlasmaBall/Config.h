// ESP32-PlasmaBall - a plasma globe for M5Stack devices
// Copyright (c) 2026 Luis Llamas (www.luisllamas.es)
// Licensed under the Apache License, Version 2.0
#pragma once

#include <stdint.h>

namespace Config
{
	// Display
	constexpr uint8_t BRIGHTNESS = 200;          // 0..255
	constexpr uint32_t FRAME_MS = 33;            // frame budget, ~30 fps

	// Plasma
	constexpr int FILAMENTS = 11;                // main discharges (max plasma::MAX_FILAMENTS)
	constexpr uint32_t CYCLE_MS = 10000;         // the free-running animation repeats exactly after this time
	constexpr uint32_t TOUCH_EASE_MS = 180;      // how fast the filaments gather when you touch the glass
	constexpr uint32_t SURGE_DECAY_MS = 700;     // how long a shake surge lasts

	// Motion
	constexpr float TILT_SIGN = 1.0f;            // set to -1 if tilting moves the contact point the wrong way
	constexpr float TILT_GAIN = 1.6f;            // contact point rotation per tilt angle
	constexpr float TOUCH_ANGLE_DEG = -60.0f;    // where B touches the glass before tilting (0 = right, -90 = top)
	constexpr float SHAKE_G = 0.9f;              // |acceleration - 1 g| that counts as a shake
	constexpr uint32_t SHAKE_COOLDOWN_MS = 350;

	// Palette name shown under the globe
	constexpr uint32_t LABEL_MS = 1400;
	constexpr uint32_t LABEL_FADE_MS = 400;
}
