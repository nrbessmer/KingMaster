// KMDeepTest: checks of the 1.7 DEEP engine. Usage: KMDeepTest mix_unmastered.wav
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/PluginProcessor.h"
#include <cstdio>
#include <random>

static int fails = 0, passes = 0;
static void check (bool ok, const juce::String& what) { printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8()); (ok ? passes : fails)++; }
static void setP (KingMasterProcessor& p, const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
static void prep (KingMasterProcessor& p, double sr = 48000.0, int block = 512) { p.setPlayConfigDetails (2, 2, sr, block); p.prepareToPlay (sr, block); }
static juce::AudioBuffer<float> run (KingMasterProcessor& p, const juce::AudioBuffer<float>& src, int passesN, int block = 512)
{
    juce::AudioBuffer<float> out (2, src.getNumSamples()); juce::MidiBuffer m;
    for (int ps = 0; ps < passesN; ++ps)
        for (int s = 0; s < src.getNumSamples(); s += block)
        {
            const int k = juce::jmin (block, src.getNumSamples() - s);
            juce::AudioBuffer<float> b (2, k);
            b.copyFrom (0, 0, src, 0, s, k); b.copyFrom (1, 0, src, 1, s, k);
            p.processBlock (b, m);
            if (ps == passesN - 1) { out.copyFrom (0, s, b, 0, 0, k); out.copyFrom (1, s, b, 1, 0, k); }
        }
    return out;
}
// a transport that reports where the song is, so a looped play-through looks like a DAW loop (jump back to 0)
struct TestHead : juce::AudioPlayHead
{
    double secs = 0.0;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setTimeInSeconds (secs); i.setIsPlaying (true); return i; }
};
static juce::AudioBuffer<float> runHead (KingMasterProcessor& p, const juce::AudioBuffer<float>& src, int passesN, double sr = 48000.0, int block = 512)
{
    TestHead ph; p.setPlayHead (&ph);
    juce::AudioBuffer<float> out (2, src.getNumSamples()); juce::MidiBuffer m;
    for (int ps = 0; ps < passesN; ++ps)
        for (int s = 0; s < src.getNumSamples(); s += block)
        {
            const int k = juce::jmin (block, src.getNumSamples() - s);
            juce::AudioBuffer<float> b (2, k);
            b.copyFrom (0, 0, src, 0, s, k); b.copyFrom (1, 0, src, 1, s, k);
            ph.secs = (double) s / sr; p.processBlock (b, m);
            if (ps == passesN - 1) { out.copyFrom (0, s, b, 0, 0, k); out.copyFrom (1, s, b, 1, 0, k); }
        }
    p.setPlayHead (nullptr);
    return out;
}
static juce::AudioBuffer<float> sine (double f, float db, int n, double sr = 48000.0)
{
    juce::AudioBuffer<float> b (2, n); const float a = tdsp::dbToGain (db);
    for (int i = 0; i < n; ++i) { const float v = a * (float) std::sin (2.0 * tdsp::kPi * f * i / sr); b.setSample (0, i, v); b.setSample (1, i, v); }
    return b;
}
static double rmsDb (const float* x, int n) { double e = 0; for (int i = 0; i < n; ++i) e += (double) x[i] * x[i]; return 10.0 * std::log10 (e / n + 1e-20); }
static float lufs (const juce::AudioBuffer<float>& b, double sr, int from, int to)
{
    tdsp::LoudnessMeter m; m.prepare (sr); m.process (b.getReadPointer (0) + from, b.getReadPointer (1) + from, to - from); return m.integrated.load();
}
// level (dB) of the bins around f in a 32768-point Hann spectrum of x
static double binDb (const float* x, int n, double f, double sr, double width)
{
    juce::dsp::FFT fft (15); std::vector<float> d (65536, 0.0f);
    for (int i = 0; i < 32768; ++i) d[(size_t) i] = x[n - 32768 + i] * (0.5f - 0.5f * std::cos (2.0f * (float) tdsp::kPi * i / 32768.0f));
    fft.performRealOnlyForwardTransform (d.data(), true);
    double e = 0; const double hz = sr / 32768.0;
    for (int k = juce::jmax (1, (int) ((f - width) / hz)); k <= (int) ((f + width) / hz); ++k) e += (double) d[(size_t) 2 * k] * d[(size_t) 2 * k] + (double) d[(size_t) 2 * k + 1] * d[(size_t) 2 * k + 1];
    return 10.0 * std::log10 (e + 1e-20);
}

int main (int, char** argv)
{
    setvbuf (stdout, nullptr, _IONBF, 0);
    juce::ScopedJuceInitialiser_GUI init;
    juce::SystemStats::setApplicationCrashHandler ([] (void*) { printf ("CRASH backtrace:\n%s\n", juce::SystemStats::getStackBacktrace().toRawUTF8()); fflush (stdout); });
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (argv[1])));
    juce::AudioBuffer<float> mix (2, (int) rd->lengthInSamples); rd->read (&mix, 0, mix.getNumSamples(), 0, true, true);
    const double SR = 48000.0;

    // ---- the six bands sum back flat
    {
        kmaster::SixBandSplit sp; sp.prepare (SR);
        double worst = 0;
        for (double f : { 40.0, 80.0, 120.0, 200.0, 400.0, 700.0, 1200.0, 2000.0, 3500.0, 6000.0, 9000.0, 14000.0 })
        {
            sp.reset(); const int n = 48000; double ein = 0, eout = 0;
            for (int i = 0; i < n; ++i)
            {
                float x = 0.3f * (float) std::sin (2.0 * tdsp::kPi * f * i / SR), bd[6]; sp.process (x, 0, bd);
                const float y = bd[0] + bd[1] + bd[2] + bd[3] + bd[4] + bd[5];
                if (i > 24000) { ein += (double) x * x; eout += (double) y * y; }
            }
            worst = std::max (worst, std::abs (10.0 * std::log10 (eout / ein)));
        }
        check (worst < 0.1, "6 bands sum back flat: worst deviation " + juce::String (worst, 3) + " dB over 40 Hz - 14 kHz");
        // each band owns its range
        sp.reset(); double e[6] {}; for (int i = 0; i < 48000; ++i) { float bd[6]; sp.process (0.3f * (float) std::sin (2.0 * tdsp::kPi * 2000.0 * i / SR), 0, bd); if (i > 24000) for (int b = 0; b < 6; ++b) e[b] += (double) bd[b] * bd[b]; }
        check (e[3] > 10.0 * (e[0] + e[1] + e[2] + e[4] + e[5]), "a 2 kHz tone lands in band 4 (1.2 - 3.5 kHz)");
    }

    // ---- linear-phase EQ: flat = unity, a designed curve is followed, delay is exactly 1024 samples
    {
        auto gainAt = [&] (kmaster::LinearPhaseEq& eq, double f)
        {
            eq.reset(); const int n = 24000; double ein = 0, eout = 0;
            for (int i = 0; i < n; ++i)
            {
                float l = 0.3f * (float) std::sin (2.0 * tdsp::kPi * f * i / SR), r = l; const float x = l; eq.process (l, r);
                if (i > 8000) { ein += (double) x * x; eout += (double) l * l; }
            }
            return 10.0 * std::log10 (eout / ein);
        };
        kmaster::LinearPhaseEq eq; eq.prepare (SR);
        std::array<float, kmaster::kTm> flat {}; eq.design (flat);
        double worst = 0; for (double f : { 100.0, 300.0, 1000.0, 3000.0, 8000.0, 14000.0 }) worst = std::max (worst, std::abs (gainAt (eq, f)));
        check (worst < 0.05, "linear-phase EQ, flat design: unity gain, worst " + juce::String (worst, 3) + " dB");
        std::array<float, kmaster::kTm> c {};
        for (int b = 0; b < kmaster::kTm; ++b) c[(size_t) b] = kmaster::tmCentre (b) > 5000.0 ? 3.0f : kmaster::tmCentre (b) < 200.0 ? -2.0f : 0.0f;
        eq.design (c);
        check (std::abs (gainAt (eq, 10000.0) - 3.0) < 0.3 && std::abs (gainAt (eq, 1000.0)) < 0.3 && std::abs (gainAt (eq, 70.0) + 2.0) < 0.8,
               "linear-phase EQ follows its curve: 10 kHz " + juce::String (gainAt (eq, 10000.0), 2) + " (+3), 1 kHz " + juce::String (gainAt (eq, 1000.0), 2) + " (0), 70 Hz " + juce::String (gainAt (eq, 70.0), 2) + " (-2) dB");
        eq.design (flat); eq.reset(); int peak = -1; float pv = 0;
        for (int i = 0; i < 3000; ++i) { float l = i == 0 ? 1.0f : 0.0f, r = l; eq.process (l, r); if (std::abs (l) > pv) { pv = std::abs (l); peak = i; } }
        check (peak == kmaster::LinearPhaseEq::getLatency(), "linear-phase EQ delay is " + juce::String (peak) + " samples (1024)");
    }

    printf ("sizeof(KingMasterProcessor) = %zu bytes\n", sizeof (KingMasterProcessor)); fflush (stdout);
    // ---- latency is the same for both engines and matches what is heard
    {
        std::mt19937 rng (7); std::normal_distribution<float> nd (0.0f, 0.05f);
        juce::AudioBuffer<float> noise (2, 48000 * 4); for (int i = 0; i < noise.getNumSamples(); ++i) { const float v = nd (rng); noise.setSample (0, i, v); noise.setSample (1, i, v); }
        int lat[2] {}, heard[2] {};
        for (int deep = 0; deep < 2; ++deep)
        {
            if (getenv ("KMD_TRACE")) { printf ("trace: construct deep=%d\n", deep); fflush (stdout); }
            KingMasterProcessor p;
            if (getenv ("KMD_TRACE")) { printf ("trace: prepare\n"); fflush (stdout); }
            prep (p);
            if (getenv ("KMD_TRACE")) { printf ("trace: set deep, latency\n"); fflush (stdout); }
            setP (p, "deep", (float) deep); lat[deep] = p.getLatencySamples();
            if (getenv ("KMD_TRACE")) { printf ("trace: run (latency %d)\n", lat[deep]); fflush (stdout); }
            auto o = run (p, noise, 1);
            if (getenv ("KMD_TRACE")) { printf ("trace: ran\n"); fflush (stdout); }
            // correlation lag over the last second
            const int w0 = 48000 * 3, w = 24000; double best = -1e30; int bl = 0;
            for (int lag = lat[deep] - 40; lag <= lat[deep] + 40; ++lag)
            { double c = 0; for (int i = 0; i < w; ++i) c += (double) o.getSample (0, w0 + i) * noise.getSample (0, w0 + i - lag); if (c > best) { best = c; bl = lag; } }
            heard[deep] = bl;
        }
        check (lat[0] == lat[1], "reported latency identical for classic and DEEP: " + juce::String (lat[0]) + " samples (" + juce::String (1000.0 * lat[0] / SR, 1) + " ms)");
        // DEEP: the six-band crossovers are all-pass (not linear phase), so broadband noise shows 1-2 samples of extra group delay
        check (std::abs (heard[0] - lat[0]) <= 1 && std::abs (heard[1] - lat[1]) <= 3, "audible delay matches it: classic " + juce::String (heard[0]) + ", DEEP " + juce::String (heard[1]) + " (reported " + juce::String (lat[1]) + ", crossover group delay allowed)");
    }

    // ---- sessions saved before 1.7 load with DEEP off; new ones keep it
    {
        KingMasterProcessor a; prep (a); setP (a, "deep", 1.0f);
        juce::MemoryBlock mb; a.getStateInformation (mb);
        KingMasterProcessor b; prep (b); setP (b, "deep", 0.0f); b.setStateInformation (mb.getData(), (int) mb.getSize());
        check (b.apvts.getRawParameterValue ("deep")->load() > 0.5f, "a 1.7 session with DEEP on loads with DEEP on");
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        for (auto* c = xml->getFirstChildElement(); c != nullptr; )
        { auto* nx = c->getNextElement(); const auto id = c->getStringAttribute ("id"); if (id == "deep" || id == "tonal_match" || id == "rider" || id == "guard") xml->removeChildElement (c, true); c = nx; }
        juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary (*xml, old);
        KingMasterProcessor c; prep (c); c.setStateInformation (old.getData(), (int) old.getSize());
        check (c.apvts.getRawParameterValue ("deep")->load() < 0.5f, "a session saved by 1.6 (no DEEP parameter) loads with DEEP off");
    }

    // ---- DEEP end to end on the song: learn, tone match follows, saved and restored
    KingMasterProcessor deepP; prep (deepP);
    auto dOut = run (deepP, mix, 2);
    {
        const float L = lufs (dOut, SR, 48000 * 5, dOut.getNumSamples());
        check (deepP.chain.phase.load() == kmaster::Chain::Done, "DEEP learned within the play-through");
        check (std::abs (L - (-11.0f)) < 1.0f, "DEEP master " + juce::String (L, 2) + " LUFS (target -11 +-1)");
        check (deepP.chain.tmHeardSecs.load() > 6.0f && deepP.chain.tmMaxDb.load() <= 3.0f + 1e-3f, "tonal match listened for " + juce::String (deepP.chain.tmHeardSecs.load(), 0) + " s, correction max " + juce::String (deepP.chain.tmMaxDb.load(), 2) + " dB (cap 3)");
        double s = 0; for (auto& g : deepP.chain.bandGr6Db) s += g.load();
        check (std::isfinite (s) && s < 0.0, "6 bands all report gain reduction (sum " + juce::String (s, 1) + " dB)");
        juce::MemoryBlock mb; deepP.getStateInformation (mb);
        KingMasterProcessor q; prep (q); q.setStateInformation (mb.getData(), (int) mb.getSize());
        auto l = q.chain.getLearned();
        check (l.valid && l.have6 && l.haveTm, "saved state holds the 6 band levels and the tonal match curve");
        {   // the restored session starts on the learned (and servo-trimmed) gain, with no new LEARN
            const float ga = deepP.chain.appliedGainDb.load();
            juce::AudioBuffer<float> blk (2, 512); blk.clear(); juce::MidiBuffer mm; q.processBlock (blk, mm);
            check (q.chain.phase.load() == kmaster::Chain::Done && std::abs (q.chain.appliedGainDb.load() - ga) < 0.05f, "DEEP session restores its learned gain (" + juce::String (ga, 2) + " dB) without re-learning");
        }
    }

    // ---- tonal match moves a dark mix up, and does nothing at 0 %
    {
        juce::AudioBuffer<float> dark (mix);
        tdsp::Biquad lpA, lpB, lpC, lpD; lpA.set (tdsp::Biquad::LowPass, SR, 2500.0, 0.7071); lpB = lpA; lpC = lpA; lpD = lpA;
        for (int c = 0; c < 2; ++c) { lpA.reset(); lpB.reset(); lpC.reset(); lpD.reset(); for (int i = 0; i < dark.getNumSamples(); ++i) dark.setSample (c, i, lpD.process (lpC.process (lpB.process (lpA.process (dark.getSample (c, i), c), c), c), c)); }
        double hi[2] {}; float mx[2] {};
        for (int t = 0; t < 2; ++t)
        {
            KingMasterProcessor p; prep (p); setP (p, "tonal_match", t ? 1.0f : 0.0f); setP (p, "smart_eq", 0.0f);
            auto o = run (p, dark, 3);
            tdsp::Biquad h1; h1.set (tdsp::Biquad::HighPass, SR, 5000.0, 0.7071); double e = 0; const int a = o.getNumSamples() - 48000 * 10;
            for (int i = a; i < o.getNumSamples(); ++i) { const float y = h1.process (o.getSample (0, i)); e += (double) y * y; }
            hi[t] = 10.0 * std::log10 (e / (o.getNumSamples() - a) + 1e-20); mx[t] = p.chain.tmMaxDb.load();
        }
        check (mx[0] < 0.01f && mx[1] > 0.5f, "tonal match: 0 % leaves the curve flat (" + juce::String (mx[0], 2) + " dB), 100 % corrects a dark mix (" + juce::String (mx[1], 2) + " dB)");
        check (hi[1] > hi[0] + 0.3, "tonal match lifts the top of a dark mix: " + juce::String (hi[1] - hi[0], 2) + " dB more above 5 kHz");
    }

    // ---- loudness rider: a section 8 dB louder is held back; rider 0 never moves
    {
        juce::AudioBuffer<float> big (2, mix.getNumSamples() * 3);
        for (int i = 0; i < big.getNumSamples(); ++i)
        {
            const float g = i < mix.getNumSamples() * 2 ? 1.0f : 2.5f;
            for (int c = 0; c < 2; ++c) big.setSample (c, i, g * mix.getSample (c, i % mix.getNumSamples()));
        }
        float stOff = 0, stOn = 0, rmin = 0;
        for (int r = 0; r < 2; ++r)
        {
            KingMasterProcessor p; prep (p); setP (p, "rider", r ? 1.0f : 0.0f);
            auto o = run (p, big, 1);
            const int from = mix.getNumSamples() * 3 - 48000 * 6, to = mix.getNumSamples() * 3;
            tdsp::LoudnessMeter m; m.prepare (SR); m.process (o.getReadPointer (0) + from, o.getReadPointer (1) + from, to - from);
            (r ? stOn : stOff) = m.integrated.load(); if (r) rmin = p.chain.riderDbA.load();
            if (! r) check (p.chain.riderDbA.load() == 0.0f, "rider at 0 % never moves the gain");
        }
        check (stOn < stOff - 0.5f && rmin >= -3.0f - 1e-3f && rmin < -0.5f, "rider holds the loud section back: " + juce::String (stOff, 1) + " -> " + juce::String (stOn, 1) + " LUFS (rider " + juce::String (rmin, 2) + " dB, floor -3)");
    }

    // ---- mono guard: out-of-phase mids stay summable
    {
        std::mt19937 rng (3); std::normal_distribution<float> nd (0.0f, 0.12f), nd2 (0.0f, 0.02f);
        juce::AudioBuffer<float> wide (2, 48000 * 12);
        for (int i = 0; i < wide.getNumSamples(); ++i) { const float v = nd (rng); wide.setSample (0, i, v); wide.setSample (1, i, -0.9f * v + nd2 (rng)); }
        double mono[2] {};
        for (int gd = 0; gd < 2; ++gd)
        {
            KingMasterProcessor p; prep (p); setP (p, "guard", gd ? 1.0f : 0.0f); setP (p, "mono_bass", 0.0f);
            auto o = run (p, wide, 2);
            const int a = o.getNumSamples() - 48000 * 4; double em = 0, es = 0;
            for (int i = a; i < o.getNumSamples(); ++i) { const double l = o.getSample (0, i), r = o.getSample (1, i); em += 0.25 * (l + r) * (l + r); es += 0.5 * (l * l + r * r); }
            mono[gd] = 10.0 * std::log10 (em / es + 1e-20);
        }
        check (mono[1] > mono[0] + 3.0, "mono guard: mono-sum loss " + juce::String (mono[0], 1) + " dB off, " + juce::String (mono[1], 1) + " dB on");
    }

    // ---- 8x oversampled warmth: the alias of a 9.1 kHz tone's 3rd harmonic (27.3 kHz -> 20.7 kHz) is far lower
    {
        const auto tone = sine (9100.0, -6.0f, 48000 * 8);
        double alias[2] {};
        for (int deep = 0; deep < 2; ++deep)
        {
            KingMasterProcessor p; prep (p); setP (p, "deep", (float) deep); setP (p, "warmth", 1.0f); setP (p, "comp", 0.0f); setP (p, "smart_eq", 0.0f); setP (p, "loudness", 2.0f);
            auto o = run (p, tone, 2);
            alias[deep] = binDb (o.getReadPointer (0), o.getNumSamples(), 20700.0, SR, 150.0) - binDb (o.getReadPointer (0), o.getNumSamples(), 9100.0, SR, 150.0);
        }
        check (alias[1] < alias[0] - 15.0, "8x oversampling: alias at 20.7 kHz " + juce::String (alias[0], 1) + " dB (classic) -> " + juce::String (alias[1], 1) + " dB (DEEP) below the tone");
    }

    // ---- ceiling, all sample rates
    for (double sr : { 44100.0, 96000.0 })
    {
        KingMasterProcessor p; prep (p, sr); setP (p, "loudness", 2.0f);
        juce::AudioBuffer<float> m2 (2, 48000 * 12); for (int i = 0; i < m2.getNumSamples(); ++i) for (int c = 0; c < 2; ++c) m2.setSample (c, i, mix.getSample (c, i));
        auto o = run (p, m2, 2);
        float pk = 0; bool ok = true; for (int c = 0; c < 2; ++c) for (int i = 0; i < o.getNumSamples(); ++i) { const float v = o.getSample (c, i); if (! std::isfinite (v)) ok = false; pk = std::max (pk, std::abs (v)); }
        check (ok && tdsp::gainToDb (pk) < -0.9f, "DEEP at " + juce::String (sr, 0) + " Hz: finite, sample peak " + juce::String (tdsp::gainToDb (pk), 2) + " dBFS");
    }

    if (getenv ("KMD_DEBUG"))
    {
        KingMasterProcessor p; prep (p); setP (p, "loudness", 0.0f); setP (p, "rider", 0.0f); if (getenv ("KMD_NOTM")) setP (p, "tonal_match", 0.0f);
        juce::AudioBuffer<float> dbg (mix);
        if (juce::String (getenv ("KMD_DEBUG")) == "bright")
        {
            tdsp::Biquad f; f.set (tdsp::Biquad::HighPass, SR, 1500.0, 0.7071);
            for (int c = 0; c < 2; ++c) { f.reset(); for (int i = 0; i < dbg.getNumSamples(); ++i) dbg.setSample (c, i, 2.0f * f.process (dbg.getSample (c, i), c)); }
        }
        if (juce::String (getenv ("KMD_DEBUG")) == "mono")
            for (int i = 0; i < dbg.getNumSamples(); ++i) { const float m = 0.5f * (dbg.getSample (0, i) + dbg.getSample (1, i)); dbg.setSample (0, i, m); dbg.setSample (1, i, m); }
        for (int ps = 0; ps < 7; ++ps)
        {
            auto o = runHead (p, dbg, 1);
            printf ("  pass %d: %.2f LUFS (target -14) servo meter %.2f over %.1f s, servo %+.2f dB, applied gain %.2f, phase %d\n", ps, lufs (o, SR, 0, o.getNumSamples()), p.chain.svIntA.load(), p.chain.svSecsA.load(), p.chain.servoDbA.load(), p.chain.appliedGainDb.load(), p.chain.phase.load());
        }
        return 0;
    }
    // ---- accuracy: the whole-song loudness lands within 0.3 LU of the target, and the true peak never passes the ceiling
    {
        auto make = [&] (const char* what)
        {
            juce::AudioBuffer<float> b (mix);
            const juce::String w (what);
            if (w == "quiet -12 dB") b.applyGain (tdsp::dbToGain (-12.0f));
            else if (w == "hot +6 dB") b.applyGain (tdsp::dbToGain (6.0f));
            else if (w == "dark" || w == "bright")
            {
                tdsp::Biquad f; f.set (w == "dark" ? tdsp::Biquad::LowPass : tdsp::Biquad::HighPass, SR, w == "dark" ? 2500.0 : 1500.0, 0.7071);
                for (int c = 0; c < 2; ++c) { f.reset(); for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, f.process (b.getSample (c, i), c)); }
                if (w == "bright") b.applyGain (2.0f);
            }
            else if (w == "mono") for (int i = 0; i < b.getNumSamples(); ++i) { const float m = 0.5f * (b.getSample (0, i) + b.getSample (1, i)); b.setSample (0, i, m); b.setSample (1, i, m); }
            return b;
        };
        double worst = 0; float worstTp = -100.0f; juce::String worstAt;
        for (const char* what : { "song", "quiet -12 dB", "hot +6 dB", "dark", "bright", "mono" })
            for (int loud : { 0, 2 })
            {
                KingMasterProcessor p; prep (p); setP (p, "loudness", (float) loud); setP (p, "rider", 0.0f);
                auto src = make (what); auto o = runHead (p, src, 6);   // the servo learns the song over the first passes (a loop, or bounce after bounce); the 6th is measured
                const float L = lufs (o, SR, 0, o.getNumSamples()), tgt = kmaster::targetLufs (loud);
                float pk = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < o.getNumSamples(); ++i) pk = std::max (pk, std::abs (o.getSample (c, i)));
                printf ("      %-13s %-4s: %.2f LUFS (target %.0f, error %+.2f), peak %.2f dBFS\n", what, kmaster::loudNames()[loud].toRawUTF8(), L, tgt, L - tgt, tdsp::gainToDb (pk));
                if (std::abs (L - tgt) > worst) { worst = std::abs (L - tgt); worstAt = juce::String (what) + " " + kmaster::loudNames()[loud]; }
                worstTp = std::max (worstTp, tdsp::gainToDb (pk));
            }
        check (worst <= 0.3, "loudness accuracy over 12 runs: worst error " + juce::String (worst, 2) + " LU (" + worstAt + "), limit 0.3");
        check (worstTp <= -0.9f, "no overshoot over 12 runs: highest sample peak " + juce::String (worstTp, 2) + " dBFS (ceiling -1.0)");
    }

    // ---- switching the engine while playing does not click (compared with the same stretch played without switching)
    {
        float step[2] {};
        for (int sw = 0; sw < 2; ++sw)
        {
            KingMasterProcessor p; prep (p); juce::MidiBuffer m; float prev = 0; bool first = true;
            for (int pass = 0; pass < 3; ++pass)
                for (int s = 0; s + 512 <= 48000 * 20; s += 512)
                {
                    if (sw && pass == 2 && s == 512 * 20) setP (p, "deep", 0.0f);
                    if (sw && pass == 2 && s == 512 * 120) setP (p, "deep", 1.0f);
                    juce::AudioBuffer<float> b (2, 512); b.copyFrom (0, 0, mix, 0, s, 512); b.copyFrom (1, 0, mix, 1, s, 512); p.processBlock (b, m);
                    const int blk = s / 512; const bool near = (blk >= 19 && blk <= 24) || (blk >= 119 && blk <= 124);   // the blocks around the two switches
                    if (! near) first = true;
                    if (pass == 2 && near) for (int i = 0; i < 512; ++i) { if (! first) step[sw] = std::max (step[sw], std::abs (b.getSample (0, i) - prev)); prev = b.getSample (0, i); first = false; }
                }
        }
        check (step[1] <= step[0] * 1.15f, "switching DEEP off and on while playing: largest sample step " + juce::String (step[1], 3) + " (" + juce::String (step[0], 3) + " without switching)");
    }

    printf ("\n%d passed, %d failed\n", passes, fails);
    return fails == 0 ? 0 : 1;
}
