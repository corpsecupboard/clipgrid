#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>

constexpr int N = 4;            // 4 tracks x 4 scenes
constexpr double quantum = 4.0; // launch on the next bar (assumes 4/4)

struct Clip { juce::AudioBuffer<float> audio; juce::File file; double beats = 4.0; };

class Proc : public juce::AudioProcessor
{
public:
    Proc() : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true))
    {
        formats.registerBasicFormats();
        for (auto& p : pending) p = -2;   // -2 nothing queued, -1 stop, 0..3 row
        for (auto& p : playing) p = -1;
    }

    Clip clips[N][N];                     // [row][track]
    std::array<std::atomic<int>, N> pending, playing;
    std::atomic<double> bpm { 120.0 };
    juce::SpinLock lock;

    void load (int r, int t, const juce::File& f, double beats = 0)
    {
        std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (f));
        if (rd == nullptr || rd->lengthInSamples < 2 || rd->lengthInSamples > rd->sampleRate * 120) return;
        juce::AudioBuffer<float> b ((int) juce::jmin (2u, rd->numChannels), (int) rd->lengthInSamples);
        rd->read (&b, 0, b.getNumSamples(), 0, true, true);
        if (beats <= 0)
            beats = juce::jmax (1.0, (double) juce::roundToInt (b.getNumSamples() / rd->sampleRate * bpm.load() / 60.0));
        const juce::SpinLock::ScopedLockType sl (lock);
        clips[r][t].audio = std::move (b);
        clips[r][t].file = f;
        clips[r][t].beats = beats;
    }
    void clear (int r, int t)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        clips[r][t] = Clip();
        if (playing[t] == r) playing[t] = -1;
    }
    bool filled (int r, int t) const { return clips[r][t].audio.getNumSamples() > 0; }
    void launch (int r, int t) { pending[t] = filled (r, t) ? r : -1; }
    void scene (int r)         { for (int t = 0; t < N; ++t) launch (r, t); }
    void stopAll()             { for (auto& p : pending) p = -1; }

    void prepareToPlay (double sampleRate, int) override { sr = sampleRate; freeBeat = 0; }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals nd;
        out.clear();
        for (const auto m : midi)
        {
            const auto msg = m.getMessage();
            if (! msg.isNoteOn()) continue;
            const int n = msg.getNoteNumber() - 36;
            if (n >= 0 && n < N * N)       launch (n / N, n % N);
            else if (n >= 16 && n < 20)    scene (n - 16);
            else if (n == 20)              stopAll();
        }
        midi.clear();

        double ppq = freeBeat;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                if (auto b = pos->getBpm()) bpm = *b;
                if (pos->getIsPlaying())
                    if (auto p = pos->getPpqPosition()) ppq = *p;
            }
        const double inc = bpm.load() / (60.0 * sr);
        freeBeat = ppq + inc * out.getNumSamples();

        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (! sl.isLocked()) return;

        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            const double beat = ppq + i * inc;
            const bool bar = std::floor (beat / quantum) != std::floor ((beat - inc) / quantum);
            for (int t = 0; t < N; ++t)
            {
                bool switched = false;
                if (bar)
                {
                    const int q = pending[t].exchange (-2);
                    if (q != -2) { playing[t] = q; switched = true; }
                }
                float s[2] = { 0, 0 };
                const int r = playing[t];
                if (r >= 0 && filled (r, t))
                {
                    const auto& c = clips[r][t];
                    double phase = std::fmod (beat, c.beats) / c.beats;
                    if (phase < 0) phase += 1.0;
                    const int len = c.audio.getNumSamples();
                    const double x = phase * len;
                    const int a = (int) x % len, b = (a + 1) % len;
                    const float f = (float) (x - std::floor (x));
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const auto* d = c.audio.getReadPointer (juce::jmin (ch, c.audio.getNumChannels() - 1));
                        s[ch] = d[a] + f * (d[b] - d[a]);
                    }
                }
                for (int ch = 0; ch < juce::jmin (2, out.getNumChannels()); ++ch)
                {
                    if (switched) tail[t][ch] = last[t][ch] - s[ch];  // de-click
                    last[t][ch] = s[ch] + tail[t][ch];
                    tail[t][ch] *= 0.99f;
                    out.addSample (ch, i, last[t][ch]);
                }
            }
        }
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement x ("grid");
        for (int r = 0; r < N; ++r)
            for (int t = 0; t < N; ++t)
                if (filled (r, t))
                {
                    auto* e = x.createNewChildElement ("clip");
                    e->setAttribute ("r", r); e->setAttribute ("t", t);
                    e->setAttribute ("file", clips[r][t].file.getFullPathName());
                    e->setAttribute ("beats", clips[r][t].beats);
                }
        copyXmlToBinary (x, dest);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto x = getXmlFromBinary (data, size))
            for (auto* e : x->getChildIterator())
            {
                const int r = e->getIntAttribute ("r"), t = e->getIntAttribute ("t");
                if (r >= 0 && r < N && t >= 0 && t < N)
                    load (r, t, juce::File (e->getStringAttribute ("file")), e->getDoubleAttribute ("beats"));
            }
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "ClipGrid"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

private:
    juce::AudioFormatManager formats;
    double sr = 44100, freeBeat = 0;
    float last[N][2] {}, tail[N][2] {};
};

// Columns 0..3 are tracks, column 4 is scene launch; bottom row stops.
class Editor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit Editor (Proc& pr) : AudioProcessorEditor (pr), p (pr) { setSize (600, 360); startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1e1e1e));
        for (int r = 0; r <= N; ++r)
            for (int c = 0; c <= N; ++c)
            {
                auto box = juce::Rectangle<int> (c * getWidth() / 5, r * getHeight() / 5,
                                                 getWidth() / 5, getHeight() / 5).reduced (3);
                auto col = juce::Colour (0xff333333);
                juce::String text;
                if (r == N)      text = c == N ? "STOP ALL" : "Stop " + juce::String (c + 1);
                else if (c == N) text = "Scene " + juce::String (r + 1);
                else if (p.filled (r, c))
                {
                    text = p.clips[r][c].file.getFileNameWithoutExtension()
                         + " (" + juce::String (p.clips[r][c].beats) + " beats)";
                    col = p.playing[c] == r ? juce::Colour (0xff3fae5a)
                        : p.pending[c] == r ? juce::Colour (0xffd99a2b) : juce::Colour (0xff55677a);
                }
                else text = "+";
                g.setColour (col);
                g.fillRoundedRectangle (box.toFloat(), 4.0f);
                g.setColour (juce::Colours::white);
                g.drawFittedText (text, box.reduced (4), juce::Justification::centred, 2);
            }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int c = juce::jlimit (0, N, e.x * 5 / getWidth());
        const int r = juce::jlimit (0, N, e.y * 5 / getHeight());
        if (r == N)      { if (c == N) p.stopAll(); else p.pending[c] = -1; }
        else if (c == N) p.scene (r);
        else if (e.mods.isPopupMenu()) p.clear (r, c);
        else if (p.filled (r, c))      p.launch (r, c);
        else
        {
            chooser = std::make_unique<juce::FileChooser> ("Load loop", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [this, r, c] (const juce::FileChooser& fc)
                { if (fc.getResult().existsAsFile()) p.load (r, c, fc.getResult()); });
        }
    }

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override
    {
        const int c = x * 5 / getWidth(), r = y * 5 / getHeight();
        if (c >= 0 && c < N && r >= 0 && r < N) p.load (r, c, juce::File (files[0]));
    }

private:
    void timerCallback() override { repaint(); }
    Proc& p;
    std::unique_ptr<juce::FileChooser> chooser;
};

juce::AudioProcessorEditor* Proc::createEditor() { return new Editor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
