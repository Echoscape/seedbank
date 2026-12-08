// Seedbank.cpp - ECHOSCAPE Seedbank: a one-button genre-aware generative synth for the MPC.
//
// SPDX-License-Identifier: MIT
//
// Press ROLL and Seedbank invents a whole idea from a random seed: a key, a chord progression,
// and up to five parts (lead, chords, bass, texture, drums), each with its own synth engine,
// pattern and FX sends, shaped by the chosen genre. It plays in sync with the MPC; hold a pad to
// move the whole idea to that key. Lock parts you like and roll the rest; step back through
// the last 64 rolls with PREV / NEXT. A pixel screen visualises what is playing.
//
// Files: sb_params.h (parameters), sb_dsp.h (engines + FX), sb_gen.h (genres + generator),
//        sb_engine.h (realtime sequencer + mixer). This file: plugin glue, worker thread, visuals.
// Inspired by the idea of one-button random synths; all code and sound design are original.

#include "mpc_plugin.h"

#include "sb_params.h"
#include "sb_engine.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

using namespace sb;

class Seedbank : public mpc::Plugin
{
public:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Seedbank";
        i.vendor = "ECHOSCAPE";
        i.uniqueId = MPC_FOURCC('E', 'z', 'f', 'E');   // == plugin.json "uid"
        i.version = 1000;
        i.isInstrument = true;
        i.numInputs = 0; i.numOutputs = 2;
        return i;
    }

    Seedbank() : mpc::Plugin(makeInfo())
    {
        engine_.reset(new Engine());
        registerParams(*this);
        if (numParams() != kNumParams) mpc::log("Seedbank: parameter count mismatch %d vs %d", numParams(), (int)kNumParams);
        for (int g = 1; g < kNumGenres; ++g)
        {
            std::vector<float> v((size_t)kNumParams); for (int i = 0; i < kNumParams; ++i) v[(size_t)i] = param(i).def;
            v[kGenre] = (float)g;
            { const std::string nm = std::string(genreName(g)) + " Roll"; addProgram(nm.c_str(), v); }
        }
        { std::vector<float> v((size_t)kNumParams); for (int i = 0; i < kNumParams; ++i) v[(size_t)i] = param(i).def; v[kGenre] = 0; addProgram("Any Genre Roll", v); }
        // first idea, synchronously, so its FX settings land before the host restores a project
        std::random_device rd;
        rng_.seed(((uint64_t)rd() << 32) ^ (uint64_t)std::chrono::steady_clock::now().time_since_epoch().count());
        bool none[kParts] = { false };
        Seeds s; freshSeeds(s, 0x5EEDBA4Cu, getInt(kGenre), none, false);
        installIdea(s, true, false);
        pushHistory(s);
        lastGenre_ = getInt(kGenre);
        worker_ = std::thread([this] { workerMain(); });
    }
    ~Seedbank() override
    {
        quit_.store(true);
        if (worker_.joinable()) worker_.join();
        engine_->idea.store(nullptr);
        delete cur_;
    }

    void prepare(double sr, int) override { engine_->prepare(sr); }
    void reset() override { engine_->reset(); }

    void process(mpc::ProcessContext& ctx) override
    {
        for (int i = 0; i < kPixBase; ++i) pv_[i] = get(i);
        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        const int n = ctx.numFrames;
        for (int i = 0; i < n; ++i) L[i] = 0.0f;
        if (R != L) for (int i = 0; i < n; ++i) R[i] = 0.0f;
        const bool playing = ctx.transport.playing && ctx.transport.ppqValid;
        const double bpm = ctx.transport.tempoValid ? ctx.transport.bpm : 120.0;
        if (R == L)
        {
            static thread_local float tmp[8192]; const int m = std::min(n, 8192);
            for (int i = 0; i < m; ++i) tmp[i] = 0;
            engine_->process(L, tmp, m, pv_, bpm, ctx.transport.ppqPos, playing, ctx.midi, ctx.numMidiEvents);
            for (int i = 0; i < m; ++i) L[i] = 0.5f * (L[i] + tmp[i]);
            return;
        }
        engine_->process(L, R, n, pv_, bpm, ctx.transport.ppqPos, playing, ctx.midi, ctx.numMidiEvents);
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char t[128];
        if (index >= kInfoName && index < kPixBase)
        {
            std::lock_guard<std::mutex> lk(textMutex_);
            if (index == kInfoName) out = textName_;
            else if (index == kInfoSeed) out = textSeed_;
            else if (index == kInfoKey)
            {
                const int tr = engine_->transposeOut.load(std::memory_order_relaxed);
                out = textKey_;
                if (tr != 0) { std::snprintf(t, sizeof t, "   (%+d st)", tr); out += t; }
            }
            else if (index == kInfoChords) out = textChords_;
            else out = textPart_[index - kInfoPartBase];
            return true;
        }
        if (index >= kPixBase) { std::snprintf(t, sizeof t, "%d", (int)std::lround(plain)); out = t; return true; }
        if (index >= kOctBase && index < kOctBase + 4) { std::snprintf(t, sizeof t, "%+d oct", (int)std::lround(plain)); out = t; return true; }
        if (index == kKeyShift) { std::snprintf(t, sizeof t, "%+d st", (int)std::lround(plain)); out = t; return true; }
        if (index == kVolume) { std::snprintf(t, sizeof t, "%d%%", (int)std::lround(plain * 200.0f)); out = t; return true; }
        if ((index >= kToneBase && index < kToneBase + kParts) || (index >= kLengthBase && index < kLengthBase + kParts))
        { std::snprintf(t, sizeof t, "%+d", (int)std::lround((plain - 0.5f) * 200.0f)); out = t; return true; }
        if (index == kSwing) { std::snprintf(t, sizeof t, "%d%%", 50 + (int)std::lround(plain * 16.7f)); out = t; return true; }
        const mpc::Param& p = param(index);
        if (p.kind == mpc::Param::Kind::Float && p.min == 0.0f && p.max == 1.0f) { std::snprintf(t, sizeof t, "%d%%", (int)std::lround(plain * 100.0f)); out = t; return true; }
        return false;
    }

    // An idea is its seeds: save them (+ the locked key) so the project plays the same idea.
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        std::lock_guard<std::mutex> lk(seedMutex_);
        out.assign({ 'S', 'B', 'K', '1' });
        auto put = [&](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back((uint8_t)(v >> (8 * i))); };
        put(seeds_.roll); put(seeds_.harm); put(seeds_.fx);
        for (int p = 0; p < kParts; ++p) { put(seeds_.snd[p]); put(seeds_.pat[p]); }
        put((uint32_t)seeds_.genre); put(seeds_.edited ? 1u : 0u); put((uint32_t)keyRoot_); put((uint32_t)keyScale_); put(keyKept_ ? 1u : 0u);
    }
    void loadExtraState(const uint8_t* d, size_t n) override
    {
        if (n < 4 + 4 * 18 || std::memcmp(d, "SBK1", 4) != 0) return;
        size_t p = 4;
        auto get32 = [&]() { uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= (uint32_t)d[p++] << (8 * i); return v; };
        Seeds s; s.roll = get32(); s.harm = get32(); s.fx = get32();
        for (int i = 0; i < kParts; ++i) { s.snd[i] = get32(); s.pat[i] = get32(); }
        s.genre = std::max(1, std::min(kNumGenres - 1, (int)get32())); s.edited = get32() != 0;
        const int kr = (int)get32(), ks = (int)get32(); const bool kk = get32() != 0;
        std::lock_guard<std::mutex> lk(pendMutex_);
        pending_ = s; pendRoot_ = kr; pendScale_ = ks; pendKept_ = kk; restore_.store(true);
    }

private:
    // ------------------------------------------------------------------ ideas
    void installIdea(const Seeds& s, bool applyParams, bool keepKey)
    {
        Idea* I = new Idea();
        generate(s, *I, keepKey, keyRoot_, keyScale_);
        if (!scratch_) { scratch_.reset(new Engine()); scratch_->prepare(22050.0); }
        normalizeIdea(*I, *scratch_, 22050.0f);
        if (!keepKey) { keyRoot_ = I->root; keyScale_ = I->scale; }
        keyKept_ = keepKey;
        if (applyParams)
        {
            const FxSet& f = I->fx;
            set(kDelayMix, f.delayMix); set(kDelayTime, (float)f.delayTime); set(kDelayFb, f.delayFb); set(kReverbMix, f.reverbMix); set(kReverbSize, f.reverbSize);
            set(kChorus, f.chorus); set(kCrush, f.crush); set(kPump, f.pump); set(kWobble, f.wobble); set(kDrive, f.drive); set(kLofi, f.lofi); set(kSwing, f.swing);
            for (int p = 0; p < kParts; ++p) { set(kEchoBase + p, f.echo[p]); set(kSpaceBase + p, f.space[p]); set(kToneBase + p, 0.5f); set(kLengthBase + p, 0.5f); }
            for (int p = 0; p < 4; ++p) set(kOctBase + p, 0);
        }
        { std::lock_guard<std::mutex> lk(seedMutex_); seeds_ = s; }
        // swap into the engine; free the old idea once no process() call can still be using it
        const Idea* old = cur_;
        cur_ = I;
        engine_->idea.store(I);
        if (old)
        {
            const uint32_t c0 = engine_->blockCount.load();
            for (int i = 0; i < 200 && engine_->inProcess.load() && engine_->blockCount.load() == c0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            delete old;
        }
        updateTexts();
        visual_ = I->visual;
        lifeClear_ = true;
    }
    void updateTexts()
    {
        const Idea& I = *cur_;
        std::lock_guard<std::mutex> lk(textMutex_);
        char t[96];
        textName_ = I.name + "   ·   " + genreName(I.genre);
        std::snprintf(t, sizeof t, "SEED %08X%s", (unsigned)seeds_.roll, seeds_.edited ? " *" : ""); textSeed_ = t;
        textKey_ = I.keyText + (keyKept_ ? "  (locked)" : "");
        textChords_ = I.chordText;
        for (int p = 0; p < kParts; ++p)
        {
            const Part& P = I.part[p];
            if (!P.on) textPart_[p] = "off";
            else if (p == 4) textPart_[p] = std::string("Kit  ·  ") + genreName(I.genre);
            else textPart_[p] = std::string(engineName(P.patch.engine)) + "  ·  " + P.patName;
        }
        tick_ += 0.0137f; if (tick_ > 0.9f) tick_ = 0.0f;
        for (int i = kInfoName; i < kPixBase; ++i) setNormalised(i, tick_ + 0.001f * (float)(i - kInfoName));
    }
    void pushHistory(const Seeds& s)
    {
        if (histPos_ + 1 < (int)hist_.size()) hist_.resize((size_t)histPos_ + 1);
        hist_.push_back(s);
        if (hist_.size() > 64) hist_.erase(hist_.begin());
        histPos_ = (int)hist_.size() - 1;
    }
    void locks(bool* l) { for (int p = 0; p < kParts; ++p) l[p] = getBool(kLockBase + p); }

    void doRoll()
    {
        bool l[kParts]; locks(l);
        Seeds s; { std::lock_guard<std::mutex> lk(seedMutex_); s = seeds_; }
        const bool lockKey = getBool(kLockKey);
        freshSeeds(s, (uint32_t)rng_(), getInt(kGenre), l, lockKey);
        installIdea(s, true, lockKey);
        pushHistory(s);
    }
    void doMutate()
    {
        Seeds s; { std::lock_guard<std::mutex> lk(seedMutex_); s = seeds_; }
        bool l[kParts]; locks(l);
        int changed = 0;
        for (int tries = 0; tries < 12 && changed < 2; ++tries)
        {
            const int p = (int)(rng_() % kParts);
            if (l[p]) continue;
            s.pat[p] = mix32(s.pat[p], (uint32_t)rng_()); ++changed;
        }
        if (!changed) return;
        s.edited = true;
        installIdea(s, false, true);
        pushHistory(s);
    }
    void doDice(int p)
    {
        Seeds s; { std::lock_guard<std::mutex> lk(seedMutex_); s = seeds_; }
        s.snd[p] = (uint32_t)rng_(); s.pat[p] = (uint32_t)rng_(); s.edited = true;
        installIdea(s, false, true);
        set(kEchoBase + p, cur_->fx.echo[p]); set(kSpaceBase + p, cur_->fx.space[p]);
        pushHistory(s);
    }
    void goHistory(int dir)
    {
        const int np = histPos_ + dir;
        if (np < 0 || np >= (int)hist_.size()) return;
        histPos_ = np;
        installIdea(hist_[(size_t)np], true, false);
    }

    // ------------------------------------------------------------------ worker
    void workerMain()
    {
        auto now = [] { return std::chrono::steady_clock::now(); };
        auto genreSince = now(); int genreSeen = lastGenre_;
        auto lastFrame = now();
        while (!quit_.load(std::memory_order_acquire))
        {
            if (restore_.exchange(false))
            {
                Seeds s; int kr, ks; bool kk;
                { std::lock_guard<std::mutex> lk(pendMutex_); s = pending_; kr = pendRoot_; ks = pendScale_; kk = pendKept_; }
                keyRoot_ = kr; keyScale_ = ks;
                installIdea(s, false, kk);
                pushHistory(s);
                lastGenre_ = genreSeen = getInt(kGenre); genreSince = now();
            }
            if (getBool(kRoll)) { set(kRoll, 0); doRoll(); }
            if (getBool(kMutate)) { set(kMutate, 0); doMutate(); }
            if (getBool(kPrev)) { set(kPrev, 0); goHistory(-1); }
            if (getBool(kNext)) { set(kNext, 0); goHistory(+1); }
            for (int p = 0; p < kParts; ++p) if (getBool(kDiceBase + p)) { set(kDiceBase + p, 0); doDice(p); }
            // a new genre rolls a new idea once the choice has settled (not while a project loads)
            const int g = getInt(kGenre);
            if (g != genreSeen) { genreSeen = g; genreSince = now(); }
            else if (g != lastGenre_ && now() - genreSince > std::chrono::milliseconds(300)) { lastGenre_ = g; doRoll(); }
            if (now() - lastFrame >= std::chrono::milliseconds(80)) { lastFrame = now(); drawFrame(); }
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }

    // ------------------------------------------------------------------ pixel screen
    static constexpr int W = kPixW, H = kPixH;
    uint8_t px_[W * H] = { 0 }, shown_[W * H] = { 0 }, life_[W * H] = { 0 };
    float fade_[W * H] = { 0 };
    struct Dust { float x, y, vx, vy; int c; float life; };
    std::vector<Dust> dust_;
    uint32_t ringR_ = 0; double lastLifeTick_ = -1; int frame_ = 0; bool lifeClear_ = true; int visual_ = 1;
    int lastColor_ = 1;

    static int colorOf(int part) { return part + 1; }   // 1 lead pink, 2 chords cyan, 3 bass amber, 4 texture lime, 5 drums white
    static int colX(int pitch) { return std::max(0, std::min(W - 1, (pitch - 36) * W / 60)); }
    static int rowY(int pitch) { return std::max(0, std::min(H - 1, H - 1 - (pitch - 36) * H / 60)); }

    void drawFrame()
    {
        ++frame_;
        int mode = getInt(kVisual); if (mode == 0) mode = visual_;
        // drain the note feed
        struct N { int part, pitch, vel; };
        N notes[64]; int nn = 0;
        const uint32_t w = engine_->ringW.load(std::memory_order_acquire);
        if (w - ringR_ > 256) ringR_ = w - 256;
        while (ringR_ != w) { const auto& e = engine_->ring[ringR_ & 255]; if (nn < 64) notes[nn++] = { e.part, e.pitch, e.vel }; ++ringR_; }
        if (nn) lastColor_ = colorOf(notes[nn - 1].part);
        const bool run = engine_->running.load(std::memory_order_relaxed);
        const double tick = engine_->tickPos.load(std::memory_order_relaxed);
        if (lifeClear_) { std::memset(life_, 0, sizeof life_); std::memset(fade_, 0, sizeof fade_); dust_.clear(); lifeClear_ = false; }
        std::memset(px_, 0, sizeof px_);
        auto setp = [&](int x, int y, int c) { if (x >= 0 && x < W && y >= 0 && y < H) px_[y * W + x] = (uint8_t)c; };
        switch (mode)
        {
            case 1:   // LIFE
            {
                for (int i = 0; i < nn; ++i)
                {
                    const int x = colX(notes[i].pitch), y = (int)((notes[i].pitch * 7 + frame_) % H); const int c = colorOf(notes[i].part);
                    static const int glider[5][2] = { { 1, 0 }, { 2, 1 }, { 0, 2 }, { 1, 2 }, { 2, 2 } };
                    for (auto& gp : glider) life_[((y + gp[1]) % H) * W + (x + gp[0]) % W] = (uint8_t)c;
                }
                const double step = std::floor(tick / 6.0);   // one generation per 1/16 note
                if (!run ? (frame_ % 3 == 0) : step != lastLifeTick_)
                {
                    lastLifeTick_ = step;
                    uint8_t nx[W * H];
                    for (int y = 0; y < H; ++y)
                        for (int x = 0; x < W; ++x)
                        {
                            int cnt = 0, cc[6] = { 0 };
                            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx)
                            {
                                if (!dx && !dy) continue;
                                const uint8_t v = life_[((y + dy + H) % H) * W + (x + dx + W) % W];
                                if (v) { ++cnt; ++cc[v]; }
                            }
                            const uint8_t me = life_[y * W + x];
                            if (me) nx[y * W + x] = (cnt == 2 || cnt == 3) ? me : 0;
                            else if (cnt == 3) { int best = 1; for (int k = 1; k < 6; ++k) if (cc[k] > cc[best]) best = k; nx[y * W + x] = (uint8_t)best; }
                            else nx[y * W + x] = 0;
                        }
                    std::memcpy(life_, nx, sizeof nx);
                }
                std::memcpy(px_, life_, sizeof px_);
                break;
            }
            case 2:   // RAIN
            {
                for (int i = W * H - 1; i >= W; --i) { life_[i] = life_[i - W]; fade_[i] = fade_[i - W]; }
                for (int x = 0; x < W; ++x) { life_[x] = 0; fade_[x] = 0; }
                for (int i = 0; i < nn; ++i) { const int x = colX(notes[i].pitch); life_[x] = (uint8_t)colorOf(notes[i].part); fade_[x] = 1; }
                for (int i = 0; i < W * H; ++i) if (life_[i]) px_[i] = life_[i];
                // trails
                for (int y = H - 1; y > 0; --y) for (int x = 0; x < W; ++x) if (life_[y * W + x] && !px_[(y - 1) * W + x] && (frame_ + x) % 2) px_[(y - 1) * W + x] = life_[y * W + x];
                break;
            }
            case 3:   // BARS
            {
                for (int p = 0; p < kParts; ++p)
                {
                    const float lv = engine_->level[p].load(std::memory_order_relaxed);
                    const float db = 20.0f * std::log10(lv + 1e-5f);
                    const int h = std::max(0, std::min(H, (int)((db + 42.0f) / 42.0f * H)));
                    fade_[p] = std::max((float)h, fade_[p] - 0.6f);
                    for (int x = p * 6 + 1; x < p * 6 + 6 && x < W; ++x)
                    {
                        for (int y = 0; y < h; ++y) setp(x, H - 1 - y, colorOf(p));
                        setp(x, H - 1 - std::min(H - 1, (int)fade_[p]), 5);
                    }
                }
                break;
            }
            case 4:   // TUNNEL
            {
                const double ph = tick / 6.0 + (run ? 0 : frame_ * 0.5);
                for (int r = 0; r < 7; ++r)
                {
                    if (((int)std::floor(ph) - r) % 3 != 0 && r != 0) continue;
                    const int c = r == 0 ? lastColor_ : 1 + (int)((std::floor(ph) / 3 + r) ) % 5;
                    const int x0 = 15 - r * 2 - 1, x1 = 16 + r * 2, y0 = 5 - r, y1 = 6 + r;
                    for (int x = x0; x <= x1; ++x) { setp(x, y0, c); setp(x, y1, c); }
                    for (int y = y0; y <= y1; ++y) { setp(x0, y, c); setp(x1, y, c); }
                }
                for (int i = 0; i < nn; ++i) { const int a = (notes[i].pitch * 5) % 4; setp(a < 2 ? 0 + a : W - 3 + a, (notes[i].pitch % H), colorOf(notes[i].part)); }
                break;
            }
            case 5:   // ROLL
            {
                for (int y = 0; y < H; ++y) { for (int x = 0; x < W - 1; ++x) life_[y * W + x] = life_[y * W + x + 1]; life_[y * W + W - 1] = 0; }
                for (int i = 0; i < nn; ++i) { const int y = notes[i].part == 4 ? H - 1 : rowY(notes[i].pitch); life_[y * W + W - 1] = (uint8_t)colorOf(notes[i].part); }
                std::memcpy(px_, life_, sizeof px_);
                break;
            }
            case 6:   // SCOPE
            {
                const uint32_t sw = engine_->scopeW.load(std::memory_order_relaxed);
                int prevY = -1;
                const int c = 1 + (int)(tick / kTPB) % 5;
                for (int x = 0; x < W; ++x)
                {
                    const float v = engine_->scope[(sw - 256 + (uint32_t)(x * 8)) & 255];
                    const int y = std::max(0, std::min(H - 1, (int)std::lround(5.5f - v * 14.0f)));
                    if (prevY >= 0) for (int yy = std::min(y, prevY); yy <= std::max(y, prevY); ++yy) setp(x, yy, c);
                    else setp(x, y, c);
                    prevY = y;
                }
                break;
            }
            case 7:   // DUST
            {
                const float bass = engine_->level[2].load(std::memory_order_relaxed) + engine_->level[4].load(std::memory_order_relaxed);
                for (int i = 0; i < nn && dust_.size() < 90; ++i)
                {
                    const int k = 2 + (notes[i].vel > 100 ? 3 : 1);
                    for (int j = 0; j < k; ++j)
                    {
                        const float a = (float)((rng_() % 1000) / 1000.0) * 3.14159f;
                        dust_.push_back({ (float)colX(notes[i].pitch), (float)H - 1, std::cos(a) * 0.9f, -std::sin(a) * (1.2f + 0.8f * (float)((rng_() % 100) / 100.0)), colorOf(notes[i].part), 1.0f });
                    }
                }
                const float grav = 0.12f + std::min(0.4f, bass * 0.6f);
                for (auto& d : dust_) { d.x += d.vx; d.y += d.vy; d.vy += grav; d.life -= 0.04f; setp((int)std::lround(d.x), (int)std::lround(d.y), d.c); }
                dust_.erase(std::remove_if(dust_.begin(), dust_.end(), [](const Dust& d) { return d.life <= 0 || d.y > H + 1 || d.x < -1 || d.x > W + 1; }), dust_.end());
                break;
            }
            default:  // STEPS: two bars of every part, playhead in white
            {
                const Idea* I = cur_;
                if (!I) break;
                const int t0 = ((int)std::floor(tick / (2 * kBar)) * 2 * kBar);
                const float dens = get(kDensity);
                const int rows[5][2] = { { 0, 1 }, { 3, 4 }, { 6, 7 }, { 9, 9 }, { 10, 11 } };
                for (int p = 0; p < kParts; ++p)
                {
                    const Part& P = I->part[p]; if (!P.on) continue;
                    for (const Ev& e : P.ev)
                    {
                        if (e.prio > dens) continue;
                        for (int rep = 0; rep < 2; ++rep)
                        {
                            const int at = e.tick + rep * P.loop;
                            const int rel = at - (t0 % std::max(1, P.loop));
                            if (rel < 0 || rel >= 2 * kBar) continue;
                            const int x = rel / 6;
                            const int y = p == 4 ? (e.a == Drums::Kick ? 11 : (e.a == Drums::HatC || e.a == Drums::HatO ? 9 : 10)) : rows[p][(e.a & 1)];
                            setp(x, y, colorOf(p));
                        }
                    }
                }
                if (run) { const int x = (int)((tick - t0) / 6.0); for (int y = 0; y < H; ++y) if (!px_[y * W + x % W]) setp(x % W, y, 5); }
                break;
            }
        }
        if (!run && mode != 1 && mode != 7 && mode != 6 && mode != 8)
        {
            // idle: slow sparkle so the screen never looks dead
            for (int k = 0; k < 3; ++k) setp((int)(rng_() % W), (int)(rng_() % H), 1 + (int)(rng_() % 5));
        }
        for (int i = 0; i < W * H; ++i)
            if (px_[i] != shown_[i]) { shown_[i] = px_[i]; setNormalised(kPixBase + i, (float)px_[i] / 5.0f); }
    }

    std::unique_ptr<Engine> engine_, scratch_;
    float pv_[kNumParams] = {};
    Idea* cur_ = nullptr;
    Seeds seeds_; std::mutex seedMutex_, textMutex_, pendMutex_;
    std::vector<Seeds> hist_; int histPos_ = -1;
    int keyRoot_ = 9, keyScale_ = 1; bool keyKept_ = false;
    Seeds pending_; int pendRoot_ = 0, pendScale_ = 0; bool pendKept_ = false;
    std::atomic<bool> restore_{ false }, quit_{ false };
    int lastGenre_ = 1;
    std::mt19937_64 rng_;
    std::string textName_, textSeed_, textKey_, textChords_, textPart_[kParts];
    float tick_ = 0;
    std::thread worker_;
};

MPC_PLUGIN_ENTRY(Seedbank)
