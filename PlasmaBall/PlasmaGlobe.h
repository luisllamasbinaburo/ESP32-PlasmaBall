// ESP32-PlasmaBall - a plasma globe for M5Stack devices
// Copyright (c) 2026 Luis Llamas (www.luisllamas.es)
// Licensed under the Apache License, Version 2.0
//
// The plasma globe renderer. It knows nothing about M5Stack: it draws RGB565 pixels into its own
// buffer, so the same code runs on the device and in the PC simulator.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace plasma
{
	constexpr int MAX_FILAMENTS = 16;

	struct Rgb
	{
		uint8_t r, g, b;
	};

	// Colours of one look. Each filament fades from `center` near the electrode, through `body`,
	// to `tip` where it touches the glass, and turns towards `core` where it is brightest.
	struct Palette
	{
		const char* name;
		Rgb center, body, tip, core;
	};

	extern const Palette PALETTES[];
	extern const int PALETTE_COUNT;

	// What the user is doing this frame
	struct Input
	{
		bool touching = false;   // a finger (button B or the touch screen) is on the glass
		float touchAngle = 0;    // where, in radians on screen: 0 = right, -pi/2 = top
		float touchReach = 1;    // distance from the centre, as a fraction of the radius (1 = the rim)
		bool surge = false;      // the device was shaken this frame
	};

	class Globe
	{
	public:
		Globe() = default;
		~Globe();
		Globe(const Globe&) = delete;
		Globe& operator=(const Globe&) = delete;

		// Lays out the scene for a portrait screen and allocates the buffers (about 100 KB on a
		// 135x240 screen). Returns false if there is not enough memory.
		bool begin(int screenWidth, int screenHeight);

		void setPalette(int index);
		int palette() const { return _palette; }

		// Advances the animation to `nowMs` (any clock that counts milliseconds, wrap-around is fine)
		void update(uint32_t nowMs, const Input& input);

		// Draws the current state into frame(): a square of boxSize() pixels at (boxX(), boxY())
		void render();

		const uint16_t* frame() const { return _out; }
		int boxX() const { return _boxX; }
		int boxY() const { return _boxY; }
		int boxSize() const { return _size; }

		// The static scene (glass, pedestal, floor) at any screen pixel, in RGB565.
		// The sketch draws the whole screen with it once; after that only the box changes.
		uint16_t backgroundPixel(int x, int y) const;

		// Screen geometry, for touch input and for placing the palette name
		float centerX() const { return _cx; }
		float centerY() const { return _cy; }
		float radius() const { return _radius; }
		int labelY() const { return _labelY; }

	private:
		static constexpr int BANDS = 16;     // radial colour bands
		static constexpr int LEVELS = 256;   // energy levels per band
		static constexpr int SUB = 4;        // sub-pixel positions of the stamp kernels
		static constexpr int THIN = 5;       // filament kernel size
		static constexpr int BLOB = 9;       // contact point kernel size

		// Layout
		int _width = 0, _height = 0;
		int _boxX = 0, _boxY = 0, _size = 0;
		float _cx = 0, _cy = 0, _radius = 0;   // screen coordinates
		float _c = 0;                          // globe centre inside the box
		float _electrode = 0;
		float _collarTop = 0, _collarBottom = 0, _baseBottom = 0;
		int _labelY = 0;

		// Buffers
		uint16_t* _background = nullptr;   // static scene inside the box
		uint16_t* _out = nullptr;          // the frame that is sent to the display
		uint16_t* _energy = nullptr;       // light deposited by the filaments this frame
		uint8_t* _band = nullptr;          // radial colour band of each pixel
		int16_t* _spanLeft = nullptr;      // visible glass on each row of the box
		int16_t* _spanRight = nullptr;
		uint16_t* _haze = nullptr;         // soft glow, at a quarter of the resolution
		uint16_t* _ambient = nullptr;
		uint8_t* _hazeIndex = nullptr;     // bilinear upsampling of the haze
		uint8_t* _hazeWeight = nullptr;
		int _hazeSize = 0;
		uint16_t* _electrodeGlow = nullptr;
		uint16_t* _electrodeColor = nullptr;
		uint8_t* _electrodeAlpha = nullptr;
		int _glowRadius = 0, _sphereRadius = 0;

		uint16_t _lut[BANDS][LEVELS] = {};
		uint8_t _thin[SUB][SUB][THIN][THIN] = {};
		uint8_t _blob[SUB][SUB][BLOB][BLOB] = {};

		// Animation state
		int _palette = 0;
		uint32_t _lastMs = 0, _phaseMs = 0;
		bool _clockStarted = false;
		float _touch = 0, _touchAngle = 0, _touchReach = 1;
		float _surge = 0;
		uint32_t _surges = 0;

		void release();
		bool isPedestal(float x, float y) const;
		void buildKernels();
		void buildScene();
		void buildPalette();

		void drawFilament(int index, float phase);
		void stampThin(float x, float y, int power);
		void stampBlob(float x, float y, int power);
		void line(float x0, float y0, float x1, float y1, int power);
		void addHaze(float x, float y, int amount);
		void compose();
	};
}
