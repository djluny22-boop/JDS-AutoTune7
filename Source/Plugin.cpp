#include <juce_audio_utils/juce_audio_utils.h>
#include "PitchCorrector.h"

using APVTS = juce::AudioProcessorValueTreeState;
static const juce::StringArray noteNames { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
static const juce::StringArray scaleNames { "Cromatica","Mayor","Menor","Menor armonica","Pentatonica mayor","Pentatonica menor" };
static const int scaleMasks[] = { 0xFFF, 0xAB5, 0x5AD, 0x9AD, 0x295, 0x4A9 };
static const juce::StringArray rangeNames { "Soprano","Alto / Tenor","Baritono / Bajo","Instrumento" };
static const float ranges[][2] = { {160,1100}, {100,800}, {65,500}, {65,1100} };

class Processor : public juce::AudioProcessor {
public:
    APVTS apvts { *this, nullptr, "JDS", layout() };
    PitchCorrector core;
    std::atomic<float> shownNote { -1 }, shownInput { -1 };
    std::vector<int> held;

    Processor() : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo(), true)
                                                  .withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}

    static APVTS::ParameterLayout layout() {
        APVTS::ParameterLayout p;
        auto f = [&](const char* id, const char* name, float lo, float hi, float def, float step) {
            p.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,1}, name, juce::NormalisableRange<float>(lo,hi,step), def)); };
        auto c = [&](const char* id, const char* name, const juce::StringArray& items, int def) {
            p.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{id,1}, name, items, def)); };
        f("retune","Retune Speed",0,400,20,1); f("flex","Flex Tune",0,100,0,1); f("human","Humanize",0,100,0,1);
        f("trans","Transpose",-12,12,0,1); f("formant","Formant",-7,7,0,0.1f); f("a4","Afinacion A4",430,450,440,0.1f);
        c("key","Tono",noteNames,0); c("scale","Escala",scaleNames,0); c("range","Rango vocal",rangeNames,1);
        p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"midi",1}, "Modo MIDI", false));
        for (int i = 0; i < 12; ++i)
            p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"n" + juce::String(i),1}, "Nota " + noteNames[i], true));
        return p;
    }
    float get(const juce::String& id) const { return apvts.getRawParameterValue(id)->load(); }

    int range = -1;
    void setRange() {
        range = (int)get("range");
        core.prepare(getSampleRate(), ranges[range][0], ranges[range][1]);
        setLatencySamples(core.getLatency());
    }
    void prepareToPlay(double, int) override { held.clear(); held.reserve(128); setRange(); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        const auto o = l.getMainOutputChannelSet();
        return o == l.getMainInputChannelSet() && (o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals nd;
        if ((int)get("range") != range) setRange();
        for (const auto meta : midi) {
            const auto m = meta.getMessage();
            if (m.isNoteOn()) held.push_back(m.getNoteNumber());
            else if (m.isNoteOff()) held.erase(std::remove(held.begin(), held.end(), m.getNoteNumber()), held.end());
            else if (m.isAllNotesOff() || m.isAllSoundOff()) held.clear();
        }
        Settings s;
        s.retuneMs = get("retune"); s.flex = get("flex"); s.humanize = get("human");
        s.transpose = get("trans"); s.formant = get("formant"); s.a4 = get("a4");
        const int key = (int)get("key"), sm = scaleMasks[(int)get("scale")];
        s.noteMask = 0;
        for (int i = 0; i < 12; ++i)
            if ((sm & (1 << ((i - key + 12) % 12))) && get("n" + juce::String(i)) > 0.5f) s.noteMask |= 1 << i;
        if (get("midi") > 0.5f) { if (held.empty()) s.noteMask = 0; else s.midiNote = held.back(); }
        core.process(buf.getWritePointer(0), buf.getNumChannels() > 1 ? buf.getWritePointer(1) : nullptr, buf.getNumSamples(), s);
        shownNote = core.targetMidi; shownInput = core.detectedMidi;
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "JDS AutoTune"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override { if (auto x = apvts.copyState().createXml()) copyXmlToBinary(*x, d); }
    void setStateInformation(const void* d, int n) override {
        if (auto x = getXmlFromBinary(d, n)) apvts.replaceState(juce::ValueTree::fromXml(*x));
    }
};

static const juce::Colour ink(0xff15130f), gold(0xffe8c15a), aqua(0xff45e0c0), cream(0xfff6ecd2);

struct Look : juce::LookAndFeel_V4 {
    Look() {
        setColour(juce::ComboBox::backgroundColourId, ink); setColour(juce::ComboBox::textColourId, cream);
        setColour(juce::ComboBox::outlineColourId, gold); setColour(juce::PopupMenu::backgroundColourId, ink);
        setColour(juce::Slider::textBoxTextColourId, cream); setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::TextButton::buttonColourId, juce::Colour(0xff39342a)); setColour(juce::TextButton::buttonOnColourId, aqua);
        setColour(juce::TextButton::textColourOffId, cream); setColour(juce::TextButton::textColourOnId, ink);
    }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override {
        auto b = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(4);
        const float r = juce::jmin(b.getWidth(), b.getHeight()) / 2, a = a0 + pos * (a1 - a0);
        const auto c = b.getCentre();
        juce::Path arc; arc.addCentredArc(c.x, c.y, r - 2, r - 2, 0, a0, a, true);
        g.setColour(aqua); g.strokePath(arc, juce::PathStrokeType(4));
        g.setGradientFill(juce::ColourGradient { juce::Colour(0xff8d877b), c.x, c.y - r, juce::Colour(0xff2b2822), c.x, c.y + r, false });
        g.fillEllipse(c.x - r + 9, c.y - r + 9, 2 * r - 18, 2 * r - 18);
        g.setColour(cream); g.drawLine({ c.getPointOnCircumference(r * 0.35f, a), c.getPointOnCircumference(r - 12, a) }, 3);
    }
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer {
    Processor& p; Look look;
    struct Knob { juce::Slider s; juce::Label l; std::unique_ptr<APVTS::SliderAttachment> a; };
    Knob knobs[6];
    juce::ComboBox boxes[3];
    std::unique_ptr<APVTS::ComboBoxAttachment> boxAtt[3];
    juce::TextButton notes[12], midi { "MIDI" };
    std::unique_ptr<APVTS::ButtonAttachment> noteAtt[12], midiAtt;
public:
    explicit Editor(Processor& proc) : AudioProcessorEditor(proc), p(proc) {
        setLookAndFeel(&look);
        const char* ids[] = { "retune","flex","human","trans","formant","a4" };
        const char* names[] = { "RETUNE SPEED","FLEX TUNE","HUMANIZE","TRANSPOSE","FORMANT","A4 (Hz)" };
        for (int i = 0; i < 6; ++i) {
            auto& k = knobs[i];
            k.s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            k.a = std::make_unique<APVTS::SliderAttachment>(p.apvts, ids[i], k.s);
            k.l.setText(names[i], juce::dontSendNotification);
            k.l.setJustificationType(juce::Justification::centred); k.l.setColour(juce::Label::textColourId, gold);
            addAndMakeVisible(k.s); addAndMakeVisible(k.l);
        }
        const char* bids[] = { "range","key","scale" };
        for (int i = 0; i < 3; ++i) {
            boxes[i].addItemList(i == 0 ? rangeNames : i == 1 ? noteNames : scaleNames, 1);
            boxAtt[i] = std::make_unique<APVTS::ComboBoxAttachment>(p.apvts, bids[i], boxes[i]);
            addAndMakeVisible(boxes[i]);
        }
        for (int i = 0; i < 12; ++i) {
            notes[i].setButtonText(noteNames[i]); notes[i].setClickingTogglesState(true);
            noteAtt[i] = std::make_unique<APVTS::ButtonAttachment>(p.apvts, "n" + juce::String(i), notes[i]);
            addAndMakeVisible(notes[i]);
        }
        midi.setClickingTogglesState(true);
        midiAtt = std::make_unique<APVTS::ButtonAttachment>(p.apvts, "midi", midi);
        addAndMakeVisible(midi);
        setSize(820, 500); startTimerHz(30);
    }
    ~Editor() override { setLookAndFeel(nullptr); }
    void timerCallback() override { repaint(20, 100, 540, 230); }

    void paint(juce::Graphics& g) override {
        g.setGradientFill(juce::ColourGradient { juce::Colour(0xfff3d782), 0, 0, juce::Colour(0xff9c7420), 820, 500, false }); g.fillAll();
        g.setColour(ink); g.setFont(juce::FontOptions(30.0f, juce::Font::bold));
        g.drawText("JDS AutoTune", 24, 12, 260, 36, juce::Justification::left);
        for (auto r : { juce::Rectangle<int>(20,100,540,230), juce::Rectangle<int>(575,100,225,380), juce::Rectangle<int>(20,345,540,135) })
            g.fillRoundedRectangle(r.toFloat(), 14);
        const float tn = p.shownNote, in = p.shownInput;
        g.setColour(cream); g.setFont(juce::FontOptions(100.0f, juce::Font::bold));
        g.drawText(tn < 0 ? "--" : noteNames[(int)tn % 12] + juce::String((int)tn / 12 - 1), 20, 105, 540, 105, juce::Justification::centred);
        g.setColour(gold.withAlpha(0.5f)); g.fillRect(90, 237, 400, 2); g.fillRect(289, 225, 2, 26);
        g.setFont(juce::FontOptions(14.0f));
        g.drawText("-100", 70, 248, 40, 18, juce::Justification::centred);
        g.drawText("+100 cents", 455, 248, 80, 18, juce::Justification::centred);
        if (tn >= 0 && in >= 0) {
            const float cents = juce::jlimit(-100.0f, 100.0f, (in - tn) * 100.0f);
            g.setColour(aqua); g.fillRoundedRectangle(285 + cents * 2, 226, 10, 24, 3);
        }
    }
    void resized() override {
        boxes[0].setBounds(300, 56, 170, 28); boxes[1].setBounds(480, 56, 80, 28);
        boxes[2].setBounds(575, 56, 225, 28); midi.setBounds(20, 56, 80, 28);
        auto place = [&](int i, int x, int y, int w, int h) { knobs[i].l.setBounds(x, y, w, 20); knobs[i].s.setBounds(x, y + 20, w, h); };
        place(0, 595, 112, 185, 180);
        place(1, 578, 340, 110, 110); place(2, 687, 340, 110, 110);
        for (int i = 3; i < 6; ++i) place(i, 40 + (i - 3) * 175, 362, 150, 92);
        // Teclado de notas permitidas
        const int white[] = { 0,2,4,5,7,9,11 }, black[] = { 1,3,6,8,10 }, bx[] = { 0,1,3,4,5 };
        for (int i = 0; i < 7; ++i) notes[white[i]].setBounds(90 + i * 58, 300, 54, 24);
        for (int i = 0; i < 5; ++i) notes[black[i]].setBounds(119 + bx[i] * 58, 273, 54, 24);
    }
};

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
