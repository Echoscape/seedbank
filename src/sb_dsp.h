// sb_dsp.h - Seedbank sound sources: 10 synth engines, a drum kit, and the master FX.
//
// SPDX-License-Identifier: MIT  (all DSP here is original; techniques are textbook:
// PolyBLEP oscillators, TPT state-variable filter, Karplus-Strong, Schroeder/Freeverb-style reverb)

#ifndef SB_DSP_H
#define SB_DSP_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sb {

constexpr float kPi = 3.14159265358979f;
inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float softclip(float x) { x = clampf(x, -3.0f, 3.0f); return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }
inline float fsin(float ph)   // sin(2*pi*ph), ph in [0,1)
{
    const float x = ph * 2.0f - 1.0f;
    float y = 4.0f * x - 4.0f * x * std::fabs(x);
    y = 0.225f * (y * std::fabs(y) - y) + y;
    return -y;
}
inline float wrap01(float x) { return x - std::floor(x); }
inline float mtof(float m) { return 440.0f * std::pow(2.0f, (m - 69.0f) / 12.0f); }
inline float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

struct Noise { uint32_t s = 0x9E3779B9u; inline float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(int32_t)s * (1.0f / 2147483648.0f); } };

struct Svf
{
    float ic1 = 0, ic2 = 0, a1 = 1, a2 = 0, a3 = 0, k = 1;
    void set(float hz, float q, float sr)
    {
        hz = clampf(hz, 16.0f, sr * 0.45f);
        const float g = std::tan(kPi * hz / sr);
        k = 1.0f / std::max(0.4f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline float lp(float x) { const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3; ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; return v2; }
    inline float bp(float x) { const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3; ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; return v1; }
    inline float hp(float x) { const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3; ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; return x - k * v1 - v2; }
    void clear() { ic1 = ic2 = 0; }
};

// ====================================================================== synth patch + voice
enum EngineId { eSub = 0, eFM, eAcid, eNoise, eVox, ePluck, eSaw, eAdd, eChip, e808, kNumEngines };
inline const char* engineName(int e)
{
    static const char* n[] = { "Analog", "FM", "Acid", "Noise", "Vox", "Pluck", "SuperSaw", "Additive", "Chip", "808" };
    return n[e < 0 ? 0 : (e >= kNumEngines ? kNumEngines - 1 : e)];
}

struct Patch
{
    int engine = eSub, wave = 0;
    float detune = 0.1f, osc2 = 0.0f, osc2Mix = 0.5f;
    float cutoff = 0.6f, res = 0.2f, fenv = 0.3f, fdec = 0.3f;
    float a = 0.005f, d = 0.3f, s = 0.6f, r = 0.25f;
    float fmRatio = 2.0f, fmIndex = 2.0f, fmDecay = 0.4f, fmFb = 0.0f;
    float vowelA = 0, vowelB = 2;
    float pluckDamp = 0.5f, pluckBright = 0.7f;
    float duty = 0.5f, drive = 0.0f, glide = 0.0f, vibDepth = 0.0f, vibRate = 5.0f;
    float level = 0.7f, width = 0.3f;
    int poly = 4;
};

struct Voice
{
    bool active = false; int note = -1; int age = 0;
    float hz = 220, targetHz = 220, vel = 1, pan = 0;
    float ph[5] = { 0, 0.13f, 0.37f, 0.61f, 0.83f }, mph = 0, mprev = 0, lfo = 0;
    float env = 0, fenvv = 0, ienv = 0, t = 0; int stage = 0; int gate = 0;
    float aInc = 0, dCoef = 0, rCoef = 0, fCoef = 0, iCoef = 0;
    float part[6] = { 0 }, pdec[6] = { 0 };
    Svf f, fv[3];
    std::vector<float> ks; int ksLen = 0, ksPos = 0; float ksLp = 0, ksFb = 0.99f, ksB = 0.5f;
    Patch pp;              // copy of the patch the note started with
    float strumWait = 0;   // samples before the note actually starts (strummed chords)
    Noise rng;

    void alloc(int n) { ks.assign((size_t)n, 0.0f); }

    void start(const Patch& p, int nt, float hzIn, float v, int gateSamples, float sr, bool legato, float panIn, float delaySamples)
    {
        const bool glideIt = legato && active && p.glide > 0.0f;
        note = nt; targetHz = hzIn; if (!glideIt) hz = hzIn;
        vel = v; gate = gateSamples; pan = panIn; strumWait = delaySamples; age = 0;
        if (!glideIt || stage == 0 || stage == 4)
        {
            stage = 1; t = 0;
            aInc = 1.0f / std::max(1.0f, p.a * sr);
            fenvv = 1; ienv = 1;
            if (p.engine == ePluck && !ks.empty())
            {
                ksLen = std::max(2, std::min((int)ks.size() - 1, (int)(sr / std::max(20.0f, hzIn))));
                ksPos = 0; ksLp = 0;
                const float bright = clampf(p.pluckBright, 0.05f, 1.0f);
                float lp = 0;
                for (int i = 0; i < ksLen; ++i) { lp += (rng.next() - lp) * bright; ks[(size_t)i] = lp * 1.4f; }
                ksB = 0.2f + 0.75f * bright;
                const float decay = 0.3f + 3.5f * (1.0f - p.pluckDamp);   // seconds to -60 dB
                ksFb = std::pow(0.001f, 1.0f / (decay * hzIn));
            }
            if (p.engine == eAdd)
                for (int k = 0; k < 6; ++k) { part[k] = 1; pdec[k] = std::exp(-1.0f / (std::max(0.05f, p.d * 2.5f / (1.0f + k * p.fmIndex * 0.4f)) * sr)); }
            if (!active) { f.clear(); for (auto& x : fv) x.clear(); }
        }
        dCoef = std::exp(-1.0f / (std::max(0.005f, p.d) * sr));
        rCoef = std::exp(-1.0f / (std::max(0.005f, p.r) * sr));
        fCoef = std::exp(-1.0f / (std::max(0.005f, p.fdec) * sr));
        iCoef = std::exp(-1.0f / (std::max(0.01f, p.fmDecay) * sr));
        active = true;
    }
    void release() { if (stage > 0 && stage < 4) stage = 4; gate = 0; }

    // Adds n samples into L/R. tone = -1..1 cutoff offset, lenMul scales decays (applied at start).
    void render(float* L, float* R, int n, const Patch& p, float sr, float tone, float amp)
    {
        if (!active) return;
        int i0 = 0;
        if (strumWait > 0) { const int w = std::min(n, (int)strumWait); strumWait -= (float)w; i0 = w; if (i0 >= n) return; }
        // per-chunk: glide, vibrato, filter
        if (p.glide > 0.0f) hz += (targetHz - hz) * std::min(1.0f, (float)n / (p.glide * sr + 1.0f));
        else hz = targetHz;
        lfo = wrap01(lfo + p.vibRate * (float)n / sr);
        const float vib = p.vibDepth > 0 ? std::pow(2.0f, p.vibDepth * 0.5f * fsin(lfo) / 12.0f) : 1.0f;
        float f0 = hz * vib;
        if (p.engine == e808) f0 *= 1.0f + 1.5f * std::exp(-t * 28.0f);
        const float cutN = clampf(p.cutoff + tone * 0.35f + p.fenv * fenvv * (0.5f + 0.5f * vel), 0.0f, 1.0f);
        const float cutHz = 40.0f * std::pow(450.0f, cutN);
        if (p.engine == eNoise) f.set(f0 * (p.wave == 1 ? 2.0f : 1.0f), 1.0f + p.res * 18.0f, sr);
        else f.set(std::max(cutHz, p.engine == eAcid ? 60.0f : 30.0f), 0.6f + p.res * (p.engine == eAcid ? 9.0f : 4.0f), sr);
        if (p.engine == eVox)
        {
            static const float F[5][3] = { { 800, 1150, 2900 }, { 400, 1600, 2700 }, { 350, 2300, 3000 }, { 450, 800, 2830 }, { 325, 700, 2530 } };
            const float m = clampf(t / std::max(0.05f, p.d), 0.0f, 1.0f);
            const float va = clampf(p.vowelA, 0, 4), vb = clampf(p.vowelB, 0, 4);
            const float v = va + (vb - va) * m;
            const int i = std::min(3, (int)v); const float fr = v - (float)i;
            for (int k = 0; k < 3; ++k) fv[k].set(F[i][k] + (F[i + 1][k] - F[i][k]) * fr, 6.0f + 4.0f * k, sr);
        }
        const float dt = f0 / sr;
        const float panL = 0.5f - 0.5f * pan, panR = 0.5f + 0.5f * pan;
        // 1) amp envelope for the chunk
        float eb[32]; int nEnd = n; bool ended = false;
        for (int i = i0; i < n; ++i)
        {
            switch (stage)
            {
                case 1: env += aInc; if (env >= 1.0f) { env = 1.0f; stage = 2; } break;
                case 2: env = p.s + (env - p.s) * dCoef; break;
                case 4: env *= rCoef; if (env < 1e-4f) { ended = true; } break;
                default: break;
            }
            if (ended) { nEnd = i; break; }
            if (gate > 0 && --gate == 0 && stage < 4) stage = 4;
            eb[i] = env;
        }
        fenvv *= std::pow(fCoef, (float)(n - i0));
        // 2) oscillator / engine into sb[]
        float sb[32];
        const int a0 = i0, a1 = nEnd;
        switch (p.engine)
        {
            case eSub: case eAcid:
            {
                const float d2b = dt * std::pow(2.0f, (p.osc2 + p.detune * 0.3f) / 12.0f);
                const int nosc = p.engine == eAcid ? 1 : 2;
                const float g0 = nosc == 1 ? 1.0f : 1.0f - p.osc2Mix * 0.5f, g1 = p.osc2Mix;
                const float dg = 1.0f + p.drive * 4.0f;
                for (int i = a0; i < a1; ++i)
                {
                    float o = 0;
                    for (int k = 0; k < nosc; ++k)
                    {
                        const float d2 = k == 0 ? dt : d2b;
                        float& q = ph[k]; q += d2; if (q >= 1.0f) q -= 1.0f;
                        float w;
                        switch (p.wave)
                        {
                            case 1: { w = q < 0.5f ? 1.0f : -1.0f; w += blep(q, d2); w -= blep(wrap01(q + 0.5f), d2); break; }
                            case 2: w = 1.0f - 4.0f * std::fabs(q - 0.5f); break;
                            case 3: w = fsin(q); break;
                            default: w = 2.0f * q - 1.0f - blep(q, d2); break;
                        }
                        o += w * (k == 0 ? g0 : g1);
                    }
                    if (p.drive > 0) o = softclip(o * dg);
                    float y = f.lp(o);
                    if (p.engine == eAcid) y = softclip(y * 1.6f);
                    sb[i] = y;
                }
                break;
            }
            case eFM:
            {
                const float mi = p.fmIndex * 0.16f, md = dt * p.fmRatio, fb = p.fmFb * 0.2f;
                for (int i = a0; i < a1; ++i)
                {
                    ienv *= iCoef;
                    mph += md; if (mph >= 1.0f) mph -= std::floor(mph);
                    const float mod = fsin(mph) * mi * (0.15f + 0.85f * ienv);
                    ph[0] += dt; if (ph[0] >= 1.0f) ph[0] -= 1.0f;
                    const float c = fsin(wrap01(ph[0] + mod + mprev * fb));
                    mprev = c; sb[i] = c * 0.8f;
                }
                break;
            }
            case eNoise:
            {
                const float g = (1.0f + p.res * 2.0f) * 0.9f;
                for (int i = a0; i < a1; ++i) sb[i] = f.bp(rng.next()) * g;
                break;
            }
            case eVox:
                for (int i = a0; i < a1; ++i)
                {
                    float& q = ph[0]; q += dt; if (q >= 1.0f) q -= 1.0f;
                    const float src = 2.0f * q - 1.0f - blep(q, dt);
                    sb[i] = (fv[0].bp(src) * 1.0f + fv[1].bp(src) * 0.7f + fv[2].bp(src) * 0.35f) * 1.6f;
                }
                break;
            case ePluck:
                for (int i = a0; i < a1; ++i)
                {
                    if (ksLen < 2) { sb[i] = 0; continue; }
                    const int j = ksPos; const int jn = j + 1 >= ksLen ? 0 : j + 1;
                    const float y = ks[(size_t)j];
                    ksLp = (y * ksB + ks[(size_t)jn] * (1.0f - ksB));
                    ks[(size_t)j] = ksLp * ksFb;
                    ksPos = jn; sb[i] = y;
                }
                break;
            case eSaw:
            {
                static const float sp[5] = { 0.0f, -1.0f, 1.0f, -0.45f, 0.45f };
                float dd[5]; for (int k = 0; k < 5; ++k) dd[k] = dt * (1.0f + sp[k] * p.detune * 0.03f);
                for (int i = a0; i < a1; ++i)
                {
                    float o = 0;
                    for (int k = 0; k < 5; ++k)
                    {
                        float& q = ph[k]; q += dd[k]; if (q >= 1.0f) q -= 1.0f;
                        o += 2.0f * q - 1.0f - blep(q, dd[k]);
                    }
                    sb[i] = f.lp(o * 0.32f);
                }
                break;
            }
            case eAdd:
            {
                float rr[6], gg[6], norm = 0, g = 1.0f;
                for (int k = 0; k < 6; ++k)
                {
                    rr[k] = dt * ((float)(k + 1) + p.fmFb * (float)(k * k) * 0.08f);
                    gg[k] = g * ((k & 1) ? p.osc2Mix : 1.0f); norm += gg[k]; g *= p.res * 0.9f + 0.05f;
                }
                const float nm = 1.3f / std::max(1.0f, norm);
                for (int i = a0; i < a1; ++i)
                {
                    float o = 0;
                    for (int k = 0; k < 6; ++k)
                    {
                        float& q = (k < 5) ? ph[k] : mph;
                        q += rr[k]; if (q >= 1.0f) q -= std::floor(q);
                        o += fsin(q) * gg[k] * part[k]; part[k] *= pdec[k];
                    }
                    sb[i] = o * nm;
                }
                break;
            }
            case eChip:
            {
                const float d2 = (p.wave == 1 && ((int)(t * 30.0f) & 1)) ? dt * 2.0f : dt;
                for (int i = a0; i < a1; ++i)
                {
                    float& q = ph[0]; q += d2; if (q >= 1.0f) q -= 1.0f;
                    float w = q < p.duty ? 1.0f : -1.0f;
                    const float e = std::max(0.05f, eb[i]);
                    w = std::floor(w * e * 7.0f + 0.5f) / 7.0f;
                    sb[i] = w * 0.45f / e;
                }
                break;
            }
            case e808:
            {
                const float g = 1.2f + p.drive * 5.0f;
                for (int i = a0; i < a1; ++i) { float& q = ph[0]; q += dt; if (q >= 1.0f) q -= 1.0f; sb[i] = softclip(fsin(q) * g) * 0.85f; }
                break;
            }
            default: for (int i = a0; i < a1; ++i) sb[i] = 0; break;
        }
        // 3) out
        const float va = vel * amp;
        for (int i = a0; i < a1; ++i) { const float o = sb[i] * eb[i] * va; L[i] += o * panL; R[i] += o * panR; }
        t += (float)(a1 - a0) / sr;
        if (ended) { active = false; stage = 0; env = 0; }
    }
};

// ====================================================================== drums
struct DrumKit
{
    float kickTune = 50, kickDecay = 0.4f, kickDrive = 0.2f, kickClick = 0.5f;
    int snareType = 0; float snareTone = 200, snareDecay = 0.18f;
    float hatDecay = 0.05f, hatTone = 0.6f; int percType = 0; float percTune = 600;
    float crushy = 0.0f;
};

struct Drums
{
    enum { Kick = 0, Snare, Clap, HatC, HatO, Perc, Rim, kNum };
    struct V { float env = 0, dec = 0.999f, ph = 0, ph2 = 0, t = 0, vel = 0, aux = 0; Svf f; bool on = false; } v[kNum];
    Noise rng;
    float sr = 44100;

    void trigger(int id, float vel, const DrumKit& k)
    {
        if (id < 0 || id >= kNum) return;
        V& d = v[id]; d.on = true; d.env = 1; d.t = 0; d.vel = vel; d.ph = 0; d.ph2 = 0; d.aux = 1;
        switch (id)
        {
            case Kick: d.dec = std::exp(-1.0f / (k.kickDecay * sr)); break;
            case Snare: d.dec = std::exp(-1.0f / (k.snareDecay * sr)); d.f.set(1800.0f, 0.8f, sr); break;
            case Clap: d.dec = std::exp(-1.0f / (0.16f * sr)); d.f.set(1300.0f, 1.6f, sr); break;
            case HatC: d.dec = std::exp(-1.0f / (k.hatDecay * sr)); d.f.set(6000.0f + 5000.0f * k.hatTone, 0.9f, sr); v[HatO].env *= 0.05f; break;
            case HatO: d.dec = std::exp(-1.0f / ((k.hatDecay * 6.0f + 0.12f) * sr)); d.f.set(6000.0f + 5000.0f * k.hatTone, 0.9f, sr); break;
            case Perc: d.dec = std::exp(-1.0f / ((k.percType == 1 ? 0.25f : 0.09f) * sr)); d.f.set(k.percTune * 2.2f, 4.0f, sr); break;
            case Rim: d.dec = std::exp(-1.0f / (0.035f * sr)); d.f.set(1700.0f, 6.0f, sr); break;
        }
    }
    // L/R output; returns nothing. Mono-ish kit with hats/perc slightly panned.
    void render(float* L, float* R, int n, const DrumKit& k, float amp)
    {
        for (int id = 0; id < kNum; ++id)
        {
            V& d = v[id]; if (!d.on) continue;
            const float pan = id == HatC || id == HatO ? 0.25f : (id == Perc ? -0.3f : (id == Rim ? 0.2f : 0.0f));
            const float gl = (0.5f - 0.5f * pan) * amp * d.vel, gr = (0.5f + 0.5f * pan) * amp * d.vel;
            for (int i = 0; i < n; ++i)
            {
                float s = 0;
                switch (id)
                {
                    case Kick:
                    {
                        const float f0 = k.kickTune * (1.0f + 3.5f * std::exp(-d.t * 35.0f));
                        d.ph += f0 / sr; if (d.ph >= 1.0f) d.ph -= 1.0f;
                        s = softclip(fsin(d.ph) * (1.3f + k.kickDrive * 4.0f)) * d.env;
                        if (d.t < 0.004f) s += rng.next() * k.kickClick * 0.6f * (1.0f - d.t / 0.004f);
                        s *= 0.95f;
                        break;
                    }
                    case Snare:
                    {
                        d.ph += k.snareTone / sr; if (d.ph >= 1.0f) d.ph -= 1.0f;
                        const float tone = fsin(d.ph) * std::exp(-d.t * 40.0f) * 0.6f;
                        s = (d.f.bp(rng.next()) * 1.3f + rng.next() * 0.25f) * d.env + tone;
                        s *= 0.75f;
                        break;
                    }
                    case Clap:
                    {
                        // three quick bursts then the tail
                        const float tm = d.t * 1000.0f;
                        const float burst = tm < 30.0f ? std::exp(-std::fmod(tm, 10.0f) * 0.35f) : d.env;
                        s = d.f.bp(rng.next()) * burst * 1.9f;
                        break;
                    }
                    case HatC: case HatO: s = d.f.hp(rng.next()) * d.env * 0.5f; break;
                    case Perc:
                    {
                        if (k.percType == 1)   // cowbell: two detuned squares
                        {
                            d.ph += 540.0f / sr; d.ph2 += 800.0f / sr; d.ph -= std::floor(d.ph); d.ph2 -= std::floor(d.ph2);
                            s = d.f.bp((d.ph < 0.5f ? 1.0f : -1.0f) + (d.ph2 < 0.5f ? 1.0f : -1.0f)) * d.env * 0.6f;
                        }
                        else if (k.percType == 2)   // wood / conga: pitched sine blip
                        {
                            d.ph += k.percTune * (1.0f + 0.6f * std::exp(-d.t * 60.0f)) / sr; d.ph -= std::floor(d.ph);
                            s = fsin(d.ph) * d.env * 0.7f;
                        }
                        else   // FM blip
                        {
                            d.ph2 += k.percTune * 1.41f / sr; d.ph2 -= std::floor(d.ph2);
                            d.ph = wrap01(d.ph + k.percTune / sr);
                            s = fsin(wrap01(d.ph + fsin(d.ph2) * 0.4f * d.env)) * d.env * 0.6f;
                        }
                        break;
                    }
                    case Rim: s = d.f.bp(rng.next() + (d.t < 0.001f ? 1.0f : 0.0f)) * d.env * 2.0f; break;
                }
                d.env *= d.dec; d.t += 1.0f / sr;
                L[i] += s * gl; R[i] += s * gr;
            }
            if (d.env < 1e-4f) d.on = false;
        }
    }
};

// ====================================================================== master FX pieces
struct Comb { std::vector<float> b; int i = 0; float st = 0;
    inline float tick(float x, float fb, float damp) { const float y = b[(size_t)i]; st = y * (1 - damp) + st * damp; b[(size_t)i] = x + st * fb; if (++i >= (int)b.size()) i = 0; return y; } };
struct Allp { std::vector<float> b; int i = 0;
    inline float tick(float x) { const float y = b[(size_t)i]; b[(size_t)i] = x + y * 0.5f; if (++i >= (int)b.size()) i = 0; return y - x; } };

struct Reverb
{
    Comb c[2][4]; Allp a[2][2];
    void prepare(float sr)
    {
        static const int cl[4] = { 1116, 1188, 1277, 1356 }, al[2] = { 556, 441 };
        const float s = sr / 44100.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < 4; ++i) { c[ch][i].b.assign((size_t)std::max(8, (int)((cl[i] + ch * 23) * s)), 0.0f); c[ch][i].i = 0; c[ch][i].st = 0; }
            for (int i = 0; i < 2; ++i) { a[ch][i].b.assign((size_t)std::max(8, (int)((al[i] + ch * 23) * s)), 0.0f); a[ch][i].i = 0; }
        }
    }
    inline void tick(float inL, float inR, float fb, float damp, float& oL, float& oR)
    {
        float l = 0, r = 0;
        for (int i = 0; i < 4; ++i) { l += c[0][i].tick(inL, fb, damp); r += c[1][i].tick(inR, fb, damp); }
        for (int i = 0; i < 2; ++i) { l = a[0][i].tick(l); r = a[1][i].tick(r); }
        oL = l; oR = r;
    }
};

// Circular stereo buffer with fractional reads (delay, chorus, wobble).
struct Ring
{
    std::vector<float> L, R; int mask = 0; int64_t w = 0;
    void prepare(int minLen) { int n = 1; while (n < minLen) n <<= 1; L.assign((size_t)n, 0.0f); R.assign((size_t)n, 0.0f); mask = n - 1; w = 0; }
    inline void push(float l, float r) { L[(size_t)(w & mask)] = l; R[(size_t)(w & mask)] = r; ++w; }
    inline float rd(const std::vector<float>& b, double d) const
    {
        const double pos = (double)(w - 1) - d; const double fl = std::floor(pos); const int64_t i = (int64_t)fl; const float fr = (float)(pos - fl);
        const float a = b[(size_t)(i & mask)], c = b[(size_t)((i + 1) & mask)]; return a + (c - a) * fr;
    }
};

} // namespace sb

#endif
