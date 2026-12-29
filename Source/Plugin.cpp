#include <juce_audio_utils/juce_audio_utils.h>
using namespace juce;

// Cada estilo: 4 ritmos de 1 compas y una escala
struct Style { const char* name; int scale[7]; const char* r[4]; int jump; };
static const Style styles[] = {
 {"Hot Techno",     {0,1,3,5,7,8,10}, {"X..x..x...X..x..", "..X-..x.x...X-x.", "X.x...X.x...x.x.", "...X..x.X-..x.x."}, 2},
 {"Mainstage",      {0,2,3,5,7,8,10}, {"X--x--x-X--x--x-", "X-.x-.x.X-x-x-x-", "X---x-x-..X-x-x-", "x.X-.x.X-.x.X-x-"}, 4},
 {"Rave",           {0,1,3,5,7,8,10}, {"XxxXxxXxXxxXxxXx", "X.xxX.xxX.xxXxxx", "Xx.xXx.xXx.xXxXx", "XxXx.xXxXx.xXxXx"}, 2},
 {"Melodic Techno", {0,2,3,5,7,8,10}, {"X-x-x-X-x-x-X-x-", "X--.x--.X---x-x-", "x-X-x-x-X-x-x-x-", "X-----x-X---x-x-"}, 3},
 {"Oscuro",         {0,1,4,5,7,8,11}, {"X...x.X...x..x..", "..X-....X-..x-x.", "X-..x...X...xx..", "X..X..X.....x.x."}, 2}
};
static constexpr int numStyles = 5;

struct Note { int start, len, pitch; bool accent; };
struct Pattern { std::array<Note, 64> notes; int size = 0; };

// Estructura de 4 compases: A (idea), A' (cambia el final), A, B (respuesta que cierra en la tonica)
static Pattern makePattern (int seed, int style, int root, int octave)
{
    Pattern p;
    const auto& st = styles[style];
    Random rng ((int64) seed * 7919 + style);
    const int rA = rng.nextInt (4), rB = (rA + 1 + rng.nextInt (3)) % 4;
    const int anchors[] = { 0, 2, 4, 7 };

    int a[16], b[16], deg = anchors[rng.nextInt (3)];
    auto walk = [&] (int step)
    {
        if (step % 8 == 0) deg = anchors[rng.nextInt (4)];
        else if (rng.nextFloat() > 0.35f) deg = jlimit (-2, 9, deg + rng.nextInt (2 * st.jump + 1) - st.jump);
        return deg;
    };
    for (int i = 0; i < 16; ++i) a[i] = walk (i);
    for (int i = 0; i < 16; ++i) b[i] = i < 8 ? a[i] + (rng.nextBool() ? 2 : 0) : walk (i);

    for (int bar = 0; bar < 4; ++bar)
    {
        const char* r = st.r[bar == 3 ? rB : rA];
        for (int i = 0; i < 16; ++i)
        {
            if (r[i] != 'x' && r[i] != 'X') continue;
            int len = 1;
            while (i + len < 16 && r[i + len] == '-') ++len;
            int d = bar == 3 ? b[i] : a[i];
            if (bar == 1 && i >= 12) d = a[i - 12] + 4;
            bool last = bar == 3;
            for (int j = i + 1; last && j < 16; ++j) if (r[j] == 'x' || r[j] == 'X') last = false;
            if (last) d = 0;
            const int wrapped = (d + 14) % 7, oct = (d + 14) / 7 - 2;
            p.notes[(size_t) p.size++] = { bar * 16 + i, len, 60 + 12 * (octave + oct) + root + st.scale[wrapped], r[i] == 'X' };
        }
    }
    return p;
}

class HotMelody : public AudioProcessor
{
public:
    AudioProcessorValueTreeState params { *this, nullptr, "STATE", layout() };

    static AudioProcessorValueTreeState::ParameterLayout layout()
    {
        StringArray names;
        for (const auto& st : styles) names.add (st.name);
        AudioProcessorValueTreeState::ParameterLayout l;
        l.add (std::make_unique<AudioParameterInt> (ParameterID { "seed", 1 }, "Melodia", 1, 999999, 1),
               std::make_unique<AudioParameterChoice> (ParameterID { "style", 1 }, "Estilo", names, 0),
               std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Tonalidad",
                   StringArray { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }, 5),
               std::make_unique<AudioParameterInt>   (ParameterID { "octave", 1 }, "Octava", -1, 2, 0),
               std::make_unique<AudioParameterFloat> (ParameterID { "gate", 1 }, "Largo", 0.2f, 1.0f, 0.8f),
               std::make_unique<AudioParameterBool>  (ParameterID { "play", 1 }, "Escuchar", false),
               std::make_unique<AudioParameterBool>  (ParameterID { "sound", 1 }, "Sonido interno", true));
        return l;
    }

    HotMelody() : AudioProcessor (BusesProperties().withOutput ("Out", AudioChannelSet::stereo(), true)) {}

    float value (const char* id) const { return params.getRawParameterValue (id)->load(); }
    Pattern current() const { return makePattern ((int) value ("seed"), (int) value ("style"), (int) value ("key"), (int) value ("octave")); }

    void prepareToPlay (double sr, int) override { rate = sr; env = lp = 0; freePos = 0; }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& audio, MidiBuffer& midi) override
    {
        ScopedNoDenormals noDenormals;
        audio.clear(); midi.clear();

        double bpm = 140.0, ppq = freePos;
        bool host = false;
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
            {
                bpm = pos->getBpm().orFallback (140.0);
                if (pos->getIsPlaying()) { host = true; ppq = pos->getPpqPosition().orFallback (freePos); }
            }
        const bool running = host || value ("play") > 0.5f;
        if (! running) freePos = 0;
        const double inc = bpm / (60.0 * rate);
        const auto pat = current();
        const double gate = value ("gate");
        const bool sound = value ("sound") > 0.5f;

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            int index = -1;
            if (running)
            {
                double step = std::fmod ((ppq + i * inc) * 4.0, 64.0);
                if (step < 0) step += 64.0;
                for (int n = 0; n < pat.size; ++n)
                {
                    const auto& note = pat.notes[(size_t) n];
                    if (step >= note.start && step < note.start + note.len * gate) { index = n; break; }
                }
            }
            const int pitch = index < 0 ? -1 : pat.notes[(size_t) index].pitch;

            if (index != lastIndex || pitch != lastPitch)
            {
                if (lastPitch >= 0) midi.addEvent (MidiMessage::noteOff (1, lastPitch), i);
                if (pitch >= 0)
                {
                    const bool accent = pat.notes[(size_t) index].accent;
                    midi.addEvent (MidiMessage::noteOn (1, pitch, (uint8) (accent ? 120 : 92)), i);
                    freq = MidiMessage::getMidiNoteInHertz (pitch);
                    env = accent ? 1.0f : 0.75f;
                }
                lastIndex = index; lastPitch = pitch;
            }

            amp += ((lastPitch >= 0 ? 1.0f : 0.0f) - amp) * 0.005f;
            phase = std::fmod (phase + freq / rate, 1.0);
            env *= (float) std::exp (-1.0 / (0.12 * rate));
            const float saw = (float) (2.0 * phase - 1.0);
            lp += (saw - lp) * jmin (1.0f, (float) (MathConstants<double>::twoPi * (600.0 + 6000.0 * env) / rate));
            const float sub = (float) std::sin (MathConstants<double>::twoPi * phase);
            const float out = sound ? std::tanh (2.5f * (lp + 0.2f * sub)) * amp * 0.35f : 0.0f;
            for (int ch = 0; ch < audio.getNumChannels(); ++ch) audio.setSample (ch, i, out);
        }
        if (running && ! host) freePos += audio.getNumSamples() * inc;
    }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Hot Melody"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock& d) override
    {
        if (auto xml = params.copyState().createXml()) copyXmlToBinary (*xml, d);
    }
    void setStateInformation (const void* d, int size) override
    {
        if (auto xml = getXmlFromBinary (d, size)) params.replaceState (ValueTree::fromXml (*xml));
    }

private:
    double rate = 44100, freePos = 0, phase = 0, freq = 50;
    float env = 0, lp = 0, amp = 0;
    int lastIndex = -1, lastPitch = -1;
};

struct DragBox : Component
{
    std::function<void()> drag;
    bool done = false;
    void paint (Graphics& g) override
    {
        g.setColour (Colour (0xffff4d2e)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
        g.setColour (Colours::black); g.setFont (18.0f);
        g.drawText ("ARRASTRA EL MIDI A TU DAW", getLocalBounds(), Justification::centred);
    }
    void mouseDown (const MouseEvent&) override { done = false; }
    void mouseDrag (const MouseEvent& e) override
    {
        if (! done && e.getDistanceFromDragStart() > 6) { done = true; drag(); }
    }
};

class Editor : public AudioProcessorEditor, public DragAndDropContainer
{
    using Combo = AudioProcessorValueTreeState::ComboBoxAttachment;
    using Slide = AudioProcessorValueTreeState::SliderAttachment;
    using Push  = AudioProcessorValueTreeState::ButtonAttachment;
public:
    explicit Editor (HotMelody& owner) : AudioProcessorEditor (owner), p (owner)
    {
        fill (style, "style");
        seed.setSliderStyle (Slider::IncDecButtons);
        seed.setTextBoxStyle (Slider::TextBoxLeft, false, 90, 28); fill (key, "key");
        for (auto* s : { &octave, &gate })
        {
            s->setSliderStyle (Slider::LinearHorizontal);
            s->setTextBoxStyle (Slider::TextBoxRight, false, 45, 22);
        }
        for (auto* c : std::initializer_list<Component*> { &style, &seed, &fresh, &key, &octave, &gate, &play, &sound, &box })
            addAndMakeVisible (c);
        styleA = std::make_unique<Combo> (p.params, "style", style);
        seedA = std::make_unique<Slide> (p.params, "seed", seed);
        keyA    = std::make_unique<Combo> (p.params, "key", key);
        octA    = std::make_unique<Slide> (p.params, "octave", octave);
        gateA   = std::make_unique<Slide> (p.params, "gate", gate);
        playA   = std::make_unique<Push>  (p.params, "play", play);
        soundA  = std::make_unique<Push>  (p.params, "sound", sound);
        fresh.onClick = [this] { seed.setValue (1 + Random::getSystemRandom().nextInt (999999)); };
        box.drag = [this] { exportMidi(); };
        setSize (520, 270);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff111114));
        g.setColour (Colours::white); g.setFont (26.0f);
        g.drawText ("HOT MELODY", 16, 8, 300, 34, Justification::centredLeft);
        g.setFont (13.0f); g.setColour (Colours::grey);
        g.drawText ("Tonalidad", 16, 92, 80, 24, Justification::centredLeft);
        g.drawText ("Octava", 176, 92, 60, 24, Justification::centredLeft);
        g.drawText ("Largo", 346, 92, 50, 24, Justification::centredLeft);
    }

    void resized() override
    {
        style.setBounds (16, 50, 160, 30); seed.setBounds (186, 50, 160, 30); fresh.setBounds (356, 50, 148, 30);
        key.setBounds (90, 92, 70, 24); octave.setBounds (226, 92, 110, 24); gate.setBounds (388, 92, 116, 24);
        play.setBounds (16, 132, 120, 28); sound.setBounds (150, 132, 160, 28);
        box.setBounds (16, 178, 488, 72);
    }

private:
    void fill (ComboBox& c, const char* id)
    {
        c.addItemList (static_cast<AudioParameterChoice*> (p.params.getParameter (id))->choices, 1);
    }
    void exportMidi()
    {
        const auto pat = p.current();
        const double gateValue = p.value ("gate");
        MidiMessageSequence seq;
        for (int i = 0; i < pat.size; ++i)
        {
            const auto& n = pat.notes[(size_t) i];
            seq.addEvent (MidiMessage::noteOn (1, n.pitch, (uint8) (n.accent ? 120 : 92)), n.start * 240.0);
            seq.addEvent (MidiMessage::noteOff (1, n.pitch), (n.start + n.len * gateValue) * 240.0);
        }
        seq.addEvent (MidiMessage::endOfTrack(), 64 * 240.0);
        seq.updateMatchedPairs();
        MidiFile mf; mf.setTicksPerQuarterNote (960); mf.addTrack (seq);
        auto file = File::getSpecialLocation (File::tempDirectory)
                        .getChildFile ("HotMelody " + style.getText() + " " + String ((int) seed.getValue()) + " " + key.getText() + ".mid");
        file.deleteFile();
        FileOutputStream os (file);
        if (os.openedOk() && mf.writeTo (os))
        {
            os.flush();
            performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
        }
    }

    HotMelody& p;
    ComboBox style, key;
    TextButton fresh { "NUEVA MELODIA" };
    Slider seed, octave, gate;
    ToggleButton play { "Escuchar" }, sound { "Sonido interno" };
    DragBox box;
    std::unique_ptr<Combo> styleA, keyA;
    std::unique_ptr<Slide> seedA, octA, gateA;
    std::unique_ptr<Push> playA, soundA;
};

AudioProcessorEditor* HotMelody::createEditor() { return new Editor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HotMelody(); }
