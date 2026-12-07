// ESP32-PlasmaBall - a plasma globe for M5Stack devices
// Copyright (c) 2026 Luis Llamas (www.luisllamas.es)
// Licensed under the Apache License, Version 2.0

#include "PlasmaGlobe.h"
#include "Config.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace plasma
{
	//                 name        centre            body              tip               core
	const Palette PALETTES[] = {
		{ "CLASSIC", { 255, 60, 200 }, { 150, 70, 255 }, { 255, 50, 160 }, { 240, 215, 255 } },
		{ "ARCTIC",  { 120, 200, 255 }, { 40, 110, 255 }, { 60, 235, 255 }, { 225, 245, 255 } },
		{ "SOLAR",   { 255, 150, 40 }, { 255, 80, 20 }, { 255, 45, 15 }, { 255, 240, 190 } },
		{ "TOXIC",   { 190, 255, 40 }, { 30, 220, 90 }, { 210, 255, 40 }, { 230, 255, 210 } },
	};
	const int PALETTE_COUNT = sizeof(PALETTES) / sizeof(PALETTES[0]);

	namespace
	{
		constexpr float PI_F = 3.14159265f;
		constexpr float TAU_F = 2 * PI_F;

		constexpr float FILAMENT_POWER = 330;   // energy of a filament at full strength
		constexpr int ENERGY_SHIFT = 3;         // energy >> 3 = colour level (0..255)
		constexpr int CRACKLE = 140;            // shape changes of the jagged detail per cycle
		constexpr int SWAY = 20;                // shape changes of the large bends per cycle

		inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
		inline float sq(float x) { return x * x; }
		inline float mix(float a, float b, float t) { return a + (b - a) * t; }
		inline float smoothstep(float a, float b, float x)
		{
			const float t = clampf((x - a) / (b - a), 0, 1);
			return t * t * (3 - 2 * t);
		}

		uint16_t rgb565(float r, float g, float b)
		{
			const int ri = (int)clampf(r + 0.5f, 0, 255), gi = (int)clampf(g + 0.5f, 0, 255), bi = (int)clampf(b + 0.5f, 0, 255);
			return uint16_t(((ri >> 3) << 11) | ((gi >> 2) << 5) | (bi >> 3));
		}

		// Light adds up: per channel sum, saturated
		inline uint16_t addSaturate(uint16_t a, uint16_t b)
		{
			uint32_t r = (a >> 11) + (b >> 11), g = ((a >> 5) & 63) + ((b >> 5) & 63), bl = (a & 31) + (b & 31);
			if (r > 31) r = 31;
			if (g > 63) g = 63;
			if (bl > 31) bl = 31;
			return uint16_t((r << 11) | (g << 5) | bl);
		}

		inline uint16_t blend565(uint16_t a, uint16_t b, uint32_t alpha)
		{
			const uint32_t ia = 256 - alpha;
			const uint32_t r = ((a >> 11) * ia + (b >> 11) * alpha) >> 8;
			const uint32_t g = (((a >> 5) & 63) * ia + ((b >> 5) & 63) * alpha) >> 8;
			const uint32_t bl = ((a & 31) * ia + (b & 31) * alpha) >> 8;
			return uint16_t((r << 11) | (g << 5) | bl);
		}

		uint32_t hash(uint32_t a, uint32_t b, uint32_t c)
		{
			uint32_t h = a * 0x9E3779B1u + b * 0x85EBCA77u + c * 0xC2B2AE3Du + 0x27D4EB2Fu;
			h ^= h >> 15; h *= 0x2C1B3C6Du;
			h ^= h >> 12; h *= 0x297A2D39u;
			h ^= h >> 15;
			return h;
		}
		inline float hashSigned(uint32_t a, uint32_t b, uint32_t c) { return (hash(a, b, c) & 0xFFFF) / 32767.5f - 1; }
		inline float hash01(uint32_t a, uint32_t b, uint32_t c) { return (hash(a, b, c) & 0xFFFF) / 65535.0f; }
		inline uint32_t wrap(int i, int period) { i %= period; return uint32_t(i < 0 ? i + period : i); }

		// Smooth random signal that repeats every `period` units of t. Catmull-Rom through hashed
		// values: unlike plain value noise it does not slow down at every control point.
		float loopNoise(uint32_t seed, float t, int period)
		{
			const int i = (int)floorf(t);
			const float f = t - i;
			const float p0 = hashSigned(seed, wrap(i - 1, period), 1), p1 = hashSigned(seed, wrap(i, period), 1);
			const float p2 = hashSigned(seed, wrap(i + 1, period), 1), p3 = hashSigned(seed, wrap(i + 2, period), 1);
			return 0.5f * (2 * p1 + (p2 - p0) * f + (2 * p0 - 5 * p1 + 4 * p2 - p3) * f * f + (3 * (p1 - p2) + p3 - p0) * f * f * f);
		}

		// Value noise along a filament (x) that also repeats in time (t, `period` units)
		float pathNoise(uint32_t seed, float x, float t, int period)
		{
			const int xi = (int)floorf(x), ti = (int)floorf(t);
			float fx = x - xi, ft = t - ti;
			fx = fx * fx * (3 - 2 * fx);
			ft = ft * ft * (3 - 2 * ft);
			const uint32_t t0 = wrap(ti, period), t1 = wrap(ti + 1, period);
			const float a = mix(hashSigned(seed, uint32_t(xi), t0), hashSigned(seed, uint32_t(xi + 1), t0), fx);
			const float b = mix(hashSigned(seed, uint32_t(xi), t1), hashSigned(seed, uint32_t(xi + 1), t1), fx);
			return mix(a, b, ft);
		}

		// Shortest signed rotation from angle a to angle b
		float angleTo(float a, float b)
		{
			float d = fmodf(b - a + PI_F, TAU_F);
			if (d < 0) d += TAU_F;
			return d - PI_F;
		}

		template <typename T>
		T* allocate(size_t count)
		{
			return static_cast<T*>(calloc(count, sizeof(T)));
		}
	}

	Globe::~Globe()
	{
		release();
	}

	void Globe::release()
	{
		void* buffers[] = { _background, _out, _energy, _band, _spanLeft, _spanRight, _haze, _ambient,
			_hazeIndex, _hazeWeight, _electrodeGlow, _electrodeColor, _electrodeAlpha };
		for (void* b : buffers) free(b);
		_background = _out = _energy = _haze = _ambient = _electrodeGlow = _electrodeColor = nullptr;
		_band = _hazeIndex = _hazeWeight = _electrodeAlpha = nullptr;
		_spanLeft = _spanRight = nullptr;
	}

	bool Globe::begin(int screenWidth, int screenHeight)
	{
		release();
		if (screenWidth < 40 || screenHeight < 60) return false;
		_width = screenWidth;
		_height = screenHeight;

		// The globe fills the width of a narrow screen and leaves room below for the pedestal
		const int r = (int)fminf(screenWidth * 0.45f, screenHeight * 0.30f);
		_radius = (float)r;
		_size = 2 * r + 7;
		_c = (_size - 1) * 0.5f;
		_boxX = (screenWidth - _size) / 2;
		_boxY = (int)(screenHeight * 0.43f) - (int)_c;
		_cx = _boxX + _c;
		_cy = _boxY + _c;
		_electrode = _radius * 0.12f;
		_collarTop = _cy + 0.80f * _radius;
		_collarBottom = _cy + 1.02f * _radius;
		_baseBottom = _cy + 1.42f * _radius;
		_labelY = (int)((_baseBottom + 0.1f * _radius + screenHeight) * 0.5f);

		const size_t pixels = size_t(_size) * _size;
		_hazeSize = (_size >> 2) + 3;
		_glowRadius = (int)ceilf(_electrode * 3.2f);
		_sphereRadius = (int)ceilf(_electrode) + 1;
		const size_t glowPixels = size_t(2 * _glowRadius + 1) * (2 * _glowRadius + 1);
		const size_t spherePixels = size_t(2 * _sphereRadius + 1) * (2 * _sphereRadius + 1);

		// Several small blocks instead of one big one: the ESP32 heap is fragmented
		_background = allocate<uint16_t>(pixels);
		_out = allocate<uint16_t>(pixels);
		_energy = allocate<uint16_t>(pixels);
		_band = allocate<uint8_t>(pixels);
		_spanLeft = allocate<int16_t>(_size);
		_spanRight = allocate<int16_t>(_size);
		_haze = allocate<uint16_t>(size_t(_hazeSize) * _hazeSize);
		_ambient = allocate<uint16_t>(size_t(_hazeSize) * _hazeSize);
		_hazeIndex = allocate<uint8_t>(_size);
		_hazeWeight = allocate<uint8_t>(_size);
		_electrodeGlow = allocate<uint16_t>(glowPixels);
		_electrodeColor = allocate<uint16_t>(spherePixels);
		_electrodeAlpha = allocate<uint8_t>(spherePixels);
		if (!_background || !_out || !_energy || !_band || !_spanLeft || !_spanRight || !_haze || !_ambient ||
			!_hazeIndex || !_hazeWeight || !_electrodeGlow || !_electrodeColor || !_electrodeAlpha)
		{
			release();
			return false;
		}

		buildKernels();
		buildScene();
		setPalette(_palette);

		_clockStarted = false;
		_lastMs = _phaseMs = 0;
		_touch = _surge = 0;
		_touchAngle = 0;
		_touchReach = 1;
		_surges = 0;
		return true;
	}

	// ---------------------------------------------------------------- precomputed tables

	void Globe::buildKernels()
	{
		// Gaussian dots at SUB x SUB sub-pixel offsets: a filament moves smoothly instead of
		// jumping from pixel to pixel, with no float maths per pixel at draw time
		for (int sy = 0; sy < SUB; sy++)
			for (int sx = 0; sx < SUB; sx++)
			{
				const float ox = (float)sx / SUB, oy = (float)sy / SUB;
				for (int ky = 0; ky < THIN; ky++)
					for (int kx = 0; kx < THIN; kx++)
					{
						const float d2 = sq(kx - THIN / 2 - ox) + sq(ky - THIN / 2 - oy);
						_thin[sy][sx][ky][kx] = (uint8_t)(255 * expf(-d2 / (2 * sq(0.62f))) + 0.5f);
					}
				for (int ky = 0; ky < BLOB; ky++)
					for (int kx = 0; kx < BLOB; kx++)
					{
						const float d2 = sq(kx - BLOB / 2 - ox) + sq(ky - BLOB / 2 - oy);
						_blob[sy][sx][ky][kx] = (uint8_t)(255 * expf(-d2 / (2 * sq(1.7f))) + 0.5f);
					}
			}
	}

	bool Globe::isPedestal(float x, float y) const
	{
		if (y < _collarTop || y > _baseBottom) return false;
		const float ax = fabsf(x - _cx) / _radius;
		if (y < _collarBottom)
		{
			// The cup that holds the globe. Its front lip is an arc that dips in the middle.
			const float t = (y - _collarTop) / (_collarBottom - _collarTop);
			if (ax > 0.60f + 0.05f * t) return false;
			const float lip = 0.07f * _radius * sqrtf(fmaxf(0, 1 - sq(ax / 0.60f)));
			return y >= _collarTop + lip;
		}
		const float t = (y - _collarBottom) / (_baseBottom - _collarBottom);
		return ax <= 0.68f + 0.20f * t;
	}

	void Globe::buildScene()
	{
		// Visible glass on each row, and the colour band of each pixel
		const float r2 = sq(_radius - 0.5f);
		for (int y = 0; y < _size; y++)
		{
			int left = -1, right = -2;
			for (int x = 0; x < _size; x++)
			{
				const float d2 = sq(x - _c) + sq(y - _c);
				const int band = (int)(sqrtf(d2) / _radius * BANDS);
				_band[size_t(y) * _size + x] = (uint8_t)(band < BANDS ? band : BANDS - 1);
				if (d2 < r2 && !isPedestal(_boxX + x, _boxY + y))
				{
					if (left < 0) left = x;
					right = x;
				}
			}
			_spanLeft[y] = (int16_t)(left < 0 ? 0 : left);
			_spanRight[y] = (int16_t)(left < 0 ? -1 : right);
		}

		// The haze grid has one cell every 4 pixels; each pixel interpolates the four nearest cells
		for (int i = 0; i < _size; i++)
		{
			const float g = fmaxf(0, (i - 1.5f) / 4);
			_hazeIndex[i] = (uint8_t)g;
			_hazeWeight[i] = (uint8_t)fminf(255, (g - (int)g) * 256);
		}

		// Faint glow of the gas, stronger in the middle
		for (int j = 0; j < _hazeSize; j++)
			for (int i = 0; i < _hazeSize; i++)
			{
				const float d = sqrtf(sq(i * 4 + 1.5f - _c) + sq(j * 4 + 1.5f - _c)) / _radius;
				_ambient[j * _hazeSize + i] = (uint16_t)(d < 1 ? 36 + 110 * sq(1 - d) : 0);
			}

		// Corona around the electrode: a bright ring at its surface and a wide soft glow
		const int gs = 2 * _glowRadius + 1;
		for (int j = 0; j < gs; j++)
			for (int i = 0; i < gs; i++)
			{
				const float d = sqrtf(sq((float)(i - _glowRadius)) + sq((float)(j - _glowRadius)));
				const float glow = 550 * expf(-sq((d - _electrode) / (0.50f * _electrode))) + 520 * expf(-sq(d / (2.0f * _electrode)));
				_electrodeGlow[j * gs + i] = (uint16_t)glow;
			}

		// Antialiased edge of the electrode sphere
		const int ss = 2 * _sphereRadius + 1;
		for (int j = 0; j < ss; j++)
			for (int i = 0; i < ss; i++)
			{
				const float d = sqrtf(sq((float)(i - _sphereRadius)) + sq((float)(j - _sphereRadius)));
				_electrodeAlpha[j * ss + i] = (uint8_t)(clampf(_electrode + 0.5f - d, 0, 1) * 255);
			}
	}

	void Globe::setPalette(int index)
	{
		_palette = ((index % PALETTE_COUNT) + PALETTE_COUNT) % PALETTE_COUNT;
		if (!_out) return;
		buildPalette();

		for (int y = 0; y < _size; y++)
			for (int x = 0; x < _size; x++)
				_background[size_t(y) * _size + x] = backgroundPixel(_boxX + x, _boxY + y);
		memcpy(_out, _background, size_t(_size) * _size * sizeof(uint16_t));
	}

	void Globe::buildPalette()
	{
		const Palette& p = PALETTES[_palette];

		// Colour of light for each (distance from the centre, energy). Low energy gives the
		// coloured halo; high energy burns towards the pale core colour.
		for (int band = 0; band < BANDS; band++)
		{
			const float rr = (band + 0.5f) / BANDS;
			const float toBody = smoothstep(0.10f, 0.40f, rr), toTip = smoothstep(0.62f, 0.97f, rr);
			const float hr = mix(mix(p.center.r, p.body.r, toBody), p.tip.r, toTip);
			const float hg = mix(mix(p.center.g, p.body.g, toBody), p.tip.g, toTip);
			const float hb = mix(mix(p.center.b, p.body.b, toBody), p.tip.b, toTip);
			for (int level = 0; level < LEVELS; level++)
			{
				const float e = level * 4.0f / (LEVELS - 1);   // 1 = a normal filament
				const float glow = 1 - expf(-1.5f * e);
				const float hot = smoothstep(0.8f, 3.2f, e);
				const float halo = glow * (1 - 0.5f * hot);
				_lut[band][level] = rgb565(hr * halo + p.core.r * hot, hg * halo + p.core.g * hot, hb * halo + p.core.b * hot);
			}
		}

		// The electrode: a glass sphere glowing from inside, brighter at the edge, with a highlight
		const int ss = 2 * _sphereRadius + 1;
		for (int j = 0; j < ss; j++)
			for (int i = 0; i < ss; i++)
			{
				const float dx = (i - _sphereRadius) / _electrode, dy = (j - _sphereRadius) / _electrode;
				const float d = fminf(1, sqrtf(dx * dx + dy * dy));
				const float rim = d * d * d;
				const float facing = sqrtf(1 - d * d);
				const float highlight = expf(-(sq(dx + 0.35f) + sq(dy + 0.40f)) * 7);
				const float k = 0.62f + 0.50f * rim;
				_electrodeColor[j * ss + i] = rgb565(
					p.center.r * k + p.core.r * 0.20f * facing + 255 * 0.65f * highlight,
					p.center.g * k + p.core.g * 0.20f * facing + 255 * 0.65f * highlight,
					p.center.b * k + p.core.b * 0.20f * facing + 255 * 0.65f * highlight);
			}
	}

	uint16_t Globe::backgroundPixel(int x, int y) const
	{
		if (!_out) return 0;
		const Palette& p = PALETTES[_palette];
		const float fx = (float)x, fy = (float)y;
		const float dx = (fx - _cx) / _radius, dy = (fy - _cy) / _radius;
		const float ax = fabsf(dx);
		const float d = sqrtf(dx * dx + dy * dy);

		// Glass: neutral blue grey, tinted a little by the plasma
		const float gr = mix(110, p.body.r, 0.35f), gg = mix(130, p.body.g, 0.35f), gb = mix(185, p.body.b, 0.35f);
		float r = 0, g = 0, b = 0;

		if (isPedestal(fx, fy))
		{
			// Dark plastic with a soft vertical sheen
			const float sheen = expf(-sq((dx + 0.30f) * 4.0f));
			float shade = 14 + 26 * sheen;
			if (fy < _collarBottom)
			{
				// Front lip of the cup, lit by the plasma
				const float lip = 0.07f * _radius * sqrtf(fmaxf(0, 1 - sq(ax / 0.60f)));
				const float edge = expf(-sq((fy - _collarTop - lip) / 1.3f));
				r = shade + p.body.r * 0.45f * edge;
				g = shade + p.body.g * 0.45f * edge;
				b = shade * 1.3f + 3 + p.body.b * 0.45f * edge;
			}
			else
			{
				const float t = (fy - _collarBottom) / (_baseBottom - _collarBottom);
				const float seam = expf(-sq((fy - _collarBottom) / 0.8f));
				shade *= (1 - 0.6f * seam) * (1 - 0.45f * t);
				// The plasma light catches the top of the base
				const float top = expf(-sq((fy - _collarBottom - 1.5f) / 1.2f)) * (1 - seam);
				r = shade + p.body.r * 0.18f * top;
				g = shade + p.body.g * 0.18f * top;
				b = shade * 1.3f + 3 + p.body.b * 0.18f * top;
			}
			return rgb565(r, g, b);
		}

		if (d < 1)
		{
			// Faint gas and a haze along the inside of the glass
			const float inner = 1 - d * d;
			const float haze = expf(-sq((d - 1) * 8));
			r = 2 + 0.03f * p.body.r * inner + gr * 0.10f * haze;
			g = 1 + 0.03f * p.body.g * inner + gg * 0.10f * haze;
			b = 5 + 0.03f * p.body.b * inner + gb * 0.10f * haze;

			// The back of the cup, seen through the glass
			if (ax < 0.60f)
			{
				const float lip = 0.07f * _radius * sqrtf(1 - sq(ax / 0.60f));
				const float edge = expf(-sq((fy - (_collarTop - lip)) / 0.9f)) * 0.30f;
				r += gr * edge; g += gg * edge; b += gb * edge;
			}

			// The glass stem that holds the electrode
			if (dy > 0)
			{
				const float side = expf(-sq((fabsf(fx - _cx) - 0.05f * _radius) / 0.7f)) * smoothstep(0.10f, 0.30f, dy) * 0.22f;
				r += gr * side; g += gg * side; b += gb * side;
			}
		}

		// Rim of the glass and a soft halo outside it
		const float rim = expf(-sq((d - 1) * _radius));
		r += gr * 0.55f * rim; g += gg * 0.55f * rim; b += gb * 0.55f * rim;
		if (d >= 1)
		{
			const float halo = expf(-(d - 1) * _radius / 2.5f) * 0.07f;
			r += gr * halo; g += gg * halo; b += gb * halo;
		}

		// Reflections: a broken crescent on the upper left and a small window glint on the upper right
		const float crescent = expf(-sq((d - 0.93f) * 28)) * expf(-sq((dx + 0.55f) * 3.2f)) * smoothstep(-0.15f, -0.35f, dy);
		const float glint = expf(-sq((dx - 0.62f) * 14) - sq((dy + 0.58f) * 10));
		r += 60 * crescent + 110 * glint;
		g += 70 * crescent + 120 * glint;
		b += 90 * crescent + 135 * glint;

		// Light spilled on the table under the pedestal
		if (fy > _baseBottom)
		{
			const float spill = expf(-sq(dx / 0.75f) - sq((fy - _baseBottom) / (0.07f * _radius))) * 0.14f;
			r += p.body.r * spill; g += p.body.g * spill; b += p.body.b * spill;
		}
		return rgb565(r, g, b);
	}

	// ---------------------------------------------------------------- animation

	void Globe::update(uint32_t nowMs, const Input& input)
	{
		// Unsigned subtraction keeps working when millis() wraps around
		const uint32_t dt = _clockStarted ? nowMs - _lastMs : 0;
		_lastMs = nowMs;
		_clockStarted = true;
		_phaseMs = (uint32_t)((uint64_t(_phaseMs) + dt) % Config::CYCLE_MS);

		if (input.touching)
		{
			_touchAngle = input.touchAngle;
			_touchReach = clampf(input.touchReach, 0, 1);
		}
		const float ease = 1 - expf(-(float)dt / Config::TOUCH_EASE_MS);
		_touch += ((input.touching ? 1.0f : 0.0f) - _touch) * ease;

		_surge *= expf(-(float)dt / Config::SURGE_DECAY_MS);
		if (input.surge)
		{
			_surge = 1;
			_surges++;
		}
	}

	void Globe::render()
	{
		if (!_out) return;
		memset(_energy, 0, size_t(_size) * _size * sizeof(uint16_t));

		const int surgeGain = (int)(256 * (1 + 1.5f * _surge));
		const size_t cells = size_t(_hazeSize) * _hazeSize;
		for (size_t i = 0; i < cells; i++) _haze[i] = (uint16_t)((_ambient[i] * surgeGain) >> 8);

		const float phase = (float)_phaseMs / Config::CYCLE_MS;
		const int count = Config::FILAMENTS < MAX_FILAMENTS ? Config::FILAMENTS : MAX_FILAMENTS;
		for (int i = 0; i < count; i++) drawFilament(i, phase);

		// The electrode glows harder when the plasma is busy
		const float boost = 1 + 0.10f * loopNoise(901, phase * 40, 40) + 0.35f * _touch + 0.9f * _surge;
		const int gain = (int)(256 * boost);
		const int gs = 2 * _glowRadius + 1, origin = (int)_c - _glowRadius;
		for (int j = 0; j < gs; j++)
		{
			uint16_t* row = _energy + size_t(origin + j) * _size + origin;
			const uint16_t* glow = _electrodeGlow + j * gs;
			for (int i = 0; i < gs; i++)
			{
				const uint32_t v = row[i] + ((glow[i] * gain) >> 8);
				row[i] = (uint16_t)(v > 0xFFFF ? 0xFFFF : v);
			}
		}

		compose();
	}

	void Globe::drawFilament(int index, float phase)
	{
		const uint32_t seed = 1000u + uint32_t(index) * 97u;
		const int count = Config::FILAMENTS < MAX_FILAMENTS ? Config::FILAMENTS : MAX_FILAMENTS;

		// Where the filament meets the glass: spread around the globe, wandering, and one in three
		// slowly orbits it. Every term repeats exactly once per cycle.
		const int orbit = index % 3 == 0 ? ((hash(seed, 1, 1) & 1) ? 1 : -1) : 0;
		float theta = TAU_F * (index + 0.35f * hashSigned(seed, 2, 2)) / count + TAU_F * orbit * phase
			+ 0.50f * loopNoise(seed + 1, phase * 5, 5);

		// Depth: the globe is a sphere. Filaments that go towards the viewer (or away) end inside the
		// disc, look shorter and leave their contact spot on the front of the glass.
		float phi = 0.85f * loopNoise(seed + 2, phase * 4, 4);

		// Now and then a filament fades away and comes back somewhere else
		float life = smoothstep(-0.70f, -0.05f, loopNoise(seed + 3, phase * 6, 6));
		const float flicker = 0.82f + 0.18f * loopNoise(seed + 4, phase * 50, 50);

		// A finger on the glass pulls every filament towards it, in a tight fan
		if (_touch > 0.001f)
		{
			// Most join the bundle; one in four only leans towards it and keeps wandering
			const float pull = _touch * (index % 4 == 3 ? 0.25f : 0.82f + 0.18f * hash01(seed, 5, 5));
			theta += angleTo(theta, _touchAngle + 0.09f * hashSigned(seed, 6, 6)) * pull;
			phi = mix(phi, acosf(_touchReach), pull);
			life = mix(life, 1.0f, pull);
		}

		const float depth = 0.60f + 0.40f * (0.5f + 0.5f * sinf(phi));
		const float power = FILAMENT_POWER * life * flicker * depth * (1 + 0.3f * _touch + 0.8f * _surge);
		if (power < 6) return;

		const float ct = cosf(theta), st = sinf(theta);
		const float reach = (_radius - 2) * cosf(phi);
		const float sx = _c + _electrode * ct, sy = _c + _electrode * st;
		const float ex = _c + reach * ct, ey = _c + reach * st;
		const float len = reach - _electrode;
		if (len < 2)
		{
			stampBlob(ex, ey, (int)power);
			addHaze(ex, ey, (int)(power * 2));
			return;
		}

		// The path: a straight line from the electrode to the glass, bent by two kinds of noise.
		// Large slow bends, and a jagged detail that crackles and grows towards the glass.
		const float nx = -st, ny = ct;
		const int segments = len / 3 > 6 ? (int)(len / 3) : 6;
		const float sway = len * 0.13f * (1 - 0.6f * _touch);
		const float jag = len * 0.060f * (1 + 0.8f * _surge) * (1 - 0.4f * _touch);
		const float swayT = phase * SWAY, crackleT = phase * CRACKLE;
		const int forkAt = (int)(segments * 0.80f);
		const int twigAt = (int)(segments * (0.35f + 0.25f * hash01(seed, 7, 7)));
		const float twigLife = loopNoise(seed + 20, phase * 12, 12) + 0.6f * _surge;

		float px = sx, py = sy, forkX = ex, forkY = ey;
		for (int k = 1; k <= segments; k++)
		{
			const float s = (float)k / segments;
			const float offset = sway * sinf(PI_F * s) * pathNoise(seed + 10, s * 2.5f, swayT, SWAY)
				+ jag * (0.4f + s) * fminf(1, (1 - s) * 5) * pathNoise(seed + 11, k * 0.7f, crackleT, CRACKLE);
			const float x = sx + (ex - sx) * s + nx * offset, y = sy + (ey - sy) * s + ny * offset;
			const int p = (int)(power * (1 - 0.30f * s));
			line(px, py, x, y, p);
			addHaze(x, y, p * 2 / 3);
			if (k == forkAt) { forkX = x; forkY = y; }

			// A short side twig that comes and goes
			if (k == twigAt && twigLife > 0)
			{
				const float dir = theta + ((hash(seed, 8, 8) & 1) ? 0.65f : -0.65f);
				const float tl = len * (0.10f + 0.10f * fminf(1, twigLife));
				const int tp = (int)(power * 0.35f * fminf(1, twigLife));
				float tx = x, ty = y;
				for (int m = 1; m <= 4; m++)
				{
					const float bend = 0.35f * pathNoise(seed + 21, m * 0.8f, crackleT, CRACKLE);
					const float qx = x + cosf(dir + bend) * tl * m / 4, qy = y + sinf(dir + bend) * tl * m / 4;
					line(tx, ty, qx, qy, tp);
					tx = qx; ty = qy;
				}
			}
			px = x; py = y;
		}

		// Where it touches the glass: a bright spot...
		stampBlob(ex, ey, (int)(power * 0.55f));
		addHaze(ex, ey, (int)(power * 1.6f));

		// ...and the tip splits into fine fingers that spread over the glass
		const int fingers = 3 + (int)(hash(seed, 9, 9) % 2) + (int)(_surge * 2.5f);
		const float fan = (0.42f + 0.30f * _surge) * (1 - 0.5f * _touch);
		for (int j = 0; j < fingers; j++)
		{
			const float spread = ((j + 0.5f) / fingers - 0.5f) * fan + 0.08f * pathNoise(seed + 30 + j, 0.5f, swayT, SWAY);
			const float fx = _c + reach * cosf(theta + spread), fy = _c + reach * sinf(theta + spread);
			const float dxf = fx - forkX, dyf = fy - forkY;
			const float flen = sqrtf(dxf * dxf + dyf * dyf);
			if (flen < 1) continue;
			const float fnx = -dyf / flen, fny = dxf / flen;
			const int fp = (int)(power * 0.40f);
			float ax = forkX, ay = forkY;
			for (int m = 1; m <= 4; m++)
			{
				const float s = m / 4.0f;
				const float o = flen * 0.14f * sinf(PI_F * s) * pathNoise(seed + 40 + j, m * 0.9f, crackleT, CRACKLE);
				const float bx = forkX + dxf * s + fnx * o, by = forkY + dyf * s + fny * o;
				line(ax, ay, bx, by, fp);
				ax = bx; ay = by;
			}
			stampBlob(fx, fy, (int)(power * 0.16f));
			addHaze(fx, fy, (int)(power * 0.5f));
		}
	}

	// ---------------------------------------------------------------- drawing primitives

	void Globe::stampThin(float x, float y, int power)
	{
		const int ix = (int)floorf(x), iy = (int)floorf(y);
		const uint8_t(&k)[THIN][THIN] = _thin[(int)((y - iy) * SUB)][(int)((x - ix) * SUB)];
		for (int ky = 0; ky < THIN; ky++)
		{
			const int py = iy - THIN / 2 + ky;
			if (py < 0 || py >= _size) continue;
			uint16_t* row = _energy + size_t(py) * _size;
			for (int kx = 0; kx < THIN; kx++)
			{
				const int px = ix - THIN / 2 + kx;
				if (px < 0 || px >= _size) continue;
				const uint32_t v = row[px] + ((k[ky][kx] * power) >> 8);
				row[px] = (uint16_t)(v > 0xFFFF ? 0xFFFF : v);
			}
		}
	}

	void Globe::stampBlob(float x, float y, int power)
	{
		const int ix = (int)floorf(x), iy = (int)floorf(y);
		const uint8_t(&k)[BLOB][BLOB] = _blob[(int)((y - iy) * SUB)][(int)((x - ix) * SUB)];
		for (int ky = 0; ky < BLOB; ky++)
		{
			const int py = iy - BLOB / 2 + ky;
			if (py < 0 || py >= _size) continue;
			uint16_t* row = _energy + size_t(py) * _size;
			for (int kx = 0; kx < BLOB; kx++)
			{
				const int px = ix - BLOB / 2 + kx;
				if (px < 0 || px >= _size) continue;
				const uint32_t v = row[px] + ((k[ky][kx] * power) >> 8);
				row[px] = (uint16_t)(v > 0xFFFF ? 0xFFFF : v);
			}
		}
	}

	void Globe::line(float x0, float y0, float x1, float y1, int power)
	{
		const float dx = x1 - x0, dy = y1 - y0;
		const float longest = fmaxf(fabsf(dx), fabsf(dy));
		const int steps = longest > 1 ? (int)ceilf(longest) : 1;
		// One dot per pixel step, scaled by the real step length: diagonals are not dimmer
		const int p = (int)(power * sqrtf(dx * dx + dy * dy) / steps);
		for (int i = 1; i <= steps; i++)
		{
			const float t = (float)i / steps;
			stampThin(x0 + dx * t, y0 + dy * t, p);
		}
	}

	void Globe::addHaze(float x, float y, int amount)
	{
		const float gx = fmaxf(0, (x - 1.5f) / 4), gy = fmaxf(0, (y - 1.5f) / 4);
		const int ix = (int)gx, iy = (int)gy;
		if (ix >= _hazeSize - 1 || iy >= _hazeSize - 1 || amount <= 0) return;
		const int fx = (int)((gx - ix) * 256), fy = (int)((gy - iy) * 256);
		uint16_t* cell = _haze + iy * _hazeSize + ix;
		const int w[4] = { (256 - fx) * (256 - fy), fx * (256 - fy), (256 - fx) * fy, fx * fy };
		uint16_t* target[4] = { cell, cell + 1, cell + _hazeSize, cell + _hazeSize + 1 };
		for (int i = 0; i < 4; i++)
		{
			const uint32_t v = *target[i] + (uint32_t)(((int64_t)amount * w[i]) >> 16);
			*target[i] = (uint16_t)(v > 0xFFFF ? 0xFFFF : v);
		}
	}

	void Globe::compose()
	{
		const int hs = _hazeSize;
		for (int y = 0; y < _size; y++)
		{
			const int left = _spanLeft[y], right = _spanRight[y];
			if (right < left) continue;
			const uint16_t* hazeA = _haze + _hazeIndex[y] * hs;
			const uint16_t* hazeB = hazeA + hs;
			const uint32_t wy = _hazeWeight[y];
			const size_t rowStart = size_t(y) * _size;
			for (int x = left; x <= right; x++)
			{
				const int hx = _hazeIndex[x];
				const uint32_t wx = _hazeWeight[x];
				const uint32_t top = (hazeA[hx] * (256 - wx) + hazeA[hx + 1] * wx) >> 8;
				const uint32_t bottom = (hazeB[hx] * (256 - wx) + hazeB[hx + 1] * wx) >> 8;
				const uint32_t haze = (top * (256 - wy) + bottom * wy) >> 8;
				const size_t p = rowStart + x;
				uint32_t level = (_energy[p] + haze) >> ENERGY_SHIFT;
				if (level >= LEVELS) level = LEVELS - 1;
				_out[p] = addSaturate(_background[p], _lut[_band[p]][level]);
			}
		}

		// The electrode is solid: drawn over the light
		const int ss = 2 * _sphereRadius + 1, origin = (int)_c - _sphereRadius;
		for (int j = 0; j < ss; j++)
			for (int i = 0; i < ss; i++)
			{
				const uint8_t a = _electrodeAlpha[j * ss + i];
				if (!a) continue;
				uint16_t& o = _out[size_t(origin + j) * _size + origin + i];
				o = a == 255 ? _electrodeColor[j * ss + i] : blend565(o, _electrodeColor[j * ss + i], a);
			}
	}
}
