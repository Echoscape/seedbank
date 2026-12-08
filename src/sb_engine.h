// sb_engine.h - Seedbank realtime engine: plays the current Idea in sync with the MPC.
//
// SPDX-License-Identifier: MIT
//
// SIGNAL FLOW
//   per 32-sample chunk: work out the beat (MPC transport, or an internal clock) -> fire every
//   pattern event in the window (density gate, swing, chord + pad transpose resolved now)
//   -> voices (lead 2, chords 6, bass 2, texture 3 + drum kit) -> per-part level / mute
//   -> sends: echo (ping-pong delay) and space (reverb)
//   synth parts -> pump (sidechain-style duck on the beat) ; + drums ; + delay + reverb returns
//   -> chorus -> drive -> crush -> lofi -> wobble (tape) -> Volume -> safety clip
// The worker thread swaps in new Ideas through `idea` and reads the visual feed (notes, levels,
// scope, playhead) to draw the pixel screen.

#ifndef SB_ENGINE_H
#define SB_ENGINE_H

#include "sb_gen.h"

#include <atomic>

namespace sb {

inline float safeclip(float x)
{
    const float a = std::fabs(x);
    if (a <= 0.8f) return x;
    const float y = std::min(1.0f, 0.8f + 0.2f * softclip((a - 0.8f) * 5.0f));
    return x < 0 ? -y : y;
}

class Engine
{
public:
    static constexpr int kVoices[4] = { 2, 6, 2, 3 };
    std::atomic<const Idea*> idea{ nullptr };
    std::atomic<uint32_t> blockCount{ 0 };
    std::atomic<bool> inProcess{ false };
    // visual feed (single producer: audio thread; single consumer: worker)
    struct NoteEv { uint8_t part, pitch, vel; };
    NoteEv ring[256]; std::atomic<uint32_t> ringW{ 0 };
    std::atomic<float> level[kParts];
    std::atomic<float> tickPos{ 0 }; std::atomic<bool> running{ false };
    std::atomic<int> transposeOut{ 0 };
    float scope[256] = { 0 }; std::atomic<uint32_t> scopeW{ 0 };

    Engine() { for (auto& l : level) l.store(0); }

    void prepare(double sr)
    {
        sr_ = (float)sr; drums_.sr = sr_;
        const int ksN = (int)(sr / 20.0) + 4;
        for (int p = 0; p < 4; ++p) for (int v = 0; v < 6; ++v) voices_[p][v].alloc(p == 2 ? 4 : ksN);
        delay_.prepare((int)(sr * 3.0)); chorus_.prepare((int)(sr * 0.06)); wob_.prepare((int)(sr * 0.06));
        reverb_.prepare(sr_);
        reset();
    }
    void reset()
    {
        for (auto& pv : voices_) for (auto& v : pv) { v.active = false; v.stage = 0; v.env = 0; }
        for (auto& d : drums_.v) d.on = false;
        std::fill(delay_.L.begin(), delay_.L.end(), 0.0f); std::fill(delay_.R.begin(), delay_.R.end(), 0.0f);
        std::fill(chorus_.L.begin(), chorus_.L.end(), 0.0f); std::fill(chorus_.R.begin(), chorus_.R.end(), 0.0f);
        std::fill(wob_.L.begin(), wob_.L.end(), 0.0f); std::fill(wob_.R.begin(), wob_.R.end(), 0.0f);
        reverb_.prepare(sr_);
        haveT_ = false; wasRunning_ = false; dlp_[0] = dlp_[1] = 0; lofiZ_[0] = lofiZ_[1] = 0; crushCnt_ = 0;
    }

    void noteOn(int note)
    {
        if (note < 0 || note > 127) return;
        if (!held_[note]) { held_[note] = true; ++heldCount_; }
        padPc_ = note % 12;
        if (heldCount_ == 1 && runMode_ == 2 && !playingNow_) { internalBeat_ = 0; haveT_ = false; }
    }
    void noteOff(int note)
    {
        if (note < 0 || note > 127 || !held_[note]) return;
        held_[note] = false; --heldCount_;
        if (heldCount_ <= 0) { heldCount_ = 0; if (!latch_) padPc_ = -1; }
    }

    void process(float* L, float* R, int n, const float* pv, double bpm, double ppq, bool playing, const mpc::MidiEvent* midi, int nMidi)
    {
        inProcess.store(true); blockCount.fetch_add(1);
        const Idea* I = idea.load();
        runMode_ = (int)std::lround(pv[kRun]); latch_ = pv[kLatch] >= 0.5f; playingNow_ = playing;
        for (int i = 0; i < nMidi; ++i)
        {
            const uint8_t st = midi[i].data[0] & 0xF0;
            if (st == 0x90 && midi[i].data[2] > 0) noteOn(midi[i].data[1]);
            else if (st == 0x80 || (st == 0x90 && midi[i].data[2] == 0)) noteOff(midi[i].data[1]);
            else if (st == 0xB0 && (midi[i].data[1] == 123 || midi[i].data[1] == 120))
            {
                for (int k = 0; k < 128; ++k) held_[k] = false;
                heldCount_ = 0; if (!latch_) padPc_ = -1;
                for (auto& pvv : voices_) for (auto& v : pvv) v.release();
            }
        }
        if (pv[kPads] >= 0.5f) padPc_ = -1;
        bpm = std::max(30.0, std::min(300.0, bpm));
        spb_ = sr_ * 60.0 / bpm;
        prepareParts(I, pv);
        for (int off = 0; off < n; off += 32)
        {
            const int m = std::min(32, n - off);
            chunk(I, L + off, R + off, m, ppq + off / spb_, playing, pv);
        }
        inProcess.store(false);
    }

private:
    Voice voices_[4][6];
    Drums drums_;
    Ring delay_, chorus_, wob_;
    Reverb reverb_;
    float sr_ = 44100; double spb_ = 22050;
    bool held_[128] = { false }; int heldCount_ = 0, padPc_ = -1, runMode_ = 0; bool latch_ = true, playingNow_ = false;
    double internalBeat_ = 0, lastT1_ = 0; bool haveT_ = false, wasRunning_ = false;
    int age_ = 0;
    // per-block part settings
    float lvl_[kParts] = { 0 }, echo_[kParts] = { 0 }, space_[kParts] = { 0 }, tone_[kParts] = { 0 }, lenMul_[kParts] = { 1, 1, 1, 1, 1 };
    int oct_[4] = { 0 }; bool on_[kParts] = { false };
    DrumKit kit_;
    float dlp_[2] = { 0, 0 }, lofiZ_[2] = { 0, 0 }, crushHold_[2] = { 0, 0 }; int crushCnt_ = 0;
    float chLfo_ = 0, wobLfo_ = 0, wobLfo2_ = 0; double delaySm_ = -1;
    float meter_[kParts] = { 0 };
    float buf_[kParts][2][32];

    void prepareParts(const Idea* I, const float* pv)
    {
        for (int p = 0; p < kParts; ++p)
        {
            const bool mute = pv[kMuteBase + p] >= 0.5f;
            on_[p] = I && I->part[p].on && !mute && (p != 4 || pv[kDrumsOn] >= 0.5f);
            lvl_[p] = pv[kLevelBase + p] * 1.33f;
            echo_[p] = pv[kEchoBase + p]; space_[p] = pv[kSpaceBase + p];
            tone_[p] = (pv[kToneBase + p] - 0.5f) * 2.0f;
            lenMul_[p] = std::pow(2.0f, (pv[kLengthBase + p] - 0.5f) * 3.0f);
            if (p < 4) oct_[p] = (int)std::lround(pv[kOctBase + p]);
        }
        if (I)
        {
            kit_ = I->kit;
            const float lm = lenMul_[4], tn = tone_[4];
            kit_.kickDecay *= lm; kit_.snareDecay *= lm; kit_.hatDecay *= lm;
            kit_.hatTone = clampf(kit_.hatTone + tn * 0.4f, 0.0f, 1.0f); kit_.kickTune *= std::pow(2.0f, tn * 0.25f); kit_.snareTone *= std::pow(2.0f, tn * 0.4f);
        }
    }

    int resolve(const Idea& I, int part, const Ev& e, int absTick, int transpose, int* out)
    {
        const Chord& ch = I.chords[chordAt(I, absTick)];
        const Part& P = I.part[part];
        const int octs = (part < 4 ? oct_[part] : 0);
        int n = 0;
        switch (e.kind)
        {
            case kTone:
            {
                const int nt = std::max(1, ch.nTones);
                const int a = std::max(0, (int)e.a);
                out[n++] = ch.rootMidi + ch.iv[a % nt] + 12 * (a / nt) + 12 * (P.baseOct - 3 + e.oct + octs) + transpose;
                break;
            }
            case kDeg:
            {
                const int d = e.a; const int q = d >= 0 ? d / 7 : -((-d + 6) / 7); const int r = d - q * 7;
                out[n++] = 12 * (P.baseOct + 1) + I.root + I.sc[r] + 12 * (q + e.oct + octs) + transpose;
                break;
            }
            case kRoot:
            {
                const int add = e.a == 1 ? ch.iv[2] : (e.a == 2 ? 12 : 0);
                out[n++] = (ch.rootMidi % 12) + 12 * (P.baseOct + 1 + e.oct + octs) + add + transpose;
                break;
            }
            case kAll:
                for (int k = 0; k < ch.nVoiced && n < 5; ++k) out[n++] = ch.voiced[k] + 12 * octs + transpose;
                break;
            default: break;
        }
        for (int k = 0; k < n; ++k) { while (out[k] < 24) out[k] += 12; while (out[k] > 108) out[k] -= 12; }
        return n;
    }

    void pushNote(int part, int pitch, int vel)
    {
        const uint32_t w = ringW.load(std::memory_order_relaxed);
        ring[w & 255] = { (uint8_t)part, (uint8_t)pitch, (uint8_t)vel };
        ringW.store(w + 1, std::memory_order_release);
    }

    void trigger(const Idea& I, int part, const Ev& e, int absTick, int transpose, int sampleDelay)
    {
        if (part == 4) { (void)I; drums_.trigger(e.a, e.vel / 127.0f, kit_); pushNote(4, 36 + e.a * 4, e.vel); return; }
        int notes[6]; const int nn = resolve(I, part, e, absTick, transpose, notes);
        const Part& P = I.part[part];
        const float vel = e.vel / 127.0f;
        const int gate = std::max(16, (int)(e.len * (spb_ / kTPB) * lenMul_[part])) + sampleDelay;
        Patch pp = P.patch;
        pp.d *= lenMul_[part]; pp.r *= std::sqrt(lenMul_[part]);
        if (pp.engine == ePluck) pp.pluckDamp = clampf(1.0f - (1.0f - pp.pluckDamp) * lenMul_[part], 0.0f, 1.0f);
        const int nv = kVoices[part];
        for (int k = 0; k < nn; ++k)
        {
            Voice* v = nullptr;
            if (pp.poly <= 1 || nv <= 2)
            {
                // mono-ish parts: reuse the playing voice for slides, else the other one
                if (part == 2 || pp.poly <= 1)
                {
                    Voice& a = voices_[part][0]; Voice& b = voices_[part][1];
                    const bool slide = (e.flags & 1) && a.active && a.stage != 4;
                    if (slide) { a.pp = pp; a.start(pp, notes[k], mtof((float)notes[k]), vel, gate, sr_, true, 0.0f, 0); pushNote(part, notes[k], e.vel); continue; }
                    if (a.active && a.stage != 4) { a.release(); std::swap(a, b); }
                    v = &voices_[part][0];
                }
            }
            if (!v)
            {
                int best = 0, bestAge = -1;
                for (int i = 0; i < nv; ++i) { Voice& c = voices_[part][i]; if (!c.active) { best = i; bestAge = 1 << 30; break; } const int ag = age_ - c.age; if (ag > bestAge) { bestAge = ag; best = i; } }
                v = &voices_[part][best];
            }
            const float pan = nn > 1 ? ((float)k / (float)(nn - 1) - 0.5f) * 2.0f * pp.width : (part == 0 ? 0.1f : (part == 3 ? -0.15f : 0.0f));
            const float strum = P.strumMs * 0.001f * sr_ * (float)k + (float)sampleDelay;
            v->pp = pp;
            v->start(pp, notes[k], mtof((float)notes[k]), vel * ((e.flags & 2) ? 1.0f : 0.92f), gate + (int)strum, sr_, false, pan, strum);
            v->age = ++age_;
            pushNote(part, notes[k], e.vel);
        }
    }

    void chunk(const Idea* I, float* L, float* R, int m, double hostBeat, bool playing, const float* pv)
    {
        const bool play = pv[kPlay] >= 0.5f;
        bool run = false; double b0;
        switch (runMode_)
        {
            case 1: run = play && playing; b0 = hostBeat; break;
            case 2: run = play && heldCount_ > 0; b0 = playing ? hostBeat : internalBeat_; break;
            default: run = play; b0 = playing ? hostBeat : internalBeat_; break;
        }
        const double db = m / spb_;
        internalBeat_ = b0 + db;
        if (!run && wasRunning_) for (auto& pvv : voices_) for (auto& v : pvv) v.release();
        wasRunning_ = run; running.store(run, std::memory_order_relaxed);

        const int transpose = (I && padPc_ >= 0 ? ((padPc_ - I->root + 18) % 12) - 6 : 0) + (int)std::lround(pv[kKeyShift]);
        transposeOut.store(transpose, std::memory_order_relaxed);
        // ---- sequencer
        if (run && I)
        {
            double t0 = b0 * kTPB; const double t1 = (b0 + db) * kTPB;
            if (haveT_ && std::fabs(t0 - lastT1_) < 1.0) t0 = lastT1_;
            haveT_ = true; lastT1_ = t1;
            tickPos.store((float)t0, std::memory_order_relaxed);
            const float dens = pv[kDensity];
            const double sw = pv[kSwing] * 3.0;
            for (int p = 0; p < kParts; ++p)
            {
                if (!on_[p]) continue;
                const Part& P = I->part[p];
                const double Lp = (double)std::max(1, P.loop);
                for (const Ev& e : P.ev)
                {
                    if (e.prio > dens + 1e-6f) continue;
                    const double et = e.tick + ((e.tick % 12) == 6 ? sw : 0.0);
                    const double k = std::ceil((t0 - et) / Lp - 1e-9);
                    const double occ = et + k * Lp;
                    if (occ >= t0 && occ < t1)
                    {
                        const int absTick = (int)std::floor(occ);
                        const int delay = (int)((occ - t0) / kTPB * spb_);
                        trigger(*I, p, e, absTick, transpose, std::min(delay, m - 1));
                    }
                }
            }
        }
        else haveT_ = false;

        // ---- voices into part buffers
        for (int p = 0; p < kParts; ++p) { std::fill(buf_[p][0], buf_[p][0] + m, 0.0f); std::fill(buf_[p][1], buf_[p][1] + m, 0.0f); }
        for (int p = 0; p < 4; ++p)
            for (int v = 0; v < kVoices[p]; ++v)
            {
                Voice& vo = voices_[p][v];
                if (vo.active) vo.render(buf_[p][0], buf_[p][1], m, vo.pp, sr_, tone_[p], vo.pp.level);
            }
        if (I) drums_.render(buf_[4][0], buf_[4][1], m, kit_, 0.9f * I->kitGain);

        // ---- mix, sends, master FX
        const float pump = pv[kPump], chorus = pv[kChorus], crush = pv[kCrush], wobble = pv[kWobble], drive = pv[kDrive], lofi = pv[kLofi];
        const float dMix = pv[kDelayMix], dFb = std::min(0.9f, pv[kDelayFb] * 0.95f), rMix = pv[kReverbMix];
        const float rFb = 0.74f + 0.24f * pv[kReverbSize];
        const double dTarget = std::min((double)delay_.mask - 4.0, delayBeats((int)std::lround(pv[kDelayTime])) * spb_);
        if (delaySm_ < 0) delaySm_ = dTarget;
        float pumpG = 1.0f;
        if (run && pump > 0.0f)
        {
            const double ph = b0 - std::floor(b0);
            const float x = (float)std::min(1.0, ph / 0.55);
            pumpG = 1.0f - pump * 0.85f * (1.0f - x * x);
        }
        const float lofiA = 1.0f - std::exp(-2.0f * kPi * (18000.0f * std::pow(1500.0f / 18000.0f, lofi)) / sr_);
        const float crushSteps = std::pow(2.0f, 15.0f - crush * 11.0f);
        const int crushHoldN = 1 + (int)(crush * crush * 10.0f);
        const float driveG = 1.0f + drive * 3.0f;
        for (int p = 0; p < kParts; ++p)
        {
            float pk = 0;
            for (int i = 0; i < m; ++i) pk = std::max(pk, std::fabs(buf_[p][0][i]) + std::fabs(buf_[p][1][i]));
            meter_[p] = std::max(pk * lvl_[p], meter_[p] * 0.93f);
            level[p].store(meter_[p], std::memory_order_relaxed);
        }
        for (int i = 0; i < m; ++i)
        {
            float sl = 0, sr = 0, eL = 0, eR = 0, vL = 0, vR = 0;
            for (int p = 0; p < 4; ++p)
            {
                const float a = buf_[p][0][i] * lvl_[p], b = buf_[p][1][i] * lvl_[p];
                sl += a; sr += b; eL += a * echo_[p]; eR += b * echo_[p]; vL += a * space_[p]; vR += b * space_[p];
            }
            const float dl = buf_[4][0][i] * lvl_[4], dr = buf_[4][1][i] * lvl_[4];
            eL += dl * echo_[4]; eR += dr * echo_[4]; vL += dl * space_[4]; vR += dr * space_[4];
            // delay (ping-pong)
            delaySm_ += (dTarget - delaySm_) * 0.0005;
            const float yl = delay_.rd(delay_.L, delaySm_), yr = delay_.rd(delay_.R, delaySm_);
            dlp_[0] += (yl - dlp_[0]) * 0.35f; dlp_[1] += (yr - dlp_[1]) * 0.35f;
            delay_.push((eL + eR) * 0.5f + dlp_[1] * dFb, dlp_[0] * dFb);
            // reverb
            float rl, rr; reverb_.tick(vL * 0.12f, vR * 0.12f, rFb, 0.3f, rl, rr);
            float ol = sl * pumpG + dl + (yl * dMix * 1.2f) * (0.4f + 0.6f * pumpG) + rl * rMix * 1.4f;
            float orr = sr * pumpG + dr + (yr * dMix * 1.2f) * (0.4f + 0.6f * pumpG) + rr * rMix * 1.4f;
            // chorus
            if (chorus > 0.001f)
            {
                chLfo_ = wrap01(chLfo_ + 0.35f / sr_);
                chorus_.push(ol, orr);
                const float dL = (0.011f + 0.004f * fsin(chLfo_)) * sr_, dR = (0.011f + 0.004f * fsin(wrap01(chLfo_ + 0.25f))) * sr_;
                const float cl = chorus_.rd(chorus_.L, dL), cr = chorus_.rd(chorus_.R, dR);
                ol += (cl - ol) * chorus * 0.5f; orr += (cr - orr) * chorus * 0.5f;
            }
            // drive
            if (drive > 0.001f) { ol = softclip(ol * driveG) / std::sqrt(driveG); orr = softclip(orr * driveG) / std::sqrt(driveG); }
            // crush
            if (crush > 0.001f)
            {
                if (++crushCnt_ >= crushHoldN) { crushCnt_ = 0; crushHold_[0] = std::round(ol * crushSteps) / crushSteps; crushHold_[1] = std::round(orr * crushSteps) / crushSteps; }
                ol = crushHold_[0]; orr = crushHold_[1];
            }
            // lofi
            if (lofi > 0.001f) { lofiZ_[0] += (ol - lofiZ_[0]) * lofiA; lofiZ_[1] += (orr - lofiZ_[1]) * lofiA; ol = lofiZ_[0]; orr = lofiZ_[1]; }
            // wobble
            if (wobble > 0.001f)
            {
                wobLfo_ = wrap01(wobLfo_ + 0.55f / sr_); wobLfo2_ = wrap01(wobLfo2_ + 4.7f / sr_);
                wob_.push(ol, orr);
                const float d = (0.008f + wobble * (0.0035f * fsin(wobLfo_) + 0.0006f * fsin(wobLfo2_))) * sr_;
                ol = wob_.rd(wob_.L, d); orr = wob_.rd(wob_.R, d);
            }
            const float vol = pv[kVolume] * 2.0f;
            L[i] = safeclip(ol * vol); R[i] = safeclip(orr * vol);
            if ((i & 7) == 0) { const uint32_t w = scopeW.load(std::memory_order_relaxed); scope[w & 255] = (L[i] + R[i]) * 0.5f; scopeW.store(w + 1, std::memory_order_relaxed); }
        }
    }
};


// Loudness-match the five parts of a fresh idea: renders each part alone (dry, no FX) for up to
// two bars on a scratch engine and scales its patch level toward a per-role target, never
// letting a part's peak go over -6 dBFS. Worker thread only (uses a private Engine).
inline void normalizeIdea(Idea& I, Engine& scratch, float scratchSr)
{
    static const float targetDb[kParts] = { -18.0f, -19.0f, -17.5f, -21.0f, -15.5f };
    std::vector<float> pv((size_t)kNumParams, 0.0f);
    pv[kVolume] = 0.5f; pv[kPlay] = 1; pv[kDensity] = 0.5f; pv[kDrumsOn] = 1; pv[kLatch] = 1;
    for (int p = 0; p < kParts; ++p) { pv[(size_t)(kLevelBase + p)] = 0.75f; pv[(size_t)(kToneBase + p)] = 0.5f; pv[(size_t)(kLengthBase + p)] = 0.5f; }
    const double bpm = 120.0;
    const int len = (int)(std::min(I.hlen, 2 * kBar) / (double)kTPB * 60.0 / bpm * scratchSr);
    float a[256], b[256];
    for (int part = 0; part < kParts; ++part)
    {
        if (!I.part[part].on || I.part[part].ev.empty()) continue;
        for (int q = 0; q < kParts; ++q) pv[(size_t)(kMuteBase + q)] = q == part ? 0.0f : 1.0f;
        scratch.reset(); scratch.idea.store(&I);
        double ppq = 0, sum = 0; float pk = 0; int cnt = 0;
        for (int pos = 0; pos < len; pos += 256)
        {
            const int n = std::min(256, len - pos);
            std::fill(a, a + n, 0.0f); std::fill(b, b + n, 0.0f);
            scratch.process(a, b, n, pv.data(), bpm, ppq, true, nullptr, 0);
            ppq += n * bpm / 60.0 / scratchSr;
            for (int i = 0; i < n; ++i) { const float m = 0.5f * (a[i] + b[i]); sum += (double)m * m; pk = std::max(pk, std::max(std::fabs(a[i]), std::fabs(b[i]))); }
            cnt += n;
        }
        scratch.idea.store(nullptr);
        const float rmsDb = 10.0f * std::log10((float)(sum / std::max(1, cnt)) + 1e-12f);
        if (rmsDb < -90.0f) continue;
        float g = std::pow(10.0f, (targetDb[part] - rmsDb) / 20.0f);
        g = std::min(g, 0.7f / std::max(1e-4f, pk));
        g = clampf(g, 0.2f, 6.0f);
        if (part == 4) I.kitGain *= g; else I.part[part].patch.level *= g;
    }
}

} // namespace sb

#endif
