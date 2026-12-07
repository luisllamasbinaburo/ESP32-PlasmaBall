// PC simulator for the PlasmaBall sketch.
//
// Compiles the real sketch (PlasmaBall.ino + PlasmaGlobe.cpp) against fake Arduino / M5Unified
// headers, plays a short script with the buttons and the accelerometer, and records the screen
// inside a drawn M5StickC Plus body:
//   demo.gif          the animation shown at the top of the README
//   palettes.png      the four palettes
//   interaction.png   touching the glass and a shake surge
//
// Usage: plasma_sim <output folder>

#include "Arduino.h"
#include "M5Unified.h"
#include "../../PlasmaBall/PlasmaBall.ino"

#include "GifWriter.h"
#include <chrono>
#include <string>
#include <unordered_map>
#include <vector>

// ---------------------------------------------------------------- device frame

static constexpr int SCREEN_W = SimDisplay::PANEL_W, SCREEN_H = SimDisplay::PANEL_H;
static constexpr int PAD_X = 14, PAD_TOP = 20, PAD_BOTTOM = 62, BEZEL = 5;
static constexpr int IMG_W = SCREEN_W + 2 * PAD_X, IMG_H = SCREEN_H + PAD_TOP + PAD_BOTTOM;
static constexpr int SCALE = 2;

static constexpr uint32_t TRANSPARENT_KEY = 0x01000000;   // not a real RGB888 colour
static constexpr uint32_t BODY = 0xFF6A13, BODY_EDGE = 0xC4500C, BEZEL_COLOR = 0x0A0A0C, BUTTON = 0x2A2A30;

using Image = std::vector<uint32_t>;

static bool InRoundRect(int x, int y, int x0, int y0, int w, int h, int r)
{
	if (x < x0 || y < y0 || x >= x0 + w || y >= y0 + h) return false;
	const int cx = x < x0 + r ? x0 + r : (x >= x0 + w - r ? x0 + w - r - 1 : x);
	const int cy = y < y0 + r ? y0 + r : (y >= y0 + h - r ? y0 + h - r - 1 : y);
	return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}

static uint32_t Rgb888(uint16_t c)
{
	const uint32_t r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
	return (r << 16) | (g << 8) | b;
}

// Screen contents drawn inside a stick-shaped body (no logos, just the shape)
static Image ComposeFrame()
{
	static Image body;
	if (body.empty())
	{
		body.assign(IMG_W * IMG_H, TRANSPARENT_KEY);
		const int buttonW = 46, buttonH = 18;
		const int buttonX = (IMG_W - buttonW) / 2, buttonY = PAD_TOP + SCREEN_H + BEZEL + 18;
		for (int y = 0; y < IMG_H; y++)
			for (int x = 0; x < IMG_W; x++)
			{
				uint32_t c = TRANSPARENT_KEY;
				if (InRoundRect(x, y, 0, 0, IMG_W, IMG_H, 18)) c = BODY_EDGE;
				if (InRoundRect(x, y, 2, 2, IMG_W - 4, IMG_H - 4, 16)) c = BODY;
				if (InRoundRect(x, y, PAD_X - BEZEL, PAD_TOP - BEZEL, SCREEN_W + 2 * BEZEL, SCREEN_H + 2 * BEZEL, 4)) c = BEZEL_COLOR;
				if (InRoundRect(x, y, buttonX, buttonY, buttonW, buttonH, 6)) c = BUTTON;
				body[y * IMG_W + x] = c;
			}
	}
	Image img = body;
	for (int y = 0; y < SCREEN_H; y++)
		for (int x = 0; x < SCREEN_W; x++)
			img[(y + PAD_TOP) * IMG_W + x + PAD_X] = Rgb888(M5.Display.readPixel(x, y));
	return img;
}

// Several frames side by side, with a transparent gap
static Image SideBySide(const std::vector<Image>& frames, int gap, int& w)
{
	const int n = (int)frames.size();
	w = n * IMG_W + (n - 1) * gap;
	Image img(size_t(w) * IMG_H, TRANSPARENT_KEY);
	for (int i = 0; i < n; i++)
		for (int y = 0; y < IMG_H; y++)
			for (int x = 0; x < IMG_W; x++)
				img[size_t(y) * w + i * (IMG_W + gap) + x] = frames[i][y * IMG_W + x];
	return img;
}

// ---------------------------------------------------------------- PNG (stored deflate, no zlib needed)

static uint32_t Crc32(const uint8_t* data, size_t len, uint32_t crc = 0)
{
	crc = ~crc;
	for (size_t i = 0; i < len; i++)
	{
		crc ^= data[i];
		for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
	}
	return ~crc;
}

static void WritePng(const std::string& path, const Image& img, int imgW, int imgH)
{
	const int w = imgW * SCALE, h = imgH * SCALE;
	std::vector<uint8_t> raw;
	for (int y = 0; y < h; y++)
	{
		raw.push_back(0);   // filter: none
		for (int x = 0; x < w; x++)
		{
			const uint32_t c = img[size_t(y / SCALE) * imgW + x / SCALE];
			const bool clear = c == TRANSPARENT_KEY;
			raw.push_back(clear ? 0 : (c >> 16) & 255);
			raw.push_back(clear ? 0 : (c >> 8) & 255);
			raw.push_back(clear ? 0 : c & 255);
			raw.push_back(clear ? 0 : 255);
		}
	}

	std::vector<uint8_t> z = { 0x78, 0x01 };
	for (size_t pos = 0; pos < raw.size(); pos += 65535)
	{
		const size_t n = std::min<size_t>(65535, raw.size() - pos);
		z.push_back(pos + n == raw.size() ? 1 : 0);
		z.push_back(uint8_t(n & 255)); z.push_back(uint8_t(n >> 8));
		z.push_back(uint8_t(~n & 255)); z.push_back(uint8_t((~n >> 8) & 255));
		z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
	}
	uint32_t a = 1, b = 0;
	for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
	const uint32_t adler = (b << 16) | a;
	for (int i = 3; i >= 0; i--) z.push_back((adler >> (i * 8)) & 255);

	FILE* f = fopen(path.c_str(), "wb");
	if (!f) { printf("Cannot write %s\n", path.c_str()); return; }
	auto be32 = [&](uint32_t v) { uint8_t t[4] = { uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v) }; fwrite(t, 1, 4, f); };
	auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
		be32((uint32_t)data.size());
		std::vector<uint8_t> td(type, type + 4);
		td.insert(td.end(), data.begin(), data.end());
		fwrite(td.data(), 1, td.size(), f);
		be32(Crc32(td.data(), td.size()));
	};
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	const std::vector<uint8_t> ihdr = { uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w),
		uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, 6, 0, 0, 0 };
	chunk("IHDR", ihdr);
	chunk("IDAT", z);
	chunk("IEND", {});
	fclose(f);
	printf("Wrote %s\n", path.c_str());
}

// ---------------------------------------------------------------- GIF (median cut to 255 colours)

static int Channel(uint32_t c, int k) { return (c >> (16 - 8 * k)) & 255; }

// One shared palette for the whole animation, so colours do not shimmer between frames
static std::vector<uint32_t> MedianCut(const std::unordered_map<uint32_t, uint32_t>& histogram, size_t colours)
{
	struct Entry { uint32_t c; uint32_t n; };
	struct Box { size_t begin, end; };
	std::vector<Entry> e;
	for (auto& kv : histogram) e.push_back({ kv.first, kv.second });
	std::vector<Box> boxes = { { 0, e.size() } };

	while (boxes.size() < colours)
	{
		// Split the box with the widest colour range, weighted a little by how many pixels it holds
		int best = -1, bestChannel = 0;
		double bestScore = 0;
		for (size_t i = 0; i < boxes.size(); i++)
		{
			if (boxes[i].end - boxes[i].begin < 2) continue;
			int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 };
			double weight = 0;
			for (size_t j = boxes[i].begin; j < boxes[i].end; j++)
			{
				for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], Channel(e[j].c, k)); hi[k] = std::max(hi[k], Channel(e[j].c, k)); }
				weight += e[j].n;
			}
			int channel = 0;
			for (int k = 1; k < 3; k++) if (hi[k] - lo[k] > hi[channel] - lo[channel]) channel = k;
			const double score = (hi[channel] - lo[channel]) * std::sqrt(weight);
			if (score > bestScore) { bestScore = score; best = (int)i; bestChannel = channel; }
		}
		if (best < 0) break;

		const Box box = boxes[best];
		std::sort(e.begin() + box.begin, e.begin() + box.end, [&](const Entry& x, const Entry& y) { return Channel(x.c, bestChannel) < Channel(y.c, bestChannel); });
		double total = 0, run = 0;
		for (size_t j = box.begin; j < box.end; j++) total += e[j].n;
		size_t split = box.begin + 1;
		for (size_t j = box.begin; j < box.end - 1; j++)
		{
			run += e[j].n;
			split = j + 1;
			if (run >= total / 2) break;
		}
		boxes[best] = { box.begin, split };
		boxes.push_back({ split, box.end });
	}

	std::vector<uint32_t> palette;
	for (const Box& box : boxes)
	{
		double sum[3] = { 0, 0, 0 }, n = 0;
		for (size_t j = box.begin; j < box.end; j++)
		{
			for (int k = 0; k < 3; k++) sum[k] += double(Channel(e[j].c, k)) * e[j].n;
			n += e[j].n;
		}
		palette.push_back((uint32_t(sum[0] / n + 0.5) << 16) | (uint32_t(sum[1] / n + 0.5) << 8) | uint32_t(sum[2] / n + 0.5));
	}
	return palette;
}

// delays: hundredths of a second for each frame
static void WriteGif(const std::string& path, const std::vector<Image>& frames, const std::vector<int>& delays)
{
	std::unordered_map<uint32_t, uint32_t> histogram;
	for (auto& f : frames)
		for (uint32_t c : f)
			if (c != TRANSPARENT_KEY) histogram[c]++;
	std::vector<uint32_t> palette = { 0 };   // index 0: transparent
	for (uint32_t c : MedianCut(histogram, 255)) palette.push_back(c);

	std::unordered_map<uint32_t, uint8_t> index = { { TRANSPARENT_KEY, 0 } };
	for (auto& kv : histogram)
	{
		int best = 1, bestD = 1 << 30;
		for (int i = 1; i < (int)palette.size(); i++)
		{
			int d = 0;
			for (int k = 0; k < 3; k++) { const int v = Channel(kv.first, k) - Channel(palette[i], k); d += v * v; }
			if (d < bestD) { bestD = d; best = i; }
		}
		index[kv.first] = (uint8_t)best;
	}

	GifWriter gif;
	if (!gif.Open(path.c_str(), IMG_W, IMG_H, SCALE, palette)) { printf("Cannot write %s\n", path.c_str()); return; }
	gif.SetTransparent(0);
	std::vector<uint8_t> idx(IMG_W * IMG_H);
	for (size_t f = 0; f < frames.size(); f++)
	{
		for (size_t i = 0; i < frames[f].size(); i++) idx[i] = index[frames[f][i]];
		gif.AddFrame(idx, delays[f]);
	}
	gif.Close();
	printf("Wrote %s (%zu frames, %zu source colours)\n", path.c_str(), frames.size(), histogram.size());
}

// ---------------------------------------------------------------- script

struct Pose
{
	bool a = false;          // button A down
	bool b = false;          // button B down
	float tiltDeg = 0;       // rotation of the device in the plane of the screen
	bool shake = false;      // an acceleration spike
};

// Runs one loop() of the sketch: it waits Config::FRAME_MS of simulated time itself
static void Step(const Pose& pose)
{
	M5.BtnA.pending = pose.a;
	M5.BtnB.pending = pose.b;
	const float r = pose.tiltDeg * (float)DEG_TO_RAD, g = pose.shake ? 2.4f : 1.0f;
	M5.Imu.ax = sinf(r) * g;
	M5.Imu.ay = -cosf(r) * g;
	M5.Imu.az = 0;
	loop();
}

static void StartSim()
{
	g_simMillis = 0;
	globe.setPalette(0);
	M5.BtnA = SimButton();
	M5.BtnB = SimButton();
	lastShakeMs = 0;
	setup();
}

// The GIF keeps one loop() out of two (15 fps, to stay small). Delays in hundredths of a
// second: 7, 7, 6... keeps the speed exact (3 x 66.7 ms = 20 hundredths).
static int DelayCs(size_t frame) { return frame % 3 == 2 ? 6 : 7; }

// Pixels that differ between the free-running animation at two times
static size_t Difference(uint32_t t0, uint32_t t1)
{
	plasma::Globe a, b;
	if (!a.begin(SCREEN_W, SCREEN_H) || !b.begin(SCREEN_W, SCREEN_H)) return SIZE_MAX;
	const plasma::Input idle;
	a.update(0, idle); a.update(t0, idle); a.render();
	b.update(0, idle); b.update(t1, idle); b.render();
	size_t n = 0;
	for (int i = 0; i < a.boxSize() * a.boxSize(); i++) n += a.frame()[i] != b.frame()[i];
	return n;
}

int main(int argc, char** argv)
{
	std::string out = argc > 1 ? argv[1] : ".";
	if (!out.empty() && out.back() != '/' && out.back() != '\\') out += '/';

	// The animation repeats every Config::CYCLE_MS: going from the end of a cycle to the start of the
	// next one must look like any other frame step, so a recording of one cycle loops without a seam
	printf("Loop seam: %zu pixels change across the seam, %zu in a normal frame step\n",
		Difference(Config::CYCLE_MS - Config::FRAME_MS, 0), Difference(0, Config::FRAME_MS));

	// Demo: idle, touch the glass and tilt, release, shake, change palettes
	StartSim();
	std::vector<Image> frames;
	std::vector<int> delays;
	const auto start = std::chrono::steady_clock::now();
	size_t steps = 0;
	auto record = [&](const Pose& pose) {
		Step(pose);
		if (steps++ % 2) return;
		delays.push_back(DelayCs(frames.size()));
		frames.push_back(ComposeFrame());
	};
	for (int f = 0; f < 66; f++) record({});
	for (int f = 0; f < 96; f++)
	{
		Pose p;
		p.b = true;
		p.tiltDeg = f < 12 ? 0 : 30 * sinf((f - 12) * 2 * (float)PI / 84);
		record(p);
	}
	for (int f = 0; f < 24; f++) record({});
	for (int f = 0; f < 42; f++) { Pose p; p.shake = f == 0; record(p); }
	for (int palette = 1; palette < plasma::PALETTE_COUNT; palette++)
		for (int f = 0; f < 42; f++) { Pose p; p.a = f == 0; record(p); }
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	printf("Demo: %zu loops, %.1f ms per loop on this PC (sketch + recording)\n", steps, 1000 * seconds / steps);
	WriteGif(out + "demo.gif", frames, delays);

	// The four palettes, each with its name still on screen
	StartSim();
	std::vector<Image> shots;
	for (int palette = 0; palette < plasma::PALETTE_COUNT; palette++)
	{
		for (int f = 0; f < 28; f++) { Pose p; p.a = palette > 0 && f == 0; Step(p); }
		shots.push_back(ComposeFrame());
	}
	int w;
	Image img = SideBySide(shots, 16, w);
	WritePng(out + "palettes.png", img, w, IMG_H);

	// Touching the glass (with a little tilt) and a shake surge
	StartSim();
	shots.clear();
	for (int f = 0; f < 50; f++) Step({});
	for (int f = 0; f < 30; f++) { Pose p; p.b = true; p.tiltDeg = f * 0.6f; Step(p); }
	shots.push_back(ComposeFrame());
	for (int f = 0; f < 40; f++) Step({});
	for (int f = 0; f < 4; f++) { Pose p; p.shake = f == 0; Step(p); }
	shots.push_back(ComposeFrame());
	img = SideBySide(shots, 16, w);
	WritePng(out + "interaction.png", img, w, IMG_H);
	return 0;
}
