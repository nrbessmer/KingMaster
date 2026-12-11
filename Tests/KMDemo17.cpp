/*
  KMDemo17: renders the Mister Master 1.7 (DEEP engine) demo video with the plug-in itself. The real processor masters the
  mix while the real editor is snapshotted 30 times a second (1.5x, so the text is large) with a big caption band under it.
  The length of each scene comes from a text file (one number of seconds per line, made from the voice-over by
  make_mm17_video.py), so the pictures and the spoken words line up. Frames go to ffmpeg as raw BGRA, the sound (exactly what the
  plug-in puts out) to a WAV.
    KMDemo17 mix_unmastered.wav scenes.txt outDir     writes outDir/demo_v.mp4 (no sound) and outDir/demo.wav
*/
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>

static constexpr float SCALE = 1.5f;
static constexpr int EW = 1080, EH0 = 970;
static constexpr int W = (int) (EW * SCALE), EH = (int) (EH0 * SCALE), CAP = 173, H = EH + CAP, FPS = 30;
static constexpr double SR = 48000.0;
static constexpr int SPF = (int) (SR / FPS), BS = SPF / 4;

struct Head : juce::AudioPlayHead
{
    double secs = 0, bpm = 124; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    { PositionInfo q; q.setIsPlaying (playing); q.setTimeInSeconds (secs); q.setBpm (bpm); q.setPpqPosition (secs * bpm / 60.0); q.setTimeSignature (TimeSignature { 4, 4 }); return q; }
};
static void setP (KingMasterProcessor& p, const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }

static void caption (juce::Graphics& g, const juce::String& big, const juce::String& small, float t)
{
    g.setColour (juce::Colour (0xff0b0b14)); g.fillRect (0, EH, W, CAP);
    g.setColour (juce::Colour (0xffffc23d).withAlpha (0.6f)); g.fillRect (0, EH, W, 3);
    const float a = juce::jlimit (0.0f, 1.0f, t / 0.4f);
    g.setColour (juce::Colour (0xffffc23d).withAlpha (a)); g.setFont (juce::Font (juce::FontOptions (50.0f, juce::Font::bold)));
    g.drawFittedText (big, 24, EH + 14, W - 48, 66, juce::Justification::centred, 1, 0.8f);
    g.setColour (juce::Colour (0xffff4fa3).withAlpha (a)); g.setFont (juce::Font (juce::FontOptions (31.0f)));
    g.drawFittedText (small, 24, EH + 90, W - 48, 64, juce::Justification::centred, 2, 0.85f);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 4) { printf ("usage: KMDemo17 mix.wav scenes.txt outDir\n"); return 2; }
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (argv[1])));
    if (! rd) { printf ("cannot read the mix\n"); return 1; }
    juce::AudioBuffer<float> mix (2, (int) rd->lengthInSamples); rd->read (&mix, 0, mix.getNumSamples(), 0, true, true);
    juce::StringArray lines; lines.addLines (juce::File (argv[2]).loadFileAsString());
    juce::Array<double> dur; for (auto& l : lines) if (l.trim().isNotEmpty()) dur.add (l.getDoubleValue());
    const juce::File out (argv[3]); out.createDirectory();
    const double bar = 4 * 60.0 / 124.0;

    const juce::String cmd = "PATH=/opt/homebrew/bin:/usr/local/bin:$PATH ffmpeg -hide_banner -loglevel error -y -f rawvideo -pix_fmt bgra -s " + juce::String (W) + "x" + juce::String (H)
                             + " -r " + juce::String (FPS) + " -i - -c:v libx264 -preset slow -crf 19 -pix_fmt yuv420p \"" + out.getChildFile ("demo_v.mp4").getFullPathName() + "\"";
    FILE* ff = popen (cmd.toRawUTF8(), "w"); if (! ff) { printf ("cannot start ffmpeg\n"); return 1; }
    double total = 0; for (auto d : dur) total += d;
    juce::AudioBuffer<float> all (2, (int) (SR * (total + 5))); all.clear(); int w = 0;
    std::vector<uint8_t> row ((size_t) W * H * 4); juce::AudioBuffer<float> buf (2, BS); juce::MidiBuffer midi;

    KingMasterProcessor p; p.setPlayConfigDetails (2, 2, SR, BS); p.prepareToPlay (SR, BS); Head h; p.setPlayHead (&h);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); auto& ed = *static_cast<KingMasterEditor*> (e.get());
    int at = (int) (8 * bar * SR) / BS * BS;                                  // start in the chorus: LEARN is told to hear the loudest part
    auto feed = [&]
    {
        for (int c = 0; c < 2; ++c) for (int i = 0; i < BS; ++i) buf.setSample (c, i, mix.getSample (c, (at + i) % mix.getNumSamples()));
        h.secs = (double) (at % mix.getNumSamples()) / SR; p.processBlock (buf, midi);
    };
    auto shot = [&] (const juce::String& big, const juce::String& small, float t, juce::Component* hl)
    {
        juce::Image frame (juce::Image::ARGB, W, H, true, juce::SoftwareImageType());
        {
            juce::Graphics g (frame); g.fillAll (juce::Colour (0xff0b0b14));
            g.drawImageAt (ed.createComponentSnapshot (ed.getLocalBounds(), true, SCALE), 0, 0);
            if (hl && hl->isVisible())
            {
                auto r = ed.getLocalArea (hl->getParentComponent(), hl->getBounds()).toFloat().expanded (5.0f) * SCALE; const float pl = 0.6f + 0.4f * std::sin (t * 6.0f);
                g.setColour (juce::Colour (0xffffc23d).withAlpha (pl)); g.drawRoundedRectangle (r, 12.0f, 4.5f);
            }
            caption (g, big, small, t);
        }
        juce::Image::BitmapData bd (frame, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < H; ++y) memcpy (row.data() + (size_t) y * W * 4, bd.getLinePointer (y), (size_t) W * 4);
        fwrite (row.data(), 1, row.size(), ff);
    };
    int sceneNo = 0;
    auto scene = [&] (const juce::String& big, const juce::String& small, juce::Component* hl = nullptr, std::function<void()> action = {}, double actAt = 1e9, std::function<void()> action2 = {}, double act2At = 1e9)
    {
        const double secs = sceneNo < dur.size() ? dur[sceneNo] : 8.0; ++sceneNo;
        bool d1 = false, d2 = false;
        for (int f = 0; f < (int) (secs * FPS); ++f)
        {
            const float t = (float) f / FPS;
            if (! d1 && t >= actAt && action) { action(); d1 = true; }
            if (! d2 && t >= act2At && action2) { action2(); d2 = true; }
            for (int b = 0; b < SPF / BS; ++b) { feed(); for (int c = 0; c < 2; ++c) all.copyFrom (c, w, buf, c, 0, BS); w += BS; at += BS; }
            ed.timerCallback(); shot (big, small, t, hl);
        }
    };

    setP (p, "loudness", 0.0f);                                              // LOW, -14 LUFS: the streaming level, so Stream Check shows a clean verdict
    scene ("Mister Master 1.7", "The new DEEP engine. Press LEARN while the loudest part plays", &ed.learnPanel, [&p] { p.chain.startLearning(); }, 1.5);
    scene ("The green window shows every step", "Tone, six bands, loudness, then it checks its own output", &ed.status);
    scene ("Mastered, and the engine at work", "Six band squeeze, tonal match, rider, mono check, 8x warmth and two limiters", &ed.status);
    {   // a few more passes of the song, played unseen and unheard (they are not in the video), as a real project would loop or bounce
        const int passLen = mix.getNumSamples() / BS * BS;
        for (int pass = 0; pass < 5; ++pass) { at = 0; for (int i = 0; i < passLen; i += BS) { feed(); at += BS; } }
        at = (int) (2 * bar * SR) / BS * BS;
    }
    scene ("DEEP MASTER: on or off", "Off is the classic chain. On is the new engine. No click when you switch", &ed.deepToggle, [&p] { setP (p, "deep", 0.0f); }, 3.5, [&p] { setP (p, "deep", 1.0f); }, 9.5);
    scene ("TONAL MATCH", "Listens to the whole song and nudges 51 bands toward your style. Linear phase", ed.deepK.empty() ? nullptr : ed.deepK[0], [&p] { setP (p, "tonal_match", 1.0f); }, 2.5);
    scene ("LOUDNESS RIDER", "Eases a very loud chorus down so the limiter works no harder than in the verse", ed.deepK.size() > 1 ? ed.deepK[1] : nullptr);
    scene ("MONO GUARD", "Narrows only the bands that would cancel when the song is played in mono", ed.deepK.size() > 2 ? ed.deepK[2] : nullptr);
    scene ("8x oversampled warmth, two limiters", "No harsh aliasing, and the peak stays under your ceiling", ed.dyn.size() > 1 ? ed.dyn[1] : nullptr);
    scene ("Loudness held over the whole song", "Here after a few passes of the song, on the -14 LUFS target. Play or bounce twice before the final bounce", &ed.meter);
    scene ("Stream Check, as before", "How much Spotify, Apple Music, YouTube, TIDAL, Amazon Music and Deezer would turn it down", &ed.stream);
    scene ("Mister Master 1.7", "Mac Audio Unit + VST3 + standalone  -  tullyedmvibe.com");

    pclose (ff);
    auto wf = out.getChildFile ("demo.wav"); wf.deleteFile(); juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> wr (wav.createWriterFor (new juce::FileOutputStream (wf), SR, 2, 24, {}, 0)); if (wr) wr->writeFromAudioSampleBuffer (all, 0, w);
    printf ("done: %.1f s\n", w / SR);
    return 0;
}
