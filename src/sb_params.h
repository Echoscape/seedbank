// sb_params.h - Seedbank parameter layout.
//
// SPDX-License-Identifier: MIT
//
// The skin finds parameters by NAME (tools/params.json from `host_sim dump`). Order and ids are
// permanent once released; new parameters go at the END (after the pixel block).

#ifndef SB_PARAMS_H
#define SB_PARAMS_H

#include "mpc_plugin.h"

#include <cstdio>
#include <string>

namespace sb {

constexpr int kParts = 5;                 // lead, chords, bass, texture, drums
constexpr int kPixW = 32, kPixH = 12;     // pixel screen

enum P {
    kVolume = 0, kRoll, kGenre, kMutate, kPrev, kNext, kPlay, kRun, kPads, kLatch, kLockKey,
    kDensity, kSwing, kVisual, kKeyShift, kDrumsOn,
    kLevelBase,                           // 5 part levels
    kMuteBase = kLevelBase + kParts,      // 5 mutes
    kLockBase = kMuteBase + kParts,       // 5 locks
    kDiceBase = kLockBase + kParts,       // 5 per-part re-rolls
    kToneBase = kDiceBase + kParts,       // 5 tone offsets
    kLengthBase = kToneBase + kParts,     // 5 length offsets
    kOctBase = kLengthBase + kParts,      // 4 octave shifts (synth parts)
    kEchoBase = kOctBase + 4,             // 5 delay sends
    kSpaceBase = kEchoBase + kParts,      // 5 reverb sends
    kDelayMix = kSpaceBase + kParts, kDelayTime, kDelayFb, kReverbMix, kReverbSize, kChorus, kCrush, kPump, kWobble, kDrive, kLofi,
    // read-only text for the info table (formatValue fills them in)
    kInfoName, kInfoSeed, kInfoKey, kInfoChords, kInfoPartBase,
    kPixBase = kInfoPartBase + kParts,
    kNumParams = kPixBase + kPixW * kPixH
};

inline const char* partName(int p) { static const char* n[] = { "Lead", "Chords", "Bass", "Texture", "Drums" }; return n[p < 0 ? 0 : (p > 4 ? 4 : p)]; }
inline const char* genreName(int g)
{
    static const char* n[] = { "Any", "Hyperpop", "Botanica", "RnB", "Nu Disco", "Future Bass", "Trap", "Digicore",
                               "Synthwave", "Slushwave", "Nuwave", "Future RnB" };
    return n[g < 0 ? 0 : (g > 11 ? 11 : g)];
}
constexpr int kNumGenres = 12;
inline double delayBeats(int c) { static const double v[] = { 0.25, 0.5, 0.75, 1.0, 1.0 / 3.0, 2.0 / 3.0 }; return v[c < 0 ? 0 : (c > 5 ? 5 : c)]; }

inline void registerParams(mpc::Plugin& pl)
{
    using namespace mpc;
    auto add = [&](Param p) { pl.addParam(p); };
    auto ro = [&](Param p) { p.automatable = false; add(p); };
    add(floatParam("volume", "Volume", 0, 1, 0.5f));
    add(boolParam("roll", "Roll", false));
    { std::vector<std::string> g; for (int i = 0; i < kNumGenres; ++i) g.push_back(genreName(i)); add(choiceParam("genre", "Genre", g, 1)); }
    add(boolParam("mutate", "Mutate", false));
    add(boolParam("prev", "Prev", false));
    add(boolParam("next", "Next", false));
    add(boolParam("play", "Play", true));
    add(choiceParam("run", "Run", { "Always", "Transport", "Pad Hold" }, 0));
    add(choiceParam("pads", "Pads", { "Transpose", "Off" }, 0));
    add(boolParam("latch", "Latch", true));
    add(boolParam("lockkey", "Lock Key", false));
    add(floatParam("density", "Density", 0, 1, 0.5f));
    add(floatParam("swing", "Swing", 0, 1, 0.0f));
    add(choiceParam("visual", "Visual", { "Auto", "Life", "Rain", "Bars", "Tunnel", "Roll", "Scope", "Dust", "Steps" }, 0));
    add(intParam("keyshift", "Key Shift", -12, 12, 0, "st"));
    add(boolParam("drumson", "Drums On", true));
    char id[32], nm[48];
    static const char* lid[] = { "lead", "chords", "bass", "texture", "drums" };
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "%slvl", lid[i]); std::snprintf(nm, sizeof nm, "%s Level", partName(i)); add(floatParam(id, nm, 0, 1, 0.75f)); }
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "%smute", lid[i]); std::snprintf(nm, sizeof nm, "%s Mute", partName(i)); add(boolParam(id, nm, false)); }
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "%slock", lid[i]); std::snprintf(nm, sizeof nm, "%s Lock", partName(i)); add(boolParam(id, nm, false)); }
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "%sdice", lid[i]); std::snprintf(nm, sizeof nm, "%s Dice", partName(i)); add(boolParam(id, nm, false)); }
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "%stone", lid[i]); std::snprintf(nm, sizeof nm, "%s Tone", partName(i)); add(floatParam(id, nm, 0, 1, 0.5f)); }
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "%slen", lid[i]); std::snprintf(nm, sizeof nm, "%s Length", partName(i)); add(floatParam(id, nm, 0, 1, 0.5f)); }
    for (int i = 0; i < 4; ++i) { std::snprintf(id, sizeof id, "%soct", lid[i]); std::snprintf(nm, sizeof nm, "%s Octave", partName(i)); add(intParam(id, nm, -2, 2, 0)); }
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "%secho", lid[i]); std::snprintf(nm, sizeof nm, "%s Echo", partName(i)); add(floatParam(id, nm, 0, 1, 0.2f)); }
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "%sspace", lid[i]); std::snprintf(nm, sizeof nm, "%s Space", partName(i)); add(floatParam(id, nm, 0, 1, 0.3f)); }
    add(floatParam("delaymix", "Delay Mix", 0, 1, 0.3f));
    add(choiceParam("delaytime", "Delay Time", { "1/16", "1/8", "1/8 Dot", "1/4", "1/8T", "1/4T" }, 2));
    add(floatParam("delayfb", "Delay Feedback", 0, 1, 0.45f));
    add(floatParam("reverbmix", "Reverb Mix", 0, 1, 0.35f));
    add(floatParam("reverbsize", "Reverb Size", 0, 1, 0.6f));
    add(floatParam("chorus", "Chorus", 0, 1, 0.2f));
    add(floatParam("crush", "Crush", 0, 1, 0.0f));
    add(floatParam("pump", "Pump", 0, 1, 0.0f));
    add(floatParam("wobble", "Wobble", 0, 1, 0.0f));
    add(floatParam("drive", "Drive", 0, 1, 0.15f));
    add(floatParam("lofi", "Lofi", 0, 1, 0.0f));
    ro(floatParam("infoname", "Idea", 0, 1, 0));
    ro(floatParam("infoseed", "Seed", 0, 1, 0));
    ro(floatParam("infokey", "Key Info", 0, 1, 0));
    ro(floatParam("infochords", "Chord Info", 0, 1, 0));
    for (int i = 0; i < kParts; ++i) { std::snprintf(id, sizeof id, "info%s", lid[i]); std::snprintf(nm, sizeof nm, "%s Info", partName(i)); ro(floatParam(id, nm, 0, 1, 0)); }
    for (int y = 0; y < kPixH; ++y)
        for (int x = 0; x < kPixW; ++x)
        {
            std::snprintf(id, sizeof id, "px%d_%d", x, y); std::snprintf(nm, sizeof nm, "Px %d %d", x, y);
            ro(intParam(id, nm, 0, 5, 0));
        }
}

} // namespace sb

#endif
