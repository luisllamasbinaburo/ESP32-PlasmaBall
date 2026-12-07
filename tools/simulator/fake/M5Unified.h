// Just enough of M5Unified / M5GFX to run the sketch on a PC.
// The display is an RGB565 framebuffer the size of an M5StickC Plus screen (135x240).
#pragma once

#include "Arduino.h"
#include "glcdfont.h"
#include <algorithm>
#include <cstring>
#include <vector>

enum : uint16_t { TFT_BLACK = 0x0000, TFT_WHITE = 0xFFFF, TFT_RED = 0xF800 };

enum class textdatum_t : uint8_t
{
	top_left = 0, top_center = 1, top_right = 2,
	middle_left = 4, middle_center = 5, middle_right = 6,
	bottom_left = 8, bottom_center = 9, bottom_right = 10,
};

class SimDisplay
{
public:
	static constexpr int PANEL_W = 135, PANEL_H = 240;   // M5StickC Plus
	std::vector<uint16_t> px;
	int frames = 0;   // pushImage calls of the whole globe, to check the sketch draws every loop

	int32_t width() const { return _w; }
	int32_t height() const { return _h; }
	uint8_t getRotation() const { return _rotation; }
	void setRotation(uint8_t r)
	{
		_rotation = r & 3;
		_w = (r & 1) ? PANEL_H : PANEL_W;
		_h = (r & 1) ? PANEL_W : PANEL_H;
		px.assign(size_t(_w) * _h, 0);
	}
	void setBrightness(uint8_t) {}
	void setSwapBytes(bool swap) { _swap = swap; }
	static uint16_t color565(uint8_t r, uint8_t g, uint8_t b) { return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

	void drawPixel(int32_t x, int32_t y, uint16_t c)
	{
		if (x >= 0 && y >= 0 && x < _w && y < _h) px[size_t(y) * _w + x] = c;
	}
	uint16_t readPixel(int32_t x, int32_t y) const { return (x >= 0 && y >= 0 && x < _w && y < _h) ? px[size_t(y) * _w + x] : 0; }
	void fillScreen(uint16_t c) { std::fill(px.begin(), px.end(), c); }
	void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
	{
		for (int32_t j = y; j < y + h; j++)
			for (int32_t i = x; i < x + w; i++) drawPixel(i, j, c);
	}

	// The sketch sends plain RGB565 values with setSwapBytes(true), as M5GFX expects them
	void pushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t* data)
	{
		for (int32_t j = 0; j < h; j++)
			for (int32_t i = 0; i < w; i++)
			{
				const uint16_t c = data[size_t(j) * w + i];
				drawPixel(x + i, y + j, _swap ? c : uint16_t((c >> 8) | (c << 8)));
			}
		if (h > 1) frames++;
	}

	// Text with the classic 5x7 font (6x8 cell), transparent background
	void setTextSize(float s) { _textSize = (int)s; }
	void setTextColor(uint16_t c) { _textColor = c; }
	void setTextDatum(textdatum_t d) { _datum = d; }
	void drawString(const char* s, int32_t x, int32_t y)
	{
		const int32_t w = (int32_t)strlen(s) * 6 * _textSize, h = 8 * _textSize;
		const int d = (int)_datum;
		if ((d & 3) == 1) x -= w / 2; else if ((d & 3) == 2) x -= w;
		if ((d & 12) == 4) y -= h / 2; else if ((d & 12) == 8) y -= h;
		for (; *s; s++, x += 6 * _textSize)
		{
			const unsigned char* glyph = &glcdfont[(unsigned char)*s * 5];
			for (int i = 0; i < 5; i++)
				for (int j = 0; j < 8; j++)
					if (glyph[i] & (1 << j)) fillRect(x + i * _textSize, y + j * _textSize, _textSize, _textSize, _textColor);
		}
	}

private:
	int32_t _w = 0, _h = 0;
	uint8_t _rotation = 0;
	bool _swap = false;
	int _textSize = 1;
	uint16_t _textColor = 0xFFFF;
	textdatum_t _datum = textdatum_t::top_left;
};

// Buttons: main.cpp sets `pending`; update() latches it so wasPressed() is true for one frame
struct SimButton
{
	bool pending = false, down = false, prev = false;
	bool wasPressed() const { return down && !prev; }
	bool isPressed() const { return down; }
};

struct SimImu
{
	float ax = 0, ay = -1, az = 0;   // standing upright
	bool getAccel(float* x, float* y, float* z) { *x = ax; *y = ay; *z = az; return true; }
};

// The StickC Plus has no touch screen
struct SimTouchDetail
{
	int16_t x = 0, y = 0;
	bool isPressed() const { return false; }
	bool wasClicked() const { return false; }
};
struct SimTouch
{
	uint8_t getCount() const { return 0; }
	const SimTouchDetail& getDetail(size_t = 0) const { return _detail; }
	SimTouchDetail _detail;
};

struct SimConfig {};

struct SimM5
{
	SimDisplay Display;
	SimImu Imu;
	SimTouch Touch;
	SimButton BtnA, BtnB;

	SimConfig config() { return {}; }
	void begin(SimConfig) { Display.setRotation(0); }
	void update()
	{
		for (SimButton* b : { &BtnA, &BtnB }) { b->prev = b->down; b->down = b->pending; }
	}
};

inline SimM5 M5;
