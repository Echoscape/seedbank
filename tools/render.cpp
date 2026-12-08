// render.cpp - offline harness: generates ideas straight from the engine (no host) and writes WAVs.
//   render <genre 1-11> <seed hex> out.wav [bars] [bpm]
// Prints the idea (key, chords, parts) and the CPU time per second of audio.
#include "mpc_plugin.h"
#include "../src/sb_params.h"
#include "../src/sb_engine.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace sb;
int main(int argc, char** argv)
{
    if (argc < 4) { std::printf("usage: render <genre> <seedhex> out.wav [bars] [bpm]\n"); return 1; }
    const int genre = std::atoi(argv[1]); const uint32_t seed = (uint32_t)std::strtoul(argv[2], nullptr, 16);
    const int bars = argc > 4 ? std::atoi(argv[4]) : 8;
    Seeds S; bool none[kParts] = { false }; freshSeeds(S, seed, genre, none, false);
    Idea* I = new Idea(); generate(S, *I, false, 0, 0);
    { Engine* scratch = new Engine(); scratch->prepare(22050); normalizeIdea(*I, *scratch, 22050.0f); delete scratch; }
    // default bpm per genre
    static const double gb[12] = { 120, 150, 85, 90, 118, 150, 140, 150, 105, 80, 120, 92 };
    const double bpm = argc > 5 ? std::atof(argv[5]) : gb[genre];
    float pv[kNumParams]; for (int i = 0; i < kNumParams; ++i) pv[i] = 0;
    pv[kVolume] = 0.5f; pv[kPlay] = 1; pv[kRun] = 0; pv[kPads] = 0; pv[kLatch] = 1; pv[kDensity] = 0.5f; pv[kDrumsOn] = 1;
    for (int p = 0; p < kParts; ++p) { pv[kLevelBase + p] = 0.75f; pv[kToneBase + p] = 0.5f; pv[kLengthBase + p] = 0.5f; pv[kEchoBase + p] = I->fx.echo[p]; pv[kSpaceBase + p] = I->fx.space[p]; }
    const FxSet& f = I->fx;
    pv[kDelayMix] = f.delayMix; pv[kDelayTime] = (float)f.delayTime; pv[kDelayFb] = f.delayFb; pv[kReverbMix] = f.reverbMix; pv[kReverbSize] = f.reverbSize;
    pv[kChorus] = f.chorus; pv[kCrush] = f.crush; pv[kPump] = f.pump; pv[kWobble] = f.wobble; pv[kDrive] = f.drive; pv[kLofi] = f.lofi; pv[kSwing] = f.swing;
    for (int a = 6; a < argc; ++a) { int i; float v; if (std::sscanf(argv[a], "%d=%f", &i, &v) == 2) pv[i] = v; }
    std::printf("%-12s %08X  %-26s %-14s %s\n", genreName(genre), seed, I->name.c_str(), I->keyText.c_str(), I->chordText.c_str());
    for (int p = 0; p < kParts; ++p) std::printf("   %-8s %-9s %-12s ev=%zu\n", partName(p), I->part[p].on ? (p == 4 ? "Kit" : engineName(I->part[p].patch.engine)) : "off", I->part[p].patName.c_str(), I->part[p].ev.size());
    std::printf("   fx: dly %.2f rev %.2f cho %.2f crush %.2f pump %.2f wob %.2f drv %.2f lofi %.2f swing %.2f\n", f.delayMix, f.reverbMix, f.chorus, f.crush, f.pump, f.wobble, f.drive, f.lofi, f.swing);
    const int sr = 44100, B = 256;
    Engine* E = new Engine(); E->prepare(sr); E->idea.store(I);
    const int total = (int)(bars * 4 * 60.0 / bpm * sr);
    std::vector<float> ol(total), orr(total);
    float a[B], b[B]; double ppq = 0; double peak = 0, sum = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (int pos = 0; pos < total; pos += B)
    {
        const int n = std::min(B, total - pos);
        for (int i = 0; i < n; ++i) a[i] = b[i] = 0;
        E->process(a, b, n, pv, bpm, ppq, true, nullptr, 0);
        ppq += n * bpm / 60.0 / sr;
        for (int i = 0; i < n; ++i) { ol[pos + i] = a[i]; orr[pos + i] = b[i]; peak = std::max(peak, (double)std::max(std::fabs(a[i]), std::fabs(b[i]))); sum += a[i] * a[i]; }
    }
    const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("   peak %.1f dBFS  rms %.1f dBFS  cpu %.2f%% of realtime\n", 20 * std::log10(peak + 1e-9), 10 * std::log10(sum / total + 1e-12), el / (total / (double)sr) * 100);
    FILE* fo = std::fopen(argv[3], "wb"); const uint32_t N = (uint32_t)total;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, fo); }; auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, fo); };
    std::fwrite("RIFF", 1, 4, fo); w32(36 + N * 4); std::fwrite("WAVEfmt ", 1, 8, fo); w32(16); w16(1); w16(2); w32(sr); w32(sr * 4); w16(4); w16(16); std::fwrite("data", 1, 4, fo); w32(N * 4);
    for (uint32_t i = 0; i < N; ++i) { int16_t x = (int16_t)(ol[i] * 32767), y = (int16_t)(orr[i] * 32767); std::fwrite(&x, 2, 1, fo); std::fwrite(&y, 2, 1, fo); }
    std::fclose(fo);
    return 0;
}
