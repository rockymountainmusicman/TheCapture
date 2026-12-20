#pragma once

#include "PluginProcessor.h"
#include "Look.h"

// Draws one measured response: its energy envelope over time, or its smoothed frequency response.
class ResponseView : public juce::Component
{
public:
    enum Mode { time, frequency };
    ResponseView (Mode m, juce::Colour c) : mode (m), colour (c) {}
    void setResponse (const TheCaptureProcessor::Display* d) { shown = d != nullptr ? *d : TheCaptureProcessor::Display(); has = d != nullptr; repaint(); }
    void paint (juce::Graphics&) override;
private:
    Mode mode;
    juce::Colour colour;
    TheCaptureProcessor::Display shown;
    bool has = false;
};

class BarMeter : public juce::Component
{
public:
    void tick (float peak)
    {
        const float d = juce::Decibels::gainToDecibels (peak, -72.0f);
        level = d > level ? d : juce::jmax (d, level - 2.0f);
        if (peak >= 0.999f) clipHold = 40;
        else if (clipHold > 0) --clipHold;
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff0b0d10));
        g.fillRoundedRectangle (b, 3.0f);
        const float w = b.getWidth() * juce::jlimit (0.0f, 1.0f, (level + 72.0f) / 72.0f);
        g.setColour (clipHold > 0 ? juce::Colour (0xffff4b3e) : level > -6.0f ? juce::Colour (0xffe0b23a) : juce::Colour (0xff47c27a));
        g.fillRoundedRectangle (b.withWidth (w), 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (label + (level > -71.0f ? "  " + juce::String (level, 1) + " dB" : juce::String()), b.reduced (6, 0), juce::Justification::centredLeft);
    }
    juce::String label;
private:
    float level = -72.0f;
    int clipHold = 0;
};

class TheCaptureEditor : public juce::AudioProcessorEditor,
                         private juce::Timer
{
public:
    explicit TheCaptureEditor (TheCaptureProcessor&);
    ~TheCaptureEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Row { juce::Label label; juce::Component* control = nullptr; };

    void timerCallback() override;
    void addRow (const juce::String& title, juce::Component& c, const juce::String& tip = {});
    void setupSlider (juce::Slider&, const char* id, const juce::String& title, const juce::String& suffix, const juce::String& tip = {});
    void setupCombo (juce::ComboBox&, const char* id, const juce::String& title, const juce::String& tip = {});
    void setupToggle (juce::ToggleButton&, const char* id, const juce::String& tip = {});
    void updateEnabled();
    void showReport();
    juce::String progressText() const;
    void chooseFolder();

    PedalLookAndFeel look { juce::Colour (0xffffb347) };   // must stay the first member

    TheCaptureProcessor& processor;
    juce::Component content;   // drawn at a fixed base size and scaled to the window
    static constexpr int baseW = 1180, baseH = 760;

    juce::ComboBox typeBox, mlsBox, outsBox, insBox, formatBox, layoutBox, tsBox, responseBox;
    juce::Slider timeS, repsS, ampS, gapS, delayS, threshS, minS;
    juce::ToggleButton decayT { "Natural decay" }, cropT { "Auto crop" }, normT { "Normalize" }, latT { "Remove latency" },
                       overT { "Overwrite files" }, libT { "Copy to The Workshop IR library" };
    juce::TextButton latBtn { "Measure latency..." }, folderBtn, startBtn { "Start" }, openBtn { "Show files" };
    juce::TextEditor nameEdit, results;
    juce::Label latLabel, progress, hint, sectionA, sectionB, sectionC, rateLabel;
    BarMeter outMeter, inMeterL, inMeterR;
    ResponseView irView { ResponseView::time, juce::Colour (0xffffb347) }, freqView { ResponseView::frequency, juce::Colour (0xff6cc4ff) };
    std::unique_ptr<juce::FileChooser> chooser;

    // Declared after the controls on purpose: members are destroyed in reverse order, so the attachments
    // (which unregister from their controls) go first, while the sliders, boxes and buttons still exist.
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<std::unique_ptr<SA>> sliderAtts;
    std::vector<std::unique_ptr<CA>> comboAtts;
    std::vector<std::unique_ptr<BA>> buttonAtts;

    TheCaptureProcessor::Report report;
    int shownVersion = -1;
    juce::int64 lastPosition = -1;
    int stallTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TheCaptureEditor)
};
