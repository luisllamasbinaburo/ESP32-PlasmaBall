// ESP32-PlasmaBall - a plasma globe for M5Stack devices
// Copyright (c) 2026 Luis Llamas (www.luisllamas.es)
// Licensed under the Apache License, Version 2.0
//
//   Button A          next colour palette
//   Hold button B     touch the glass: the filaments jump to your finger. Tilt to move it.
//   Touch screen      touch the glass where you want (Core2); tap outside the globe for the next palette
//   Shake             power surge

#include <M5Unified.h>

#include "Config.h"
#include "PlasmaGlobe.h"

plasma::Globe globe;
bool ready = false;
uint16_t* lineBuffer = nullptr;

// Tilt-to-move contact point
bool tiltReferenceValid = false;
float tiltReference = 0;
float tiltAngle = 0;
uint32_t lastShakeMs = 0;

// Palette name under the globe
uint32_t labelShownMs = 0;
bool labelVisible = false;
bool labelDrawn = false;

void drawBackground(int y0, int y1);
void showLabel(uint32_t now);
void updateLabel(uint32_t now);
void readMotion(uint32_t now, bool touchStarted, plasma::Input& input);
void readTouchScreen(uint32_t now, plasma::Input& input);
void nextPalette(uint32_t now);

void setup()
{
	auto cfg = M5.config();
	M5.begin(cfg);

	// The scene is a portrait one: turn landscape screens (Core2) upright
	if (M5.Display.width() > M5.Display.height()) M5.Display.setRotation(M5.Display.getRotation() ^ 1);
	M5.Display.setBrightness(Config::BRIGHTNESS);
	M5.Display.setSwapBytes(true);   // the frame holds plain RGB565 values
	M5.Display.fillScreen(TFT_BLACK);

	const int w = M5.Display.width(), h = M5.Display.height();
	lineBuffer = static_cast<uint16_t*>(malloc(w * sizeof(uint16_t)));
	ready = lineBuffer && globe.begin(w, h);
	if (!ready)
	{
		M5.Display.setTextDatum(textdatum_t::middle_center);
		M5.Display.setTextColor(TFT_RED);
		M5.Display.drawString("Not enough RAM", w / 2, h / 2);
		return;
	}

	drawBackground(0, h);
	showLabel(millis());
}

void loop()
{
	M5.update();
	if (!ready)
	{
		delay(100);
		return;
	}
	const uint32_t now = millis();

	if (M5.BtnA.wasPressed()) nextPalette(now);

	plasma::Input input;
	input.touching = M5.BtnB.isPressed();
	input.touchAngle = Config::TOUCH_ANGLE_DEG * DEG_TO_RAD;
	readMotion(now, M5.BtnB.wasPressed(), input);
	readTouchScreen(now, input);

	globe.update(now, input);
	globe.render();
	M5.Display.pushImage(globe.boxX(), globe.boxY(), globe.boxSize(), globe.boxSize(), globe.frame());
	updateLabel(now);

	const uint32_t elapsed = millis() - now;
	if (elapsed < Config::FRAME_MS) delay(Config::FRAME_MS - elapsed);
}

// The static scene, one row at a time (only at start and when the palette changes)
void drawBackground(int y0, int y1)
{
	const int w = M5.Display.width();
	for (int y = y0; y < y1; y++)
	{
		for (int x = 0; x < w; x++) lineBuffer[x] = globe.backgroundPixel(x, y);
		M5.Display.pushImage(0, y, w, 1, lineBuffer);
	}
}

void nextPalette(uint32_t now)
{
	globe.setPalette(globe.palette() + 1);
	drawBackground(0, M5.Display.height());
	showLabel(now);
}

void showLabel(uint32_t now)
{
	labelShownMs = now;
	labelVisible = true;
	labelDrawn = false;
	updateLabel(now);
}

// Draws the palette name, fades it out, and finally clears it
void updateLabel(uint32_t now)
{
	if (!labelVisible) return;
	const uint32_t age = now - labelShownMs;
	const bool fading = age > Config::LABEL_MS;
	if (labelDrawn && !fading) return;   // nothing changes until the fade starts

	const int textSize = M5.Display.width() >= 200 ? 3 : 2;
	const int half = 5 * textSize;
	const int y = globe.labelY();
	drawBackground(y - half, y + half);
	if (age > Config::LABEL_MS + Config::LABEL_FADE_MS)
	{
		labelVisible = false;
		return;
	}

	const plasma::Palette& palette = plasma::PALETTES[globe.palette()];
	const float k = fading ? 1 - (float)(age - Config::LABEL_MS) / Config::LABEL_FADE_MS : 1;
	M5.Display.setTextSize(textSize);
	M5.Display.setTextDatum(textdatum_t::middle_center);
	M5.Display.setTextColor(M5.Display.color565((uint8_t)(palette.tip.r * k), (uint8_t)(palette.tip.g * k), (uint8_t)(palette.tip.b * k)));
	M5.Display.drawString(palette.name, M5.Display.width() / 2, y);
	labelDrawn = true;
}

// Shake for a surge. While B is held, tilting the device moves the contact point around the glass.
void readMotion(uint32_t now, bool touchStarted, plasma::Input& input)
{
	float ax, ay, az;
	if (!M5.Imu.getAccel(&ax, &ay, &az)) return;

	const float g = sqrtf(ax * ax + ay * ay + az * az);
	if (fabsf(g - 1) > Config::SHAKE_G && now - lastShakeMs > Config::SHAKE_COOLDOWN_MS)
	{
		input.surge = true;
		lastShakeMs = now;
	}

	if (touchStarted)
	{
		tiltReferenceValid = false;
		tiltAngle = 0;
	}
	if (!input.touching) return;

	// Rotation of gravity in the plane of the screen, measured from where it was when B was pressed.
	// Ignored while the device lies flat, where that direction means nothing.
	if (ax * ax + ay * ay > 0.15f)
	{
		const float angle = atan2f(ay, ax);
		if (!tiltReferenceValid)
		{
			tiltReference = angle;
			tiltReferenceValid = true;
		}
		float delta = angle - tiltReference;
		if (delta > PI) delta -= TWO_PI;
		if (delta < -PI) delta += TWO_PI;
		tiltAngle += (delta - tiltAngle) * 0.3f;   // light smoothing of the accelerometer noise
	}

	input.touchAngle = Config::TOUCH_ANGLE_DEG * DEG_TO_RAD + Config::TILT_SIGN * Config::TILT_GAIN * tiltAngle;
}

// Devices with a touch screen: the filaments go where the finger is
void readTouchScreen(uint32_t now, plasma::Input& input)
{
	if (M5.Touch.getCount() == 0) return;
	const auto& t = M5.Touch.getDetail();
	const float dx = t.x - globe.centerX(), dy = t.y - globe.centerY();
	const float d = sqrtf(dx * dx + dy * dy);
	if (d <= globe.radius() * 1.1f)
	{
		if (t.isPressed())
		{
			input.touching = true;
			input.touchAngle = atan2f(dy, dx);
			input.touchReach = d / globe.radius();
		}
	}
	else if (t.wasClicked())
		nextPalette(now);
}
