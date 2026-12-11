/*
  ==============================================================================
    Mister Master - DeepMaster.h
    (c)(p) 2026 Tully EDM Vibe

    Building blocks of the DEEP engine (Mister Master 1.7):
      LinearPhaseEq   2049-tap linear-phase FIR, redesigned live from a 51-band correction curve
      TonalAnalyser   4096-point FFT long-term spectrum, read as 51 octave-wide windows (1/6-octave steps)
      SixBandSplit    Linkwitz-Riley 4th order split into 6 phase-aligned bands
      FixedDelay      the look-ahead in front of every band compressor
    Everything is allocation-free after prepare().
  ==============================================================================
*/
#pragma once
#include <juce_dsp/juce_dsp.h>
#include "TullyDSP.h"

namespace kmaster
{
    constexpr int kDeepBands = 6;
    constexpr int kTm = 51;                                             // tonal-match bands: 50 Hz .. 16 kHz in 1/6-octave steps
    inline double tmCentre (int b) { return 50.0 * std::pow (2.0, (double) b / 6.0); }

    //==========================================================================
    // Linear-phase equaliser: an FIR whose magnitude follows the correction curve (dB per band, log-frequency
    // interpolation), Blackman-windowed so the ripple stays under 0.05 dB. Delay = kCentre samples at every frequency.
    class LinearPhaseEq
    {
    public:
        static constexpr int kTaps = 2056, kCentre = 1024, kFft = 4096, kUsed = 2 * kCentre + 1;   // kTaps is a multiple of 8 (vectorised sums)

        LinearPhaseEq() : fft (12), spec ((size_t) kFft), out ((size_t) kFft)
        {
            // JUCE's inverse FFT may or may not scale by 1/N: measure it once, so the kernel gain is exact either way
            std::fill (spec.begin(), spec.end(), std::complex<float> (1.0f, 0.0f));
            fft.perform (spec.data(), out.data(), true);
            scale = std::abs (out[0].real()) > 1e-9f ? 1.0f / out[0].real() : 1.0f;
            std::array<float, kTm> flat {}; design (flat);
            reset();
        }
        void prepare (double sampleRate) { sr = sampleRate; }
        void reset() { for (auto& h : hist) h.fill (0.0f); pos = 0; }
        static int getLatency() noexcept { return kCentre; }

        void design (const std::array<float, kTm>& cdb)
        {
            const int half = kFft / 2;
            for (int k = 0; k <= half; ++k)
            {
                const double f = (double) k * sr / (double) kFft;
                const double p = f <= 50.0 ? 0.0 : 6.0 * std::log2 (f / 50.0);
                double db;
                if (p >= (double) (kTm - 1)) db = cdb[(size_t) (kTm - 1)];
                else { const int i = (int) p; const double fr = p - i; db = cdb[(size_t) i] * (1.0 - fr) + cdb[(size_t) (i + 1)] * fr; }
                const float mag = (float) std::pow (10.0, db / 20.0);
                spec[(size_t) k] = { mag, 0.0f };
                if (k > 0 && k < half) spec[(size_t) (kFft - k)] = { mag, 0.0f };
            }
            fft.perform (spec.data(), out.data(), true);   // zero-phase impulse response, centred on index 0
            std::array<float, kTaps> h {};
            for (int j = 0; j < kUsed; ++j)
            {
                const int idx = (j - kCentre + kFft) % kFft;
                const double w = 0.42 - 0.5 * std::cos (2.0 * tdsp::kPi * j / (kUsed - 1)) + 0.08 * std::cos (4.0 * tdsp::kPi * j / (kUsed - 1));
                h[(size_t) j] = out[(size_t) idx].real() * scale * (float) w;
            }
            // y[n] = sum_j h[j] x[n-j]; the window below is oldest-first, so the kernel is stored reversed
            for (int t = 0; t < kTaps; ++t) coef[(size_t) t] = h[(size_t) (kTaps - 1 - t)];
        }

        inline void process (float& l, float& r) noexcept
        {
            l = run (0, l); r = run (1, r);
            pos = (pos + 1) % kTaps;
        }

    private:
        inline float run (int ch, float x) noexcept
        {
            auto& h = hist[(size_t) ch];
            h[(size_t) pos] = h[(size_t) (pos + kTaps)] = x;
            const float* w = h.data() + ((pos + 1) % kTaps);   // oldest .. newest, contiguous
            const float* c = coef.data();
            float acc[8] {};
            for (int t = 0; t < kTaps; t += 8)
                for (int k = 0; k < 8; ++k) acc[k] += c[t + k] * w[t + k];
            return (acc[0] + acc[4]) + (acc[1] + acc[5]) + (acc[2] + acc[6]) + (acc[3] + acc[7]);
        }

        juce::dsp::FFT fft;
        std::vector<std::complex<float>> spec, out;
        std::array<float, kTaps> coef {};
        std::array<std::array<float, 2 * kTaps>, 2> hist {};
        float scale = 1.0f; int pos = 0; double sr = 48000.0;
    };

    //==========================================================================
    // Long-term spectrum of the mid signal, read as octave-wide windows at 1/6-octave steps (so it compares with the
    // octave-band style targets). Only music above the gate counts, and it averages over about 20 s.
    class TonalAnalyser
    {
    public:
        static constexpr int kSize = 4096, kHop = 2048, kBins = kSize / 2 + 1;

        TonalAnalyser() : fft (12), ring ((size_t) kSize, 0.0f), data ((size_t) 2 * kSize, 0.0f), win ((size_t) kSize), ltas ((size_t) kBins, 0.0), prefix ((size_t) kBins + 1, 0.0)
        {
            for (int i = 0; i < kSize; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * (float) tdsp::kPi * (float) i / (float) kSize);
        }
        void prepare (double sampleRate) { sr = sampleRate; hopSecs = (double) kHop / sr; alphaMin = juce::jmin (1.0, hopSecs / 20.0); reset(); }
        void reset() { std::fill (ring.begin(), ring.end(), 0.0f); std::fill (ltas.begin(), ltas.end(), 0.0); w = 0; hopCount = 0; count = 0; gatedSecs = 0.0; updated = false; levelDb.fill (-120.0f); }
        void clearSpectrum() { std::fill (ltas.begin(), ltas.end(), 0.0); count = 0; gatedSecs = 0.0; }

        // `gate`: music is playing (so silence never drags the average down)
        void push (const float* L, const float* R, int n, bool gate) noexcept
        {
            for (int i = 0; i < n; ++i)
            {
                ring[(size_t) w] = 0.5f * (L[i] + R[i]); w = (w + 1) % kSize;
                if (++hopCount >= kHop) { hopCount = 0; analyse (gate); }
            }
        }
        bool ready() const noexcept { return gatedSecs >= 6.0; }
        double heardSeconds() const noexcept { return gatedSecs; }
        bool takeUpdated() noexcept { const bool u = updated; updated = false; return u; }
        double hop() const noexcept { return hopSecs; }
        std::array<float, kTm> levelDb {};   // dB of the octave window around each band centre (not level-calibrated: compare shapes only)

    private:
        void analyse (bool gate) noexcept
        {
            if (! gate) return;
            for (int i = 0; i < kSize; ++i) data[(size_t) i] = ring[(size_t) ((w + i) % kSize)] * win[(size_t) i];
            std::fill (data.begin() + kSize, data.end(), 0.0f);
            fft.performRealOnlyForwardTransform (data.data(), true);
            ++count; gatedSecs += hopSecs;
            const double a = juce::jmax (1.0 / (double) count, alphaMin);
            for (int k = 0; k < kBins; ++k)
            {
                const double re = data[(size_t) (2 * k)], im = data[(size_t) (2 * k + 1)];
                ltas[(size_t) k] += a * (re * re + im * im - ltas[(size_t) k]);
            }
            prefix[0] = 0.0;
            for (int k = 0; k < kBins; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + ltas[(size_t) k];
            const double binHz = sr / (double) kSize, nyq = 0.5 * sr;
            for (int b = 0; b < kTm; ++b)
            {
                const double fc = tmCentre (b);
                int lo = (int) std::floor (fc / 1.41421356 / binHz), hi = (int) std::ceil (juce::jmin (fc * 1.41421356, nyq) / binHz);
                lo = juce::jlimit (1, kBins - 2, lo); hi = juce::jlimit (lo + 2, kBins - 1, hi);     // at least 3 bins wide, even at very high sample rates
                const double e = prefix[(size_t) hi + 1] - prefix[(size_t) lo];
                levelDb[(size_t) b] = (float) (10.0 * std::log10 (e + 1e-20));
            }
            updated = true;
        }

        juce::dsp::FFT fft;
        std::vector<float> ring, data, win;
        std::vector<double> ltas, prefix;
        int w = 0, hopCount = 0; long long count = 0; double gatedSecs = 0, sr = 48000.0, hopSecs = 0.0427, alphaMin = 0.002; bool updated = false;
    };

    //==========================================================================
    // 6 bands (Linkwitz-Riley 4th order) that sum back flat in magnitude and phase. Each early band is passed through
    // the all-pass of every later crossover; an LR4 low + high pair is exactly a 2nd-order all-pass at Q = 0.7071.
    class SixBandSplit
    {
    public:
        static constexpr int kCuts = kDeepBands - 1;
        static const std::array<double, kCuts>& cuts() { static const std::array<double, kCuts> c { 120.0, 400.0, 1200.0, 3500.0, 9000.0 }; return c; }

        void prepare (double sr)
        {
            for (int j = 0; j < kCuts; ++j)
            {
                for (int s = 0; s < 2; ++s) { lp[j][s].set (tdsp::Biquad::LowPass, sr, cuts()[(size_t) j], 0.7071); hp[j][s].set (tdsp::Biquad::HighPass, sr, cuts()[(size_t) j], 0.7071); }
                for (int k = 0; k < j; ++k) ap[k][j].set (tdsp::Biquad::AllPass, sr, cuts()[(size_t) j], 0.7071);    // band k compensates crossover j
            }
            reset();
        }
        void reset()
        {
            for (int j = 0; j < kCuts; ++j) for (int s = 0; s < 2; ++s) { lp[j][s].reset(); hp[j][s].reset(); }
            for (auto& a : ap) for (auto& b : a) b.reset();
        }
        inline void process (float x, int ch, float* band) noexcept
        {
            float rest = x;
            for (int j = 0; j < kCuts; ++j)
            {
                float low = lp[j][1].process (lp[j][0].process (rest, ch), ch);
                rest = hp[j][1].process (hp[j][0].process (rest, ch), ch);
                for (int jj = j + 1; jj < kCuts; ++jj) low = ap[j][jj].process (low, ch);
                band[j] = low;
            }
            band[kCuts] = rest;
        }
    private:
        tdsp::Biquad lp[kCuts][2], hp[kCuts][2], ap[kCuts][kCuts];
    };

    //==========================================================================
    struct FixedDelay
    {
        void prepare (int samples) { d = juce::jmax (0, samples); buf.assign ((size_t) juce::jmax (1, d), 0.0f); pos = 0; }
        void reset() { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }
        inline float process (float x) noexcept
        {
            if (d == 0) return x;
            const float y = buf[(size_t) pos]; buf[(size_t) pos] = x; if (++pos >= d) pos = 0; return y;
        }
        std::vector<float> buf; int d = 0, pos = 0;
    };
}
