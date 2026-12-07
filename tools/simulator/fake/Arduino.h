// Minimal Arduino API for the PC simulator: simulated time and a seeded RNG,
// so every run produces exactly the same frames.
#pragma once

#define _USE_MATH_DEFINES
#include <cmath>
#include <math.h>
#include <cstdint>
#include <cstdio>
#include <random>

#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif
#define TWO_PI 6.283185307179586476925286766559
#define DEG_TO_RAD 0.017453292519943295769236907684886

inline uint32_t g_simMillis = 0;
inline std::mt19937 g_simRng(1234);

inline void SimAdvance(uint32_t ms) { g_simMillis += ms; }
inline uint32_t millis() { return g_simMillis; }
inline uint32_t micros() { return g_simMillis * 1000; }
inline void delay(uint32_t ms) { SimAdvance(ms); }

inline uint32_t esp_random() { return 1234; }
inline void randomSeed(uint32_t seed) { g_simRng.seed(seed); }
inline long random(long max) { return max <= 0 ? 0 : (long)(g_simRng() % (uint32_t)max); }
inline long random(long min, long max) { return min + random(max - min); }
