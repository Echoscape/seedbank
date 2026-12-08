// sb_gen.h - Seedbank's idea generator: seeds + genre -> harmony, 5 parts (patch + pattern), kit, FX.
//
// SPDX-License-Identifier: MIT
//
// Everything is deterministic from the seeds, so a saved idea is just its seeds (see Seeds).
// Patterns are stored chord-relative ("chord tone 2, one octave up", "the root", "the whole
// chord"), so they follow the chord progression and the pad transpose while they play.
// Runs on the worker thread (allocates); the audio thread only reads a finished Idea.

#ifndef SB_GEN_H
#define SB_GEN_H

#include "sb_dsp.h"
#include "sb_params.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace sb {

constexpr int kTPB = 24;           // ticks per beat (1/16 = 6, 1/32 = 3, 1/16T = 4)
constexpr int kBar = kTPB * 4;

// ---------------------------------------------------------------------- seeded random
struct Rand
{
    uint64_t s;
    explicit Rand(uint32_t seed) : s(0x9E3779B97F4A7C15ull ^ ((uint64_t)seed * 0xD1B54A32D192ED03ull)) { next(); next(); }
    uint32_t next() { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return (uint32_t)((s * 0x2545F4914F6CDD1Dull) >> 32); }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    float range(float a, float b) { return a + (b - a) * uni(); }
    int irange(int a, int b) { return a + (int)(next() % (uint32_t)(b - a + 1)); }   // inclusive
    bool chance(float p) { return uni() < p; }
    template <size_t N> int pick(const float (&w)[N]) { float t = 0; for (float x : w) t += x; if (t <= 0) return 0; float r = uni() * t; for (size_t i = 0; i < N; ++i) { r -= w[i]; if (r <= 0) return (int)i; } return (int)N - 1; }
};
inline uint32_t mix32(uint32_t a, uint32_t b) { uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2)); h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16; return h; }

// ---------------------------------------------------------------------- idea data
enum Kind : uint8_t { kTone = 0, kDeg, kRoot, kAll, kDrum };
struct Ev { int tick, len; uint8_t kind; int8_t a, oct; uint8_t vel, flags; float prio; };   // flags: 1 slide, 2 accent
struct Chord { int degree = 0, tick = 0, len = kBar; int rootMidi = 60; int iv[5] = { 0, 4, 7, 11, 14 }; int nTones = 3; int voiced[5] = { 60, 64, 67, 0, 0 }; int nVoiced = 3; };
struct Part
{
    bool on = true; Patch patch; std::vector<Ev> ev; int loop = kBar; int pattern = 0; std::string patName = "-";
    int baseOct = 5; float strumMs = 0;
};
struct FxSet { float delayMix = 0.3f, delayFb = 0.4f, reverbMix = 0.3f, reverbSize = 0.6f, chorus = 0.2f, crush = 0, pump = 0, wobble = 0, drive = 0.15f, lofi = 0, swing = 0; int delayTime = 2; float echo[kParts] = { 0 }, space[kParts] = { 0 }; };
struct Idea
{
    int genre = 1; int root = 9; int scale = 1; int sc[7] = { 0, 2, 3, 5, 7, 8, 10 };
    Chord chords[8]; int nChords = 4; int hlen = 4 * kBar;
    Part part[kParts]; DrumKit kit; float kitGain = 1.0f; FxSet fx; int visual = 1; std::string name, chordText, keyText;
};
struct Seeds
{
    uint32_t roll = 1, harm = 1, fx = 1, snd[kParts] = { 1, 2, 3, 4, 5 }, pat[kParts] = { 1, 2, 3, 4, 5 };
    int genre = 1;        // actual genre used (never 0 = Any)
    bool edited = false;  // locks / mutations make it more than one seed
};

inline const char* scaleName(int s) { static const char* n[] = { "Major", "Minor", "Dorian", "Mixolydian", "Lydian", "Phrygian", "Harm Minor" }; return n[s < 0 ? 0 : (s > 6 ? 6 : s)]; }
inline const int* scaleSteps(int s)
{
    static const int t[7][7] = { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 3, 5, 7, 9, 10 }, { 0, 2, 4, 5, 7, 9, 10 },
                                 { 0, 2, 4, 6, 7, 9, 11 }, { 0, 1, 3, 5, 7, 8, 10 }, { 0, 2, 3, 5, 7, 8, 11 } };
    return t[s < 0 ? 0 : (s > 6 ? 6 : s)];
}
inline const char* pcName(int pc) { static const char* n[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }; return n[((pc % 12) + 12) % 12]; }

// ---------------------------------------------------------------------- genre profiles
// Weights: engines {Analog, FM, Acid, Noise, Vox, Pluck, SuperSaw, Additive, Chip, 808}
struct Genre
{
    float scales[7];
    std::vector<std::vector<int>> prog;        // scale-degree progressions
    float ext7, ext9;                          // chance of 7ths / 9ths
    float barsPerChord[3];                     // 1/2, 1, 2 bars
    float eLead[10], eChord[10], eBass[10], eTex[10];
    float pLead[5];                            // arp, melody, chip arp, delayed plucks, off
    float pChord[6];                           // pad, stabs, offbeat, chops, strum, off
    float pBass[7];                            // roots, octave, 808, acid, funk, pulse, off
    float pTex[6];                             // echo plucks, sparkle, vox chops, drone, counter, off
    float arpRate[4];                          // 1/16, 1/16T, 1/32, 1/8
    int drums;                                 // drum style (= genre index)
    float delay[2], reverb[2], chorus[2], crush[2], pump[2], wobble[2], drive[2], lofi[2], swing[2];
    float bright;                              // 0 dark .. 1 bright
    std::vector<const char*> adj, noun;
};

inline const Genre& genre(int g)
{
    static std::vector<Genre> G;
    if (G.empty())
    {
        G.resize(kNumGenres);
        // 1 Hyperpop
        G[1] = { { 3, 2, 0, 1, 1, 0, 0 }, { { 0, 4, 5, 3 }, { 3, 4, 5, 0 }, { 5, 3, 0, 4 }, { 0, 5, 3, 4 } }, 0.3f, 0.15f, { 0.2f, 1, 0.3f },
                 { 1, 1, 0, 0, 2, 1, 4, 0, 3, 0 }, { 1, 1, 0, 0, 1, 2, 5, 0, 1, 0 }, { 2, 1, 0, 0, 0, 0, 2, 0, 0, 3 }, { 0, 1, 0, 1, 4, 2, 1, 1, 3, 0 },
                 { 4, 1, 3, 1, 0.2f }, { 1, 3, 1, 4, 1, 0.1f }, { 2, 1, 3, 0, 0, 1, 0.3f }, { 1, 2, 4, 0, 1, 0.5f }, { 3, 1, 2, 0.5f }, 1,
                 { 0.15f, 0.4f }, { 0.15f, 0.4f }, { 0.1f, 0.5f }, { 0.1f, 0.6f }, { 0.2f, 0.6f }, { 0, 0.1f }, { 0.2f, 0.6f }, { 0, 0.15f }, { 0, 0.1f }, 0.85f,
                 { "GLITTER", "SUGAR", "CYBER", "BUBBLEGUM", "DIGITAL", "NEON", "HEART" }, { "CRUSH", "RUSH", "ANGEL", "PIXEL", "STAR", "BOOST", "KISS" } };
        // 2 Botanica
        G[2] = { { 3, 1, 1, 1, 3, 0, 0 }, { { 0, 3, 5, 4 }, { 0, 2, 3, 0 }, { 3, 0, 4, 5 }, { 0, 1, 3, 0 } }, 0.5f, 0.35f, { 0, 1, 1 },
                 { 1, 3, 0, 0, 0, 4, 0, 3, 0, 0 }, { 1, 3, 0, 0, 0, 3, 1, 3, 0, 0 }, { 3, 2, 0, 0, 0, 1, 0, 1, 0, 0 }, { 0, 2, 0, 2, 1, 3, 0, 3, 0, 0 },
                 { 3, 3, 0.2f, 3, 0.5f }, { 3, 0.5f, 0.5f, 0, 3, 0.5f }, { 4, 1, 0, 0, 0.5f, 0, 1 }, { 3, 4, 0.5f, 2, 1, 0.3f }, { 2, 2, 0.3f, 3 }, 2,
                 { 0.3f, 0.6f }, { 0.4f, 0.7f }, { 0.1f, 0.4f }, { 0, 0 }, { 0, 0.1f }, { 0, 0.2f }, { 0, 0.15f }, { 0, 0.2f }, { 0, 0.15f }, 0.55f,
                 { "MOSS", "FERN", "DEW", "SOFT", "LILY", "WILD", "SPORE" }, { "GARDEN", "BLOOM", "ROOT", "CANOPY", "PETAL", "SPRING", "GROVE" } };
        // 3 RnB
        G[3] = { { 2, 3, 2, 1, 0.5f, 0, 0 }, { { 1, 4, 0, 5 }, { 0, 5, 1, 4 }, { 3, 2, 1, 0 }, { 0, 3, 1, 4 } }, 0.85f, 0.5f, { 0, 1, 0.6f },
                 { 2, 3, 0, 0, 0.5f, 1, 0, 1, 0, 0 }, { 1, 5, 0, 0, 0, 0.5f, 0.5f, 2, 0, 0 }, { 3, 1, 0, 0, 0, 0, 0, 0, 0, 2 }, { 1, 2, 0, 1, 1, 2, 0, 1, 0, 0 },
                 { 1, 3, 0, 2, 1 }, { 3, 2, 0.5f, 0, 1, 0.3f }, { 1, 0, 1, 0, 4, 0, 0.3f }, { 2, 1, 0.5f, 1, 2, 0.5f }, { 3, 2, 0.5f, 1 }, 3,
                 { 0.15f, 0.35f }, { 0.25f, 0.45f }, { 0.2f, 0.5f }, { 0, 0 }, { 0, 0.1f }, { 0, 0.15f }, { 0.05f, 0.25f }, { 0, 0.15f }, { 0.25f, 0.55f }, 0.45f,
                 { "VELVET", "LATE", "SILK", "SLOW", "HONEY", "MIDNIGHT", "CANDLE" }, { "CALL", "FEELING", "TOUCH", "DRIVE", "LOVE", "NIGHTS", "GLOW" } };
        // 4 Nu Disco
        G[4] = { { 2, 3, 3, 2, 0.5f, 0, 0 }, { { 0, 5, 3, 4 }, { 1, 4, 0, 0 }, { 0, 3, 0, 4 }, { 0, 6, 5, 6 } }, 0.6f, 0.2f, { 0.3f, 1, 0.5f },
                 { 3, 2, 0, 0, 0, 1, 1, 1, 0, 0 }, { 3, 2, 0, 0, 0, 1, 1, 2, 0, 0 }, { 3, 2, 1, 0, 0, 0, 0, 0, 0, 0 }, { 1, 1, 0, 1, 1, 2, 0, 1, 0.5f, 0 },
                 { 3, 2, 0.5f, 1, 1 }, { 1, 3, 4, 1, 1, 0.2f }, { 0.5f, 5, 0, 0.5f, 2, 1, 0.1f }, { 2, 2, 1, 0.5f, 2, 0.5f }, { 4, 0.5f, 0.5f, 2 }, 4,
                 { 0.15f, 0.35f }, { 0.2f, 0.4f }, { 0.3f, 0.6f }, { 0, 0 }, { 0.2f, 0.5f }, { 0, 0.05f }, { 0.1f, 0.3f }, { 0, 0.1f }, { 0, 0.1f }, 0.7f,
                 { "MIRROR", "ROLLER", "GOLDEN", "SUNSET", "VELOUR", "DISCO", "STUDIO" }, { "BALL", "RINK", "FEVER", "BOOGIE", "LIGHTS", "GROOVE", "PALACE" } };
        // 5 Future Bass
        G[5] = { { 4, 2, 0, 1, 1, 0, 0 }, { { 3, 4, 2, 5 }, { 3, 4, 5, 0 }, { 5, 3, 0, 4 }, { 0, 4, 5, 3 } }, 0.7f, 0.35f, { 0.2f, 1, 0.4f },
                 { 1, 1, 0, 0, 2, 2, 4, 0, 1, 0 }, { 1, 1, 0, 0, 1, 1, 6, 1, 0, 0 }, { 2, 1, 0, 0, 0, 0, 2, 0, 0, 2 }, { 0, 1, 0, 1, 4, 2, 1, 1, 1, 0 },
                 { 3, 2, 1, 2, 0.5f }, { 1, 2, 0.5f, 5, 1, 0.1f }, { 3, 1, 2, 0, 0, 0, 0.3f }, { 1, 2, 4, 1, 1, 0.5f }, { 3, 2, 1, 0.5f }, 5,
                 { 0.15f, 0.4f }, { 0.25f, 0.5f }, { 0.2f, 0.5f }, { 0, 0.1f }, { 0.4f, 0.8f }, { 0, 0.05f }, { 0.1f, 0.35f }, { 0, 0.1f }, { 0, 0.15f }, 0.8f,
                 { "SKY", "LUCID", "PASTEL", "COLOR", "ORBIT", "SHINE", "HALO" }, { "WAVES", "DREAMS", "FLIGHT", "HORIZON", "SPARK", "LIFT", "ECHO" } };
        // 6 Trap
        G[6] = { { 0.5f, 4, 0, 0, 0, 2, 3 }, { { 0, 5, 3, 4 }, { 0, 0, 5, 4 }, { 0, 6, 5, 6 }, { 0, 3, 5, 4 } }, 0.2f, 0.05f, { 0, 1, 1 },
                 { 1, 2, 0, 0, 1, 3, 1, 1, 1, 0 }, { 2, 2, 0, 0, 1, 2, 1, 2, 0, 0 }, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 6 }, { 1, 2, 0, 2, 2, 2, 0, 2, 1, 0 },
                 { 2, 3, 0.5f, 2, 1 }, { 3, 1, 0, 0, 1, 1 }, { 0, 0, 8, 0, 0, 0, 0.1f }, { 2, 2, 1, 2, 1, 1 }, { 2, 2, 1, 2 }, 6,
                 { 0.1f, 0.3f }, { 0.2f, 0.45f }, { 0, 0.3f }, { 0, 0.1f }, { 0, 0.1f }, { 0, 0.1f }, { 0.2f, 0.5f }, { 0, 0.15f }, { 0, 0.15f }, 0.35f,
                 { "DARK", "ICY", "COLD", "SLIME", "BLACK", "MONEY", "NIGHT" }, { "DRIP", "SMOKE", "BANDS", "MOON", "FLEX", "GHOST", "VAULT" } };
        // 7 Digicore
        G[7] = { { 2, 3, 0, 0, 1, 0, 1 }, { { 0, 5, 3, 4 }, { 5, 3, 0, 4 }, { 0, 4, 5, 3 }, { 0, 6, 5, 4 } }, 0.3f, 0.2f, { 0.2f, 1, 0.5f },
                 { 1, 1, 0, 0, 1, 2, 3, 0, 4, 0 }, { 1, 1, 0, 0, 1, 3, 3, 1, 2, 0 }, { 1, 0, 0, 0, 0, 0, 0, 0, 0, 5 }, { 0, 1, 0, 1, 2, 2, 1, 1, 3, 0 },
                 { 3, 2, 4, 1, 0.2f }, { 2, 2, 0.5f, 2, 2, 0.2f }, { 0.5f, 0, 6, 0, 0, 0, 0.2f }, { 1, 3, 2, 1, 1, 0.5f }, { 2, 2, 3, 0.5f }, 7,
                 { 0.1f, 0.35f }, { 0.15f, 0.4f }, { 0.1f, 0.4f }, { 0.25f, 0.7f }, { 0, 0.3f }, { 0, 0.15f }, { 0.25f, 0.6f }, { 0, 0.25f }, { 0, 0.1f }, 0.75f,
                 { "EMO", "LOW-BIT", "LAPTOP", "GLITCH", "PINK", "BROKEN", "DISCORD" }, { "CORE", "SPRITE", "CLOUD", "STATIC", "SAVE", "RAIN", "SCREEN" } };
        // 8 Synthwave
        G[8] = { { 1, 4, 1, 0.5f, 0.5f, 0, 1 }, { { 0, 5, 6, 0 }, { 0, 5, 3, 6 }, { 0, 3, 5, 6 }, { 5, 3, 0, 6 } }, 0.25f, 0.05f, { 0, 1, 1 },
                 { 4, 1, 0, 0, 0, 0, 3, 0, 1, 0 }, { 3, 1, 0, 0, 0, 0, 4, 1, 0, 0 }, { 5, 0, 1, 0, 0, 0, 0, 0, 0, 0 }, { 1, 1, 0, 1, 0.5f, 1, 2, 1, 1, 0 },
                 { 4, 2, 0.5f, 1, 0.5f }, { 4, 2, 1, 0.5f, 0.5f, 0.1f }, { 1, 1, 0, 0, 0, 5, 0 }, { 2, 1, 0, 3, 2, 0.5f }, { 4, 0.5f, 0.5f, 2 }, 8,
                 { 0.2f, 0.4f }, { 0.3f, 0.55f }, { 0.3f, 0.7f }, { 0, 0 }, { 0, 0.15f }, { 0, 0.1f }, { 0.05f, 0.25f }, { 0, 0.1f }, { 0, 0 }, 0.6f,
                 { "CHROME", "NEON", "MIAMI", "OUTRUN", "VECTOR", "LASER", "TURBO" }, { "DRIVE", "SKYLINE", "NIGHTS", "GRID", "HIGHWAY", "SUNSET", "PURSUIT" } };
        // 9 Slushwave
        G[9] = { { 3, 1, 1, 0.5f, 2, 0, 0 }, { { 1, 4, 0, 5 }, { 0, 3, 2, 5 }, { 3, 2, 1, 4 }, { 0, 5, 1, 4 } }, 0.9f, 0.5f, { 0, 0.4f, 1 },
                 { 1, 3, 0, 0, 1, 1, 1, 3, 0, 0 }, { 1, 4, 0, 0, 1, 0.5f, 1, 3, 0, 0 }, { 3, 2, 0, 0, 0, 0, 0, 1, 0, 1 }, { 0, 2, 0, 2, 2, 1, 0, 2, 0, 0 },
                 { 1, 2, 0, 2, 1 }, { 5, 1, 0, 0, 1, 0.2f }, { 3, 0, 0, 0, 1, 0, 0.5f }, { 2, 1, 1, 3, 1, 0.5f }, { 2, 1, 0, 3 }, 9,
                 { 0.25f, 0.5f }, { 0.45f, 0.8f }, { 0.3f, 0.7f }, { 0, 0.15f }, { 0, 0.1f }, { 0.35f, 0.8f }, { 0, 0.2f }, { 0.25f, 0.6f }, { 0, 0.15f }, 0.3f,
                 { "MALL", "VHS", "SLOWED", "HAZY", "PASTEL", "PLAZA", "FADED" }, { "FOUNTAIN", "MEMORY", "ESCALATOR", "LOBBY", "TAPE", "DAYDREAM", "ATRIUM" } };
        // 10 Nuwave
        G[10] = { { 2, 3, 1, 1, 0.5f, 0, 0 }, { { 0, 4, 5, 3 }, { 0, 6, 3, 0 }, { 0, 5, 6, 4 }, { 5, 3, 4, 4 } }, 0.2f, 0.05f, { 0, 1, 0.6f },
                 { 4, 2, 0, 0, 0, 0, 1, 0, 2, 0 }, { 3, 2, 0, 0, 0, 1, 2, 1, 1, 0 }, { 5, 1, 1, 0, 0, 0, 0, 0, 0, 0 }, { 1, 2, 0, 1, 1, 2, 1, 1, 2, 0 },
                 { 3, 3, 1, 1, 0.5f }, { 2, 3, 2, 1, 1, 0.2f }, { 1, 2, 0, 1, 0, 5, 0 }, { 2, 2, 0.5f, 1, 2, 0.5f }, { 3, 1, 0.5f, 3 }, 10,
                 { 0.15f, 0.35f }, { 0.25f, 0.45f }, { 0.3f, 0.7f }, { 0, 0.05f }, { 0, 0.1f }, { 0, 0.1f }, { 0.1f, 0.3f }, { 0, 0.1f }, { 0, 0.05f }, 0.6f,
                 { "COLD", "MODERN", "PARIS", "VIDEO", "ELECTRIC", "BLUE", "PLASTIC" }, { "ROMANCE", "SIGNAL", "MONDAY", "MACHINE", "STATION", "HEARTS", "RADIO" } };
        // 11 Future RnB
        G[11] = { { 2, 3, 3, 0.5f, 1.5f, 0, 0 }, { { 1, 4, 0, 5 }, { 0, 5, 1, 4 }, { 3, 2, 5, 1 }, { 5, 1, 4, 0 } }, 0.9f, 0.6f, { 0, 1, 0.8f },
                 { 1, 3, 0, 0, 2, 2, 1, 1, 0, 0 }, { 1, 4, 0, 0, 1, 1, 2, 2, 0, 0 }, { 2, 1, 0, 0, 0, 0, 0, 0, 0, 3 }, { 0, 2, 0, 2, 3, 2, 1, 1, 0, 0 },
                 { 2, 3, 0.5f, 3, 1 }, { 3, 2, 0.5f, 1, 1, 0.3f }, { 1, 0, 2, 0, 3, 0, 0.5f }, { 3, 2, 3, 2, 1, 0.5f }, { 3, 2, 1, 1 }, 11,
                 { 0.2f, 0.45f }, { 0.3f, 0.6f }, { 0.2f, 0.5f }, { 0, 0.1f }, { 0, 0.2f }, { 0, 0.2f }, { 0.05f, 0.3f }, { 0, 0.25f }, { 0.2f, 0.5f }, 0.5f,
                 { "LIQUID", "FROSTED", "AFTER", "SATIN", "LUNAR", "QUIET", "BLURRED" }, { "HOURS", "MOTION", "TEXT", "LIGHTS", "ORBIT", "REPLY", "SIGNAL" } };
        G[0] = G[1];
    }
    return G[g < 1 ? 1 : (g >= kNumGenres ? kNumGenres - 1 : g)];
}

// ---------------------------------------------------------------------- helpers
inline std::vector<bool> euclid(int k, int n, int rot)
{
    std::vector<bool> r((size_t)n, false);
    if (k <= 0 || n <= 0) return r;
    for (int i = 0; i < n; ++i) r[(size_t)(((i + rot) % n + n) % n)] = ((i * k) % n) < k;
    return r;
}
inline bool pat(const char* s, int i) { const int n = (int)std::strlen(s); return n > 0 && s[i % n] == 'x'; }
inline bool ghost(const char* s, int i) { const int n = (int)std::strlen(s); return n > 0 && s[i % n] == 'o'; }

// ---------------------------------------------------------------------- patches
inline Patch makePatch(int role, int engine, Rand& r, const Genre& g)
{
    Patch p; p.engine = engine;
    const float br = g.bright;
    p.cutoff = clampf(r.range(0.35f, 0.75f) + (br - 0.5f) * 0.35f, 0.15f, 0.95f);
    p.res = r.range(0.05f, 0.45f); p.fenv = r.range(0.05f, 0.4f); p.fdec = r.range(0.08f, 0.6f);
    p.wave = r.irange(0, 1); p.detune = r.range(0.0f, 0.6f); p.osc2 = r.chance(0.3f) ? 12.0f : (r.chance(0.2f) ? 7.0f : 0.0f); p.osc2Mix = r.range(0.2f, 0.8f);
    p.vibDepth = r.chance(0.3f) ? r.range(0.05f, 0.3f) : 0.0f; p.vibRate = r.range(3.5f, 6.5f);
    switch (role)
    {
        case 0: p.a = r.range(0.002f, 0.02f); p.d = r.range(0.12f, 0.5f); p.s = r.range(0.0f, 0.6f); p.r = r.range(0.08f, 0.35f); p.poly = 2; p.level = 0.55f;
                p.glide = r.chance(0.25f) ? r.range(0.02f, 0.08f) : 0.0f; break;
        case 1: p.a = r.range(0.003f, 0.08f); p.d = r.range(0.3f, 1.2f); p.s = r.range(0.3f, 0.85f); p.r = r.range(0.2f, 0.9f); p.poly = 5; p.level = 0.32f; break;
        case 2: p.a = 0.002f; p.d = r.range(0.15f, 0.6f); p.s = r.range(0.3f, 0.9f); p.r = r.range(0.05f, 0.15f); p.poly = 1; p.level = 0.7f;
                p.cutoff = clampf(p.cutoff - 0.15f, 0.15f, 0.7f); p.osc2 = r.chance(0.3f) ? -12.0f : 0.0f; p.wave = r.irange(0, 3); if (p.wave == 2) p.wave = 0;
                p.glide = r.chance(0.3f) ? r.range(0.02f, 0.06f) : 0.0f; p.vibDepth = 0; break;
        default: p.a = r.range(0.002f, 0.03f); p.d = r.range(0.1f, 0.6f); p.s = r.range(0.0f, 0.3f); p.r = r.range(0.15f, 0.6f); p.poly = 3; p.level = 0.4f; break;
    }
    switch (engine)
    {
        case eFM: p.fmRatio = (float)r.irange(1, 4) + (r.chance(0.3f) ? 0.0f : (r.chance(0.5f) ? 0.5f : 0.0f)); if (r.chance(0.2f)) p.fmRatio = 3.5f;
                  if (role == 1 && r.chance(0.5f)) { p.fmRatio = 1.0f; }   // e-piano-ish
                  p.fmIndex = r.range(1.0f, role == 2 ? 3.0f : 5.0f); p.fmDecay = r.range(0.05f, 0.8f); p.fmFb = r.chance(0.3f) ? r.range(0.1f, 0.6f) : 0.0f; break;
        case eAcid: p.res = r.range(0.45f, 0.85f); p.fenv = r.range(0.3f, 0.6f); p.fdec = r.range(0.08f, 0.3f); p.cutoff = r.range(0.15f, 0.4f); p.glide = r.range(0.03f, 0.07f); p.drive = r.range(0.2f, 0.6f); break;
        case eNoise: p.res = r.range(0.3f, 0.9f); p.wave = r.irange(0, 1); p.level *= 0.9f; break;
        case eVox: p.vowelA = r.range(0.0f, 4.0f); p.vowelB = r.range(0.0f, 4.0f); p.vibDepth = r.range(0.05f, 0.3f); break;
        case ePluck: p.pluckDamp = r.range(0.15f, 0.8f); p.pluckBright = r.range(0.25f, 0.95f); p.a = 0.001f; p.s = 1.0f; p.d = 1.0f; p.r = r.range(0.1f, 0.5f); p.level *= 1.2f; break;
        case eSaw: p.detune = r.range(0.3f, 1.0f); p.cutoff = clampf(p.cutoff + 0.1f, 0.3f, 0.98f); p.level *= 0.9f; break;
        case eAdd: p.res = r.range(0.35f, 0.85f); p.osc2Mix = r.range(0.0f, 1.0f); p.fmFb = r.chance(0.4f) ? r.range(0.2f, 1.0f) : 0.0f; p.fmIndex = r.range(0.3f, 2.5f); break;
        case eChip: p.duty = r.chance(0.5f) ? 0.5f : (r.chance(0.5f) ? 0.25f : 0.125f); p.wave = r.chance(0.25f) ? 1 : 0; p.level *= 0.8f; p.glide = 0; break;
        case e808: p.drive = r.range(0.0f, 0.5f); p.d = r.range(0.5f, 1.4f); p.s = 0.0f; p.r = 0.2f; p.glide = r.range(0.03f, 0.09f); break;
        default: if (role != 2 && r.chance(0.3f)) p.wave = 1; break;
    }
    return p;
}

// ---------------------------------------------------------------------- harmony
inline void buildHarmony(Idea& I, Rand& r, const Genre& g, bool keepKey, int keepRoot, int keepScale)
{
    I.root = keepKey ? keepRoot : r.irange(0, 11);
    I.scale = keepKey ? keepScale : r.pick(g.scales);
    const int* st = scaleSteps(I.scale); for (int i = 0; i < 7; ++i) I.sc[i] = st[i];
    const std::vector<int>& pr = g.prog[(size_t)r.irange(0, (int)g.prog.size() - 1)];
    const int bpc = r.pick(g.barsPerChord);   // 0: half bar, 1: one bar, 2: two bars
    const int clen = bpc == 0 ? kBar / 2 : (bpc == 1 ? kBar : 2 * kBar);
    std::vector<int> degs(pr);
    if (bpc == 0) { std::vector<int> d2; for (int d : pr) { d2.push_back(d); } for (int d : pr) d2.push_back(r.chance(0.5f) ? d : pr[(size_t)r.irange(0, (int)pr.size() - 1)]); degs = d2; }
    I.nChords = std::min(8, (int)degs.size());
    const bool use7 = r.chance(g.ext7), use9 = use7 && r.chance(g.ext9);
    int prev[5] = { 0 }; int nprev = 0;
    auto isDim = [&](int d) { const int r0 = I.sc[d % 7], t3 = I.sc[(d + 2) % 7] + ((d + 2) >= 7 ? 12 : 0), t5 = I.sc[(d + 4) % 7] + ((d + 4) >= 7 ? 12 : 0); return (t5 - r0 + 12) % 12 != 7 || ((t3 - r0 + 12) % 12 != 3 && (t3 - r0 + 12) % 12 != 4); };
    for (int& d : degs) if (isDim(d)) { const int alt[3] = { (d + 5) % 7, (d + 2) % 7, (d + 3) % 7 }; for (int x : alt) if (!isDim(x)) { d = x; break; } }
    for (int c = 0; c < I.nChords; ++c)
    {
        Chord& ch = I.chords[c];
        ch.degree = degs[(size_t)c]; ch.tick = c * clen; ch.len = clen;
        ch.nTones = use9 ? 5 : (use7 ? 4 : 3);
        const int base = I.sc[ch.degree % 7];
        ch.rootMidi = 48 + I.root + base;
        for (int k = 0; k < ch.nTones; ++k)
        {
            const int d = ch.degree + 2 * k;
            ch.iv[k] = I.sc[d % 7] + 12 * (d / 7) - base;
        }
        // voicing: pick the inversion closest to the previous chord, inside 53..79
        int best[5] = { 0 }; float bestCost = 1e9f;
        for (int inv = 0; inv < ch.nTones; ++inv)
            for (int o = -1; o <= 1; ++o)
            {
                int v[5]; float lo = 1e9f, hi = -1e9f;
                for (int k = 0; k < ch.nTones; ++k) { const int kk = (k + inv) % ch.nTones; v[k] = ch.rootMidi + 12 + ch.iv[kk] + (k + inv >= ch.nTones ? 12 : 0) + 12 * o; lo = std::min(lo, (float)v[k]); hi = std::max(hi, (float)v[k]); }
                float cost = (lo < 53 ? (53 - lo) * 3 : 0) + (hi > 79 ? (hi - 79) * 3 : 0);
                if (nprev) { float s = 0; for (int k = 0; k < ch.nTones; ++k) { float m = 99; for (int j = 0; j < nprev; ++j) m = std::min(m, (float)std::abs(v[k] - prev[j])); s += m; } cost += s; }
                else cost += std::fabs((lo + hi) * 0.5f - 64.0f);
                if (cost < bestCost) { bestCost = cost; for (int k = 0; k < ch.nTones; ++k) best[k] = v[k]; }
            }
        ch.nVoiced = ch.nTones;
        for (int k = 0; k < ch.nTones; ++k) { ch.voiced[k] = best[k]; prev[k] = best[k]; }
        nprev = ch.nTones;
    }
    I.hlen = I.nChords * clen;
    // text
    std::string t;
    for (int c = 0; c < I.nChords && c < 8; ++c)
    {
        const Chord& ch = I.chords[c];
        const int third = ch.iv[1];
        std::string nm = pcName(ch.rootMidi);
        const int fifth = ch.iv[2];
        if (third == 3 && fifth == 6) nm += ch.nTones >= 4 ? "m7b5" : "dim"; else if (third == 3) nm += "m";
        if (ch.nTones >= 4) nm += ch.iv[3] == 11 ? "maj7" : "7";
        if (ch.nTones >= 5) nm = nm.substr(0, nm.size() - (ch.iv[3] == 11 ? 4 : 1)) + (ch.iv[3] == 11 ? "maj9" : "9");
        if (!t.empty()) t += "  ";
        t += nm;
    }
    I.chordText = t;
    I.keyText = std::string(pcName(I.root)) + " " + scaleName(I.scale);
}

inline int chordAt(const Idea& I, int tick)
{
    const int t = ((tick % I.hlen) + I.hlen) % I.hlen;
    for (int c = I.nChords - 1; c >= 0; --c) if (t >= I.chords[c].tick) return c;
    return 0;
}

// ---------------------------------------------------------------------- patterns
inline void addEv(Part& P, int tick, int len, uint8_t kind, int a, int oct, int vel, float prio, uint8_t flags = 0)
{
    Ev e; e.tick = tick; e.len = std::max(1, len); e.kind = kind; e.a = (int8_t)a; e.oct = (int8_t)oct; e.vel = (uint8_t)std::max(1, std::min(127, vel)); e.flags = flags; e.prio = prio;
    P.ev.push_back(e);
}
inline float basePrio(Rand& r) { return r.range(0.05f, 0.45f); }
inline float ghostPrio(Rand& r) { return r.range(0.55f, 0.95f); }

inline void genLead(Idea& I, Part& P, Rand& r, const Genre& g, int type)
{
    static const char* names[] = { "Arp", "Melody", "Chip Arp", "Delay Plucks", "Off" };
    P.pattern = type; P.patName = names[type]; P.loop = I.hlen; P.baseOct = 5;
    if (type == 4) { P.on = false; return; }
    if (type == 0 || type == 2)
    {
        const int rates[4] = { 6, 4, 3, 12 };
        int rate = type == 2 ? (r.chance(0.6f) ? 3 : 4) : rates[r.pick(g.arpRate)];
        const int octs = type == 2 ? 2 : r.irange(1, rate <= 4 ? 2 : 3);
        const int shape = type == 2 ? 0 : r.irange(0, 4);   // up, down, updown, random, pinky
        const float gate = type == 2 ? 0.55f : r.range(0.3f, 0.9f);
        std::vector<int> seq;
        const int N = 4 * octs;   // chord-tone index space (wraps the chord's tones up the octaves)
        switch (shape)
        {
            case 1: for (int i = N - 1; i >= 0; --i) seq.push_back(i); break;
            case 2: for (int i = 0; i < N; ++i) seq.push_back(i); for (int i = N - 2; i > 0; --i) seq.push_back(i); break;
            case 3: { const int L = r.irange(5, 8); for (int i = 0; i < L; ++i) seq.push_back(r.irange(0, N - 1)); break; }
            case 4: for (int i = 0; i < N - 1; ++i) { seq.push_back(i); seq.push_back(N - 1); } break;
            default: for (int i = 0; i < N; ++i) seq.push_back(i); break;
        }
        const bool broken = type == 0 && r.chance(0.35f);
        std::vector<bool> mask = euclid(r.irange(9, 13), 16, r.irange(0, 3));
        int idx = 0;
        for (int t = 0; t < I.hlen; t += rate)
        {
            const int step = (t / 6) % 16;
            const bool hole = broken && (t % 6 == 0) && !mask[(size_t)step];
            const int toneIdx = seq[(size_t)(idx++ % (int)seq.size())];
            const bool down = (t % kTPB) == 0;
            addEv(P, t, (int)(rate * gate) + 1, kTone, toneIdx, 0, down ? 112 : r.irange(78, 100), hole ? ghostPrio(r) : (t % kBar == 0 ? 0.0f : basePrio(r)), down ? 2 : 0);
        }
        P.strumMs = 0;
        return;
    }
    if (type == 1)   // motif melody, snapped to chord tones on the beat
    {
        P.baseOct = 5;
        auto motif = [&](int bar0, int bars, uint32_t salt) {
            Rand m(mix32(r.next(), salt));
            int deg = m.irange(0, 4);
            for (int b = 0; b < bars; ++b)
            {
                std::vector<bool> rh = euclid(m.irange(4, 7), 16, m.irange(0, 3));
                if (!rh[0]) rh[0] = m.chance(0.6f);
                for (int s = 0; s < 16; ++s)
                {
                    if (!rh[(size_t)s]) continue;
                    const int tick = (bar0 + b) * kBar + s * 6;
                    const Chord& ch = I.chords[chordAt(I, tick)];
                    if (s % 4 == 0)
                    {
                        int bestD = deg, bd = 99;
                        for (int k = 0; k < 3; ++k) for (int o = -1; o <= 1; ++o) { const int d = ch.degree + 2 * k + 7 * o; if (std::abs(d - deg) < bd) { bd = std::abs(d - deg); bestD = d; } }
                        deg = bestD;
                    }
                    else deg += m.irange(-2, 2);
                    deg = std::max(-2, std::min(10, deg));
                    int len = 6;
                    for (int s2 = s + 1; s2 < 16 && !rh[(size_t)s2]; ++s2) len += 6;
                    addEv(P, tick, std::max(4, (int)(len * m.range(0.5f, 0.95f))), kDeg, deg, 0, s % 4 == 0 ? 110 : 92, s == 0 ? 0.0f : basePrio(m));
                }
            }
        };
        const int bars = I.hlen / kBar;
        const uint32_t a = r.next(), b = r.next();
        for (int bar = 0; bar < bars; bar += 2)
        {
            const bool last = bar + 2 >= bars && bars >= 4;
            motif(bar, 1, a); motif(bar + 1, 1, last ? b : a + 1);
        }
        return;
    }
    // delayed plucks: few syncopated hits, high
    P.baseOct = 5;
    const int pos[] = { 0, 3, 6, 10, 12, 14, 7, 11 };
    for (int bar = 0; bar < I.hlen / kBar; ++bar)
    {
        const int n = r.irange(2, 4);
        for (int k = 0; k < n; ++k)
        {
            const int s = pos[(size_t)r.irange(0, 7)];
            addEv(P, bar * kBar + s * 6, r.irange(3, 6), kTone, r.irange(0, 6), 0, r.irange(90, 118), k == 0 ? 0.0f : basePrio(r));
        }
    }
}

inline void genChords(Idea& I, Part& P, Rand& r, const Genre& g, int type)
{
    (void)g;
    static const char* names[] = { "Pad", "Stabs", "Offbeat", "Chops", "Strum", "Off" };
    P.pattern = type; P.patName = names[type]; P.loop = I.hlen;
    if (type == 5) { P.on = false; return; }
    if (type == 0)
    {
        for (int c = 0; c < I.nChords; ++c) addEv(P, I.chords[c].tick, I.chords[c].len - 3, kAll, 0, 0, 90, 0.0f);
        return;
    }
    const char* stabs[] = { "x..x..x...x.x...", "x..x..x.x..x..x.", "x.....x...x.....", "x..x.....x..x...", "x.x..x.x..x.x...", "x...........x..." };
    const char* rh = type == 2 ? "..x...x...x...x." : (type == 3 ? "xxxxxxxxxxxxxxxx" : (type == 4 ? "x.......x......." : stabs[r.irange(0, 5)]));
    const int gate = type == 3 ? 3 : (type == 4 ? 40 : r.irange(4, 10));
    if (type == 4) P.strumMs = r.range(12.0f, 35.0f);
    const char* velpat = "9575857595758575";
    for (int t = 0; t < I.hlen; t += 6)
    {
        const int s = (t / 6) % 16;
        if (!pat(rh, s)) continue;
        int vel = type == 3 ? 60 + (velpat[s] - '0') * 6 : (s % 4 == 0 ? 105 : 92);
        float prio = s == 0 ? 0.0f : basePrio(r);
        if (type == 3 && (s % 4 == 1 || s % 4 == 3) && r.chance(0.5f)) prio = ghostPrio(r);
        addEv(P, t, gate, kAll, 0, 0, vel, prio);
    }
}

inline void genBass(Idea& I, Part& P, Rand& r, const Genre& g, int type)
{
    (void)g;
    static const char* names[] = { "Roots", "Octaves", "808 Slides", "Acid", "Funk", "Pulse", "Off" };
    P.pattern = type; P.patName = names[type]; P.loop = I.hlen; P.baseOct = 2;
    if (type == 6) { P.on = false; return; }
    switch (type)
    {
        case 0:
            for (int c = 0; c < I.nChords; ++c)
            {
                const Chord& ch = I.chords[c];
                if (r.chance(0.5f) || ch.len < kBar) addEv(P, ch.tick, ch.len - 4, kRoot, 0, 0, 105, 0.0f);
                else { addEv(P, ch.tick, kBar / 2 - 4, kRoot, 0, 0, 105, 0.0f); addEv(P, ch.tick + kBar / 2 + 12, kBar / 2 - 16, kRoot, r.chance(0.5f) ? 1 : 0, 0, 95, basePrio(r)); }
            }
            break;
        case 1:
            for (int t = 0; t < I.hlen; t += 12) addEv(P, t, 9, kRoot, 0, (t / 12) % 2, (t / 12) % 2 ? 100 : 112, (t % kBar) == 0 ? 0.0f : basePrio(r));
            break;
        case 2:
        {
            const char* rhs[] = { "x......x..x.....", "x.........x..x..", "x..x......x.....", "x.....x.x......." };
            const char* rh = rhs[r.irange(0, 3)];
            for (int t = 0; t < I.hlen; t += 6)
            {
                const int s = (t / 6) % 16; if (!pat(rh, s)) continue;
                int len = 6; for (int s2 = s + 1; s2 < 16 && !pat(rh, s2); ++s2) len += 6;
                const bool slide = r.chance(0.3f);
                addEv(P, t, len - 2, kRoot, slide ? (r.chance(0.5f) ? 2 : 1) : 0, 0, 115, s == 0 ? 0.0f : basePrio(r), slide ? 1 : 0);
            }
            break;
        }
        case 3:
            for (int t = 0; t < I.hlen; t += 6)
            {
                const int s = (t / 6) % 16;
                if (s != 0 && r.chance(0.3f)) continue;
                const int deg = r.chance(0.45f) ? 0 : r.irange(-2, 7);
                const bool slide = r.chance(0.22f), acc = r.chance(0.3f);
                const Chord& ch = I.chords[chordAt(I, t)];
                addEv(P, t, slide ? 7 : 4, kDeg, ch.degree + deg, -1, acc ? 125 : 88, s == 0 ? 0.0f : basePrio(r), (uint8_t)((slide ? 1 : 0) | (acc ? 2 : 0)));
            }
            P.baseOct = 3;
            break;
        case 4:
        {
            const char* rh = r.chance(0.5f) ? "x..x..x.x.....x." : "x.....x..x.x..x.";
            for (int t = 0; t < I.hlen; t += 6)
            {
                const int s = (t / 6) % 16; if (!pat(rh, s)) continue;
                const int pick = s == 0 ? 0 : r.irange(0, 3);   // root, fifth, octave, root
                addEv(P, t, r.irange(3, 8), kRoot, pick == 3 ? 0 : pick, 0, s == 0 ? 112 : r.irange(85, 105), s == 0 ? 0.0f : basePrio(r));
            }
            break;
        }
        default:
        {
            const int stp = r.chance(0.5f) ? 6 : 12;
            for (int t = 0; t < I.hlen; t += stp) addEv(P, t, stp - 2, kRoot, 0, 0, (t % kTPB) == 0 ? 112 : 92, (t % kBar) == 0 ? 0.0f : basePrio(r));
            break;
        }
    }
}

inline void genTexture(Idea& I, Part& P, Rand& r, const Genre& g, int type)
{
    (void)g;
    static const char* names[] = { "Echo Plucks", "Sparkle", "Vox Chops", "Drone", "Counter", "Off" };
    P.pattern = type; P.patName = names[type]; P.loop = I.hlen; P.baseOct = 6;
    if (type == 5) { P.on = false; return; }
    switch (type)
    {
        case 0:
            for (int bar = 0; bar < I.hlen / kBar; bar += 1)
            {
                if (r.chance(0.35f)) continue;
                const int s = r.irange(0, 15);
                addEv(P, bar * kBar + s * 6, 4, kTone, r.irange(0, 5), 0, r.irange(85, 115), basePrio(r));
            }
            if (P.ev.empty()) addEv(P, 6 * 6, 4, kTone, 2, 0, 100, 0.0f);
            break;
        case 1:
            for (int t = 0; t < I.hlen; t += 6) if (r.chance(0.28f)) addEv(P, t, 3, kTone, r.irange(0, 8), 0, r.irange(55, 90), r.chance(0.6f) ? basePrio(r) : ghostPrio(r));
            break;
        case 2:
        {
            const char* rh = r.chance(0.5f) ? "x.x..x.x..x.x.x." : "x..x..x...x..x..";
            P.baseOct = 5;
            for (int t = 0; t < I.hlen; t += 6) { const int s = (t / 6) % 16; if (pat(rh, s)) addEv(P, t, r.irange(3, 5), kTone, r.irange(0, 4), 0, r.irange(90, 115), s == 0 ? 0.0f : basePrio(r)); }
            break;
        }
        case 3:
            P.baseOct = 4;
            for (int t = 0; t < I.hlen; t += 2 * kBar) { addEv(P, t, 2 * kBar - 6, kRoot, 0, 1, 80, 0.0f); addEv(P, t, 2 * kBar - 6, kRoot, 1, 1, 70, 0.3f); }
            break;
        default:
            P.baseOct = 5;
            for (int t = 0; t < I.hlen; t += 12) if ((t % kTPB == 0 && r.chance(0.55f)) || r.chance(0.15f)) addEv(P, t, r.irange(8, 20), kTone, r.irange(0, 5), -1, r.irange(80, 100), basePrio(r));
            break;
    }
}

// Drum styles are indexed by genre. Strings: x = hit, o = ghost (Density above 50% plays them).
inline void genDrums(Idea& I, Part& P, Rand& r, int style)
{
    struct S { const char *k, *s, *hc, *ho, *pc; int sid; float roll; };
    static const S st[12] = {
        { "x...x...x...x...", "....x.......x...", "x.x.x.x.x.x.x.x.", "", "", Drums::Snare, 0.2f },
        { "x..x..x...x..x..", "....x.......x...", "xoxoxoxoxoxoxoxo", "", "", Drums::Clap, 0.5f },      // hyperpop
        { "", "", "", "", "x..x..x.x..x..x.", Drums::Rim, 0.0f },                                         // botanica
        { "x......x.x......", "....x.......x...", "x.x.x.x.x.x.xox.", "", "", Drums::Snare, 0.1f },       // rnb
        { "x...x...x...x...", "....x.......x...", "xoxoxoxoxoxoxoxo", "..x...x...x...x.", "..o.x..o..o.x...", Drums::Clap, 0.0f },   // nu disco
        { "x.........x.....", "........x.......", "..x...x...x...x.", "", "", Drums::Clap, 0.3f },       // future bass
        { "x......x..x.....", "........x.......", "x.x.x.x.x.x.x.x.", "", "", Drums::Clap, 0.6f },       // trap
        { "x..x......x..x..", "........x.......", "x.xxx.x.x.xxx.x.", "", "", Drums::Snare, 0.7f },      // digicore
        { "x...x...x...x...", "....x.......x...", "xxxxxxxxxxxxxxxx", "", "", Drums::Snare, 0.0f },      // synthwave
        { "x.......x.x.....", "....x.......x...", "x...x...x...x...", "", "", Drums::Snare, 0.0f },      // slushwave
        { "x...x...x...x...", "....x.......x...", "x.x.x.x.x.x.x.x.", "", "", Drums::Snare, 0.0f },      // nuwave
        { "x......x..x.....", "....x.......x...", "x.x.x.x.x.x.xxx.", "", "...o......x....", Drums::Rim, 0.3f },  // future rnb
    };
    const S& s = st[style < 0 || style > 11 ? 0 : style];
    P.pattern = style; P.patName = "Kit"; P.loop = 4 * kBar;
    for (int bar = 0; bar < 4; ++bar)
        for (int i = 0; i < 16; ++i)
        {
            const int t = bar * kBar + i * 6;
            const bool fillBar = bar == 3 && i >= 12;
            if (pat(s.k, i) || (fillBar && style != 2 && r.chance(0.25f))) addEv(P, t, 6, kDrum, Drums::Kick, 0, 120, i == 0 ? 0.0f : basePrio(r));
            else if (ghost(s.k, i) || (style != 2 && i % 2 == 1 && r.chance(0.06f))) addEv(P, t, 6, kDrum, Drums::Kick, 0, 100, ghostPrio(r));
            if (pat(s.s, i)) addEv(P, t, 6, kDrum, s.sid, 0, 115, 0.0f);
            if (fillBar && r.chance(0.3f)) addEv(P, t, 6, kDrum, s.sid == Drums::Clap ? Drums::Snare : s.sid, 0, 80 + i * 2, basePrio(r));
            if (pat(s.hc, i)) addEv(P, t, 3, kDrum, Drums::HatC, 0, i % 4 == 0 ? 105 : 82, basePrio(r));
            else if (ghost(s.hc, i)) addEv(P, t, 3, kDrum, Drums::HatC, 0, 60, ghostPrio(r));
            if (pat(s.ho, i)) addEv(P, t, 6, kDrum, Drums::HatO, 0, 95, basePrio(r));
            if (pat(s.pc, i)) addEv(P, t, 6, kDrum, Drums::Perc, 0, r.irange(80, 110), basePrio(r));
            else if (ghost(s.pc, i)) addEv(P, t, 6, kDrum, Drums::Perc, 0, 70, ghostPrio(r));
            // trap-style hat rolls
            if (s.roll > 0 && pat(s.hc, i) && r.chance(s.roll * 0.18f))
            {
                const int div = r.chance(0.5f) ? 2 : 3;   // 1/32 or 1/16 triplets... rolls inside the step
                for (int k = 1; k < div + (div == 2 ? 0 : 0); ++k) addEv(P, t + k * (6 / div), 2, kDrum, Drums::HatC, 0, 70 + k * 8, basePrio(r));
            }
            if (style == 2 && i % 8 == 4 && r.chance(0.5f)) addEv(P, t, 6, kDrum, Drums::HatC, 0, 50, basePrio(r));   // shaker
        }
    (void)I;
}

inline DrumKit makeKit(int style, Rand& r)
{
    DrumKit k;
    k.kickTune = r.range(42.0f, 58.0f); k.kickDecay = r.range(0.25f, 0.55f); k.kickDrive = r.range(0.1f, 0.4f); k.kickClick = r.range(0.2f, 0.7f);
    k.snareTone = r.range(170.0f, 240.0f); k.snareDecay = r.range(0.12f, 0.25f); k.hatDecay = r.range(0.03f, 0.08f); k.hatTone = r.range(0.3f, 0.9f);
    k.percType = r.irange(0, 2); k.percTune = r.range(300.0f, 900.0f);
    switch (style)
    {
        case 1: case 7: k.kickDrive = r.range(0.5f, 0.9f); k.kickDecay = r.range(0.3f, 0.6f); break;
        case 2: k.percType = r.chance(0.5f) ? 2 : 0; k.percTune = r.range(250.0f, 600.0f); break;
        case 4: k.percType = r.chance(0.5f) ? 1 : 2; k.kickDecay = 0.3f; break;
        case 6: k.kickDecay = r.range(0.3f, 0.5f); k.hatDecay = 0.03f; break;
        case 8: k.snareDecay = r.range(0.25f, 0.4f); break;
        case 9: k.kickDrive = 0.1f; k.hatTone = 0.2f; break;
        default: break;
    }
    return k;
}

// ---------------------------------------------------------------------- whole idea
inline void generate(const Seeds& S, Idea& I, bool keepKey, int keepRoot, int keepScale)
{
    const Genre& g = genre(S.genre);
    I = Idea();
    I.genre = S.genre;
    { Rand r(S.harm); buildHarmony(I, r, g, keepKey, keepRoot, keepScale); }
    const int roles[4] = { 0, 1, 2, 3 };
    bool leadOff = false;
    for (int p = 0; p < 4; ++p)
    {
        Part& P = I.part[p];
        Rand rs(S.snd[p]), rp(S.pat[p]);
        const float* ew = p == 0 ? g.eLead : (p == 1 ? g.eChord : (p == 2 ? g.eBass : g.eTex));
        float w[10]; for (int i = 0; i < 10; ++i) w[i] = ew[i];
        int type = 0;
        switch (p)
        {
            case 0: type = rp.pick(g.pLead); if (type == 4) leadOff = true; break;
            case 1: type = rp.pick(g.pChord); if (type == 5 && leadOff) type = 0; break;
            case 2: type = rp.pick(g.pBass); break;
            default: type = rp.pick(g.pTex); break;
        }
        // pattern-driven engine nudges
        if (p == 0 && type == 2) { for (float& x : w) x = 0; w[eChip] = 1; }
        if (p == 0 && type == 3) { w[ePluck] += 3; w[eFM] += 1; }
        if (p == 2 && type == 2) { for (float& x : w) x = 0; w[e808] = 1; }
        if (p == 2 && type == 3) { for (float& x : w) x = 0; w[eAcid] = 1; }
        if (p == 2 && type != 2 && type != 3) w[eAcid] = 0;
        if (p == 3 && type == 2) { for (float& x : w) x = 0; w[eVox] = 1; }
        if (p == 3 && type == 3) { w[eNoise] += 1; w[eSaw] += 1; w[ePluck] = 0; }
        if (p == 2 && type != 2) w[e808] *= 0.3f;
        if (p == 1 && type == 0) { w[ePluck] = 0; w[eChip] *= 0.3f; }
        const int engine = rs.pick(w);
        P.patch = makePatch(roles[p], engine, rs, g);
        if (p == 1 && type == 0) { P.patch.a = rs.range(0.05f, 0.5f); P.patch.s = rs.range(0.6f, 0.95f); P.patch.r = rs.range(0.4f, 1.2f); }
        if (p == 1 && (type == 1 || type == 2 || type == 3)) { P.patch.d = rs.range(0.08f, 0.3f); P.patch.s = rs.range(0.0f, 0.3f); P.patch.r = rs.range(0.05f, 0.2f); }
        if (p == 3 && type == 3) { P.patch.a = rs.range(0.3f, 1.2f); P.patch.s = 0.8f; P.patch.r = 1.0f; P.patch.level *= 0.7f; }
        switch (p)
        {
            case 0: genLead(I, P, rp, g, type); break;
            case 1: genChords(I, P, rp, g, type); break;
            case 2: genBass(I, P, rp, g, type); break;
            default: genTexture(I, P, rp, g, type); break;
        }
    }
    { Rand rs(S.snd[4]), rp(S.pat[4]); I.kit = makeKit(g.drums, rs); I.part[4].patch.level = 0.8f; genDrums(I, I.part[4], rp, g.drums); }
    // FX
    {
        Rand r(S.fx);
        auto R2 = [&](const float* a) { return r.range(a[0], a[1]); };
        FxSet& f = I.fx;
        f.delayMix = R2(g.delay); f.delayFb = r.range(0.3f, 0.65f); f.reverbMix = R2(g.reverb); f.reverbSize = r.range(0.45f, 0.9f);
        f.chorus = R2(g.chorus); f.crush = R2(g.crush); f.pump = R2(g.pump); f.wobble = R2(g.wobble); f.drive = R2(g.drive); f.lofi = R2(g.lofi); f.swing = R2(g.swing);
        { const float dw[6] = { 1, 3, 4, 1.5f, 1, 0.5f }; f.delayTime = r.pick(dw); }
        for (int p = 0; p < kParts; ++p)
        {
            const Part& P = I.part[p];
            float e = 0.15f, sp = 0.3f;
            switch (p)
            {
                case 0: e = P.pattern == 3 ? r.range(0.6f, 0.85f) : r.range(0.1f, 0.45f); sp = r.range(0.2f, 0.5f); break;
                case 1: e = r.range(0.0f, 0.25f); sp = P.pattern == 0 ? r.range(0.4f, 0.75f) : r.range(0.2f, 0.5f); break;
                case 2: e = 0.0f; sp = r.range(0.0f, 0.1f); break;
                case 3: e = P.pattern == 0 ? r.range(0.6f, 0.9f) : r.range(0.1f, 0.5f); sp = r.range(0.3f, 0.7f); break;
                default: e = r.range(0.0f, 0.08f); sp = g.drums == 8 ? r.range(0.3f, 0.5f) : r.range(0.05f, 0.25f); break;
            }
            f.echo[p] = e; f.space[p] = sp;
        }
    }
    for (auto& P : I.part) std::sort(P.ev.begin(), P.ev.end(), [](const Ev& a, const Ev& b) { return a.tick < b.tick; });
    // name + visual
    {
        Rand r(S.roll ^ 0xABCDu);
        I.name = std::string(g.adj[(size_t)r.irange(0, (int)g.adj.size() - 1)]) + " " + g.noun[(size_t)r.irange(0, (int)g.noun.size() - 1)];
        I.visual = 1 + r.irange(0, 7);
    }
}

inline void freshSeeds(Seeds& S, uint32_t roll, int genreChoice, const bool* locked, bool lockKey)
{
    S.roll = roll;
    Rand r(roll);
    S.genre = genreChoice == 0 ? 1 + r.irange(0, kNumGenres - 2) : genreChoice;
    if (!lockKey) S.harm = mix32(roll, 11);
    S.fx = mix32(roll, 13);
    bool any = lockKey;
    for (int p = 0; p < kParts; ++p)
    {
        if (locked && locked[p]) { any = true; continue; }
        S.snd[p] = mix32(roll, 100 + p); S.pat[p] = mix32(roll, 200 + p);
    }
    S.edited = any;
}

} // namespace sb

#endif
