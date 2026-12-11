// KMBench: real-time factor of Mister Master, DEEP engine vs classic. Usage: KMBench mix.wav
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/PluginProcessor.h"
#include <cstdio>
int main (int, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    {   // where does an impulse come out of the 8x oversampler, and where does the 1.5 ms limiter put it?
        juce::dsp::Oversampling<float> os (2, 3, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        os.initProcessing (512);
        float a[512] {}, b[512] {}; a[10] = 0.5f; float* ch[2] { a, b };
        juce::dsp::AudioBlock<float> blk (ch, 2, 0, 512);
        float best = 0; int at = -1; os.processSamplesUp (blk); os.processSamplesDown (blk);
        for (int i = 0; i < 512; ++i) if (std::abs (a[i]) > best) { best = std::abs (a[i]); at = i; }
        printf ("oversampler: reported %.3f, impulse peak comes out %d samples late\n", os.getLatencyInSamples(), at - 10);
    }
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (argv[1])));
    const int N = juce::jmin ((int) r->lengthInSamples, 48000 * 20);
    juce::AudioBuffer<float> src (2, N); r->read (&src, 0, N, 0, true, true);
    for (int deep = 1; deep >= 0; --deep)
    {
        KingMasterProcessor p; p.setPlayConfigDetails (2, 2, 48000.0, 512); p.prepareToPlay (48000.0, 512);
        auto* q = p.apvts.getParameter ("deep"); q->setValueNotifyingHost (deep ? 1.0f : 0.0f);
        juce::MidiBuffer m; juce::AudioBuffer<float> b (2, 512);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int rep = 0; rep < (getenv ("KMB_REPS") ? atoi (getenv ("KMB_REPS")) : 1); ++rep) for (int s = 0; s + 512 <= N; s += 512)
        { b.copyFrom (0, 0, src, 0, s, 512); b.copyFrom (1, 0, src, 1, s, 512); p.processBlock (b, m); }
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        printf ("%s: %.0f ms for %.1f s of audio = %.1f%% of one core, latency %d samples\n", deep ? "DEEP   " : "CLASSIC", ms, N / 48000.0 * (getenv ("KMB_REPS") ? atoi (getenv ("KMB_REPS")) : 1), 100.0 * ms / (N / 48.0 * (getenv ("KMB_REPS") ? atoi (getenv ("KMB_REPS")) : 1)), p.getLatencySamples());
    }
}
