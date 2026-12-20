#include "PluginEditor.h"

namespace
{
    const juce::Colour accent { 0xffffb347 };
    const juce::Colour panel  { 0x10ffffff };
}

//==============================================================================
void ResponseView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0b1012));
    g.fillRoundedRectangle (b, 6.0f);
    g.setFont (juce::FontOptions (10.0f));

    const float top = b.getY() + 6.0f, bottom = b.getBottom() - 16.0f, left = b.getX() + 30.0f, right = b.getRight() - 6.0f;
    const double dbTop = mode == time ? 0.0 : 6.0, dbBottom = mode == time ? -120.0 : -48.0;
    auto yFor = [&] (double d) { return top + (bottom - top) * (float) juce::jlimit (0.0, 1.0, (dbTop - d) / (dbTop - dbBottom)); };

    for (double d = dbTop; d >= dbBottom; d -= (mode == time ? 20.0 : 6.0))
    {
        g.setColour (juce::Colour (0x18ffffff));
        g.drawHorizontalLine ((int) yFor (d), left, right);
        g.setColour (juce::Colours::grey);
        g.drawText (juce::String ((int) d), (int) b.getX() + 2, (int) yFor (d) - 6, 26, 12, juce::Justification::right);
    }

    if (mode == frequency)
    {
        auto xFor = [&] (double f) { return left + (right - left) * (float) (std::log (f / 20.0) / std::log (1000.0)); };
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            g.setColour (juce::Colour (0x18ffffff));
            g.drawVerticalLine ((int) xFor (f), top, bottom);
            g.setColour (juce::Colours::grey);
            g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), (int) xFor (f) - 16, (int) bottom + 2, 32, 12, juce::Justification::centred);
        }
    }
    else if (has && shown.seconds > 0.0)
    {
        const double step = shown.seconds > 4.0 ? 1.0 : shown.seconds > 1.0 ? 0.25 : shown.seconds > 0.2 ? 0.05 : 0.01;
        for (double t = step; t < shown.seconds; t += step)
        {
            const float x = left + (right - left) * (float) (t / shown.seconds);
            g.setColour (juce::Colour (0x18ffffff));
            g.drawVerticalLine ((int) x, top, bottom);
            g.setColour (juce::Colours::grey);
            g.drawText (juce::String (t, step < 0.05 ? 2 : (step < 1.0 ? 2 : 0)) + " s", (int) x - 22, (int) bottom + 2, 44, 12, juce::Justification::centred);
        }
    }

    g.setColour (juce::Colours::lightgrey);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (mode == time ? "IMPULSE RESPONSE (level over time)" : "FREQUENCY RESPONSE (1/6 octave)", (int) left + 6, (int) top + 2, 300, 14, juce::Justification::left);

    const auto& pts = mode == time ? shown.envelopeDb : shown.magnitudeDb;
    if (! has || pts.empty())
    {
        g.setColour (juce::Colours::grey);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("No measurement yet", b, juce::Justification::centred);
        return;
    }
    juce::Path p;
    for (size_t i = 0; i < pts.size(); ++i)
    {
        const float x = left + (right - left) * (float) i / (float) (pts.size() - 1);
        const float y = yFor (pts[i]);
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    if (mode == time)
    {
        juce::Path fill (p);
        fill.lineTo (right, bottom); fill.lineTo (left, bottom); fill.closeSubPath();
        g.setColour (colour.withAlpha (0.18f));
        g.fillPath (fill);
    }
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (1.8f));
}

//==============================================================================
TheCaptureEditor::TheCaptureEditor (TheCaptureProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    TheCaptureProcessor::logStep ("window opening");
    setLookAndFeel (&look);

    for (auto* l : { &sectionA, &sectionB, &sectionC })
    {
        l->setColour (juce::Label::textColourId, accent);
        l->setFont (juce::FontOptions (13.0f, juce::Font::bold));
        content.addAndMakeVisible (*l);
    }
    sectionA.setText ("MEASUREMENT", juce::dontSendNotification);
    sectionB.setText ("PROCESSING", juce::dontSendNotification);
    sectionC.setText ("FILES", juce::dontSendNotification);

    setupCombo (typeBox, "type", "Signal", "Sine sweep: best for loudspeakers, amps and reverbs (ignores distortion). MLS: noise, needs the same "
                                           "interface for playing and recording and a strictly linear device.");
    setupSlider (timeS, "time", "Sweep time", " s", "At least as long as the decay of what you measure");
    setupCombo (mlsBox, "mlsbits", "MLS length", "At least as long as the decay; the response is this long");
    setupSlider (repsS, "reps", "MLS repeats", "", "More repeats are averaged: less noise");
    setupSlider (ampS, "amp", "Level", " dB", "Level of the test signal. Keep loudspeakers gentle");
    setupSlider (gapS, "gap", "Gap", " s", "Silence after each output, so the decay can finish. The response is sweep time + gap long");
    setupSlider (delayS, "delay", "Start delay", " s", "Wait before the first signal (time to leave the room)");
    setupCombo (outsBox, "outs", "Outputs", "Mono plays on both outputs. Two outputs play left, then right (true stereo with two inputs)");
    setupCombo (insBox, "ins", "Inputs", "Two inputs record a stereo response");

    setupToggle (decayT, "decay", "Finds where the tail sinks into the noise and fades the rest at the tail's own decay rate, "
                                  "so the response ends naturally instead of in hiss. Also reports the RT60.");
    addRow ({}, decayT);
    setupToggle (cropT, "crop", "Cuts silence before the response starts and after it ends (below the threshold)");
    addRow ({}, cropT);
    setupSlider (threshS, "thresh", "Crop threshold", " dB");
    setupToggle (normT, "normalize", "Raises the loudest sample of all channels to 0 dB (the same gain for every channel)");
    addRow ({}, normT);
    setupToggle (latT, "latcomp", "Takes the measured round trip (Measure latency) off the start of each response");
    addRow ({}, latT);
    latBtn.setTooltip ("Connect output 1 straight to input 1 with a cable, then click: measures the round trip through the DAW and interface");
    latBtn.onClick = [this]
    {
        const auto err = processor.start (true);
        if (err.isNotEmpty()) progress.setText (err, juce::dontSendNotification);
    };
    addRow ({}, latBtn);
    latLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    latLabel.setFont (juce::FontOptions (12.0f));
    addRow ({}, latLabel);
    setupSlider (minS, "minlevel", "Min input", " dB", "If an input peaks below this, no files are written (a muted mic or a loose cable). -150 = off");

    folderBtn.onClick = [this] { chooseFolder(); };
    folderBtn.setTooltip ("Folder the files are written to");
    addRow ("Folder", folderBtn);
    nameEdit.setText (processor.getBaseName(), false);
    nameEdit.setTextToShowWhenEmpty ("capture", juce::Colours::grey);
    nameEdit.onTextChange = [this] { processor.setBaseName (nameEdit.getText()); };
    addRow ("File name", nameEdit, "Without the folder or extension. Mono files get _L / _R, true stereo _LL, _LR...");
    setupCombo (formatBox, "format", "Format");
    setupCombo (layoutBox, "layout", "Save as", "One stereo file, separate L and R mono files, or both");
    setupCombo (tsBox, "tsorder", "True stereo", "Channel order of a 4-channel true stereo file");
    setupToggle (overT, "overwrite", "Without this, a new capture never replaces a file: it gets the next number");
    addRow ({}, overT);
    setupToggle (libT, "tolib", "Also puts the WAV files in AppData / Roaming / The Workshop / IRs, where The Sculptor's load dialog starts");
    addRow ({}, libT);

    startBtn.setColour (juce::TextButton::buttonColourId, accent.withAlpha (0.65f));
    startBtn.onClick = [this]
    {
        if (processor.isBusy()) { processor.stop(); return; }
        const auto err = processor.start (false);
        if (err.isNotEmpty()) progress.setText (err, juce::dontSendNotification);
    };
    content.addAndMakeVisible (startBtn);
    openBtn.onClick = [this]
    {
        TheCaptureProcessor::logStep ("Show files");
        if (! report.files.isEmpty()) report.files.getFirst().revealToUser();
        else processor.getFolder().startAsProcess();
    };
    content.addAndMakeVisible (openBtn);

    // the capture is made at the rate the host runs at: show it, and where to change it
    rateLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    rateLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    rateLabel.setTooltip (juce::JUCEApplicationBase::isStandaloneApp()
                              ? "Change it under Options (top left of this window) / Audio/MIDI Settings"
                              : "Captures are made at the DAW project's sampling rate: change it in the DAW's audio or project settings");
    content.addAndMakeVisible (rateLabel);

    progress.setColour (juce::Label::textColourId, juce::Colour (0xffe8b84a));
    progress.setFont (juce::FontOptions (14.0f));
    content.addAndMakeVisible (progress);
    outMeter.label = "OUT"; inMeterL.label = "IN L"; inMeterR.label = "IN R";
    for (auto* m : { &outMeter, &inMeterL, &inMeterR }) content.addAndMakeVisible (*m);

    responseBox.onChange = [this]
    {
        const int i = responseBox.getSelectedId() - 1;
        const auto* d = juce::isPositiveAndBelow (i, (int) report.responses.size()) ? &report.responses[(size_t) i] : nullptr;
        irView.setResponse (d);
        freqView.setResponse (d);
    };
    content.addAndMakeVisible (responseBox);
    content.addAndMakeVisible (irView);
    content.addAndMakeVisible (freqView);

    results.setMultiLine (true, true);
    results.setReadOnly (true);
    results.setScrollbarsShown (true);
    results.setFont (juce::FontOptions (13.0f));
    results.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0b0d10));
    content.addAndMakeVisible (results);

    hint.setText ("In the DAW: send this track's output to the gear (or loudspeaker) and bring the gear (or microphone) back into this "
                  "track's input, with input monitoring on so the plugin hears it. Turn any interface monitor mix down. "
                  "Keep the record level below 0 dB.", juce::dontSendNotification);
    hint.setColour (juce::Label::textColourId, juce::Colours::grey);
    hint.setFont (juce::FontOptions (12.0f));
    hint.setJustificationType (juce::Justification::topLeft);
    content.addAndMakeVisible (hint);

    for (auto* c : { (juce::Component*) &typeBox, (juce::Component*) &outsBox, (juce::Component*) &insBox, (juce::Component*) &cropT })
        if (auto* box = dynamic_cast<juce::ComboBox*> (c)) box->onChange = [this, box] { TheCaptureProcessor::logStep ("choice changed: " + box->getText()); updateEnabled(); };
    cropT.onStateChange = [this] { updateEnabled(); };

    addAndMakeVisible (content);
    setResizable (true, true);
    setResizeLimits (baseW / 2, baseH / 2, baseW * 2, baseH * 2);
    getConstrainer()->setFixedAspectRatio ((double) baseW / (double) baseH);
    setSize (baseW * 9 / 10, baseH * 9 / 10);
    updateEnabled();
    startTimerHz (20);
}

TheCaptureEditor::~TheCaptureEditor()
{
    TheCaptureProcessor::logStep ("window closing");
    stopTimer();
    setLookAndFeel (nullptr);
}

void TheCaptureEditor::addRow (const juce::String& title, juce::Component& c, const juce::String& tip)
{
    auto row = std::make_unique<Row>();
    row->label.setText (title, juce::dontSendNotification);
    row->label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    row->label.setFont (juce::FontOptions (13.0f));
    row->control = &c;
    if (tip.isNotEmpty())
        if (auto* tc = dynamic_cast<juce::SettableTooltipClient*> (&c)) tc->setTooltip (tip);
    content.addAndMakeVisible (row->label);
    content.addAndMakeVisible (c);
    rows.push_back (std::move (row));
}

void TheCaptureEditor::setupSlider (juce::Slider& s, const char* id, const juce::String& title, const juce::String& suffix, const juce::String& tip)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 72, 20);
    s.setTextValueSuffix (suffix);
    addRow (title, s, tip);
    sliderAtts.push_back (std::make_unique<SA> (processor.apvts, id, s));
}

void TheCaptureEditor::setupCombo (juce::ComboBox& b, const char* id, const juce::String& title, const juce::String& tip)
{
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (processor.apvts.getParameter (id)))
        b.addItemList (p->choices, 1);
    addRow (title, b, tip);
    comboAtts.push_back (std::make_unique<CA> (processor.apvts, id, b));
}

void TheCaptureEditor::setupToggle (juce::ToggleButton& t, const char* id, const juce::String& tip)
{
    t.setTooltip (tip);
    buttonAtts.push_back (std::make_unique<BA> (processor.apvts, id, t));
}

void TheCaptureEditor::updateEnabled()
{
    const bool sweep = typeBox.getSelectedItemIndex() == 0;
    timeS.setEnabled (sweep);
    mlsBox.setEnabled (! sweep);
    repsS.setEnabled (! sweep);
    threshS.setEnabled (cropT.getToggleState());
    tsBox.setEnabled (outsBox.getSelectedItemIndex() == 1 && insBox.getSelectedItemIndex() == 1);
}

void TheCaptureEditor::chooseFolder()
{
    TheCaptureProcessor::logStep ("folder chooser");
    chooser = std::make_unique<juce::FileChooser> ("Folder for the captures", processor.getFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f != juce::File()) processor.setFolder (f);
                          });
}

juce::String TheCaptureEditor::progressText() const
{
    const auto ph = processor.phase.load();
    if (ph == TheCaptureProcessor::analysing) return "Working out the response...";
    if (ph != TheCaptureProcessor::running) return {};

    const auto s = processor.currentSettings();
    const double fs = processor.getSampleRateNow();
    const auto pos = processor.position.load();
    const double total = (double) processor.totalLength.load() / fs;
    juce::String what = "Starting";
    if (pos >= s.delayLength())
    {
        const auto rel = pos - s.delayLength();
        const int o = (int) juce::jmin ((juce::int64) s.outputs - 1, rel / juce::jmax (1, s.slotLength()));
        const auto inSlot = rel - (juce::int64) o * s.slotLength();
        const juce::String out = s.outputs == 1 ? juce::String() : (o == 0 ? " on the left output" : " on the right output");
        if (inSlot < s.stimulusLength())
            what = (s.type == cap::Settings::sweep ? "Sweep" : "MLS") + out + "  " + juce::String (inSlot / fs, 1) + " / " + juce::String (s.stimulusLength() / fs, 1) + " s";
        else
            what = "Gap (letting it decay)" + out;
    }
    if (processor.latencyRunActive.load()) what = "Measuring latency: " + what;
    return what + "     " + juce::String (pos / fs, 1) + " of " + juce::String (total, 1) + " s";
}

void TheCaptureEditor::showReport()
{
    TheCaptureProcessor::logStep ("showing the report");
    report = processor.getReport();
    shownVersion = processor.reportVersion();
    results.setText (report.lines.joinIntoString ("\n"), false);
    responseBox.clear (juce::dontSendNotification);
    for (size_t i = 0; i < report.responses.size(); ++i) responseBox.addItem (report.responses[i].name, (int) i + 1);
    if (! report.responses.empty()) responseBox.setSelectedId (1, juce::sendNotificationSync);
    else { irView.setResponse (nullptr); freqView.setResponse (nullptr); }
    progress.setText (report.ok ? "Done." : "Finished, see below.", juce::dontSendNotification);
}

void TheCaptureEditor::timerCallback()
{
    outMeter.tick (processor.outPeak.exchange (0.0f));
    inMeterL.tick (processor.inPeak[0].exchange (0.0f));
    inMeterR.tick (processor.inPeak[1].exchange (0.0f));

    const bool busy = processor.isBusy();
    startBtn.setButtonText (busy ? "Stop" : "Start");
    latBtn.setEnabled (! busy);

    if (processor.phase.load() == TheCaptureProcessor::running)
    {
        // the host has to keep running this plugin (input monitoring on): warn if the audio has stopped arriving
        const auto pos = processor.position.load();
        stallTicks = pos == lastPosition ? stallTicks + 1 : 0;
        lastPosition = pos;
        progress.setText (stallTicks > 30 ? "No audio is arriving: the host is not running this plugin. Turn input monitoring on for "
                                            "this track (or start the transport)."
                                          : progressText(), juce::dontSendNotification);
    }
    else if (processor.phase.load() == TheCaptureProcessor::analysing)
        progress.setText (progressText(), juce::dontSendNotification);

    if (processor.reportVersion() != shownVersion && ! busy) showReport();

    const int lat = processor.getLatencySamples();
    const double rate = processor.getLatencyRate();
    latLabel.setText (rate > 0.0 ? "Round trip: " + juce::String (lat) + " samples (" + juce::String (1000.0 * lat / rate, 1) + " ms) at "
                                   + juce::String ((int) rate) + " Hz"
                                 : "Round trip not measured yet", juce::dontSendNotification);
    folderBtn.setButtonText (processor.getFolder().getFullPathName());
    rateLabel.setText ("Sample rate: " + juce::String (juce::roundToInt (processor.getSampleRateNow())) + " Hz"
                       + (juce::JUCEApplicationBase::isStandaloneApp() ? "  (Options > Audio/MIDI Settings)" : "  (set by the DAW)"),
                       juce::dontSendNotification);
}

void TheCaptureEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff111317));
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) baseW));
    g.setColour (accent);
    g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    g.drawText ("TheCapture", 24, 12, 220, 40, juce::Justification::centredLeft);
    g.setColour (juce::Colours::grey);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Impulse response capture: sweep or MLS, mono, stereo or true stereo", 220, 12, 520, 40, juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("version " JucePlugin_VersionString, 26, 44, 120, 14, juce::Justification::centredLeft);   // shows which build is installed
    g.setColour (panel);
    g.fillRoundedRectangle (juce::Rectangle<float> (16.0f, 60.0f, 430.0f, (float) baseH - 76.0f), 10.0f);
}

void TheCaptureEditor::resized()
{
    const float scale = (float) getWidth() / (float) baseW;
    content.setBounds (0, 0, baseW, baseH);
    content.setTransform (juce::AffineTransform::scale (scale));

    // left: the settings, in three sections
    auto left = juce::Rectangle<int> (28, 68, 406, baseH - 92);
    const int rowH = 24;
    size_t r = 0;
    auto place = [&] (int count)
    {
        for (int i = 0; i < count && r < rows.size(); ++i, ++r)
        {
            auto line = left.removeFromTop (rowH);
            auto& row = *rows[r];
            if (row.label.getText().isEmpty()) row.control->setBounds (line.reduced (0, 2));
            else { row.label.setBounds (line.removeFromLeft (110)); row.control->setBounds (line.reduced (0, 2)); }
        }
    };
    sectionA.setBounds (left.removeFromTop (22)); place (9); left.removeFromTop (8);
    sectionB.setBounds (left.removeFromTop (22)); place (8); left.removeFromTop (8);
    sectionC.setBounds (left.removeFromTop (22)); place (7);

    // right: start, meters, progress, the two views and the results
    auto right = juce::Rectangle<int> (464, 16, baseW - 480, baseH - 32);
    auto top = right.removeFromTop (44);
    startBtn.setBounds (top.removeFromRight (130).reduced (0, 4));
    top.removeFromRight (10);
    openBtn.setBounds (top.removeFromRight (100).reduced (0, 6));
    top.removeFromRight (10);
    rateLabel.setBounds (top);
    right.removeFromTop (8);
    auto meters = right.removeFromTop (22);
    const int mw = (meters.getWidth() - 16) / 3;
    outMeter.setBounds (meters.removeFromLeft (mw)); meters.removeFromLeft (8);
    inMeterL.setBounds (meters.removeFromLeft (mw)); meters.removeFromLeft (8);
    inMeterR.setBounds (meters);
    right.removeFromTop (6);
    progress.setBounds (right.removeFromTop (24));
    right.removeFromTop (4);
    auto sel = right.removeFromTop (26);
    responseBox.setBounds (sel.removeFromLeft (160));
    right.removeFromTop (6);
    irView.setBounds (right.removeFromTop (190));
    right.removeFromTop (8);
    freqView.setBounds (right.removeFromTop (190));
    right.removeFromTop (8);
    hint.setBounds (right.removeFromBottom (50));
    right.removeFromBottom (6);
    results.setBounds (right);
}
