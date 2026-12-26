#pragma once
// The Bookends strip: a bar of dark Bakelite and brass under the plugin's own panel, with the switch and the volume knob.
// It wraps the plugin's editor, so the panel itself is untouched: same shape, same size, with the strip added below.
#include "Bookends.h"
#include "BookendsFonts.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace umberfield
{
class BookendsStrip final : public juce::Component
{
public:
    static constexpr int baseHeight = 38;

    explicit BookendsStrip (juce::AudioProcessorValueTreeState& t)
    {
        lever.setClickingTogglesState (true); lever.setTitle ("Bookends");
        lever.setTooltip ("Umberto's hand-built pedal around this plugin: the booster in front, the Fetzer Valve behind");
        lever.onStateChange = [this] { repaint(); };
        knob.setSliderStyle (juce::Slider::RotaryVerticalDrag); knob.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0); knob.setTitle ("Bookends Volume");
        knob.setTooltip ("The volume knob ahead of the Fetzer Valve. 0 dB is as loud as without Bookends; higher is louder and warmer. Double-click for 0");
        knob.onValueChange = [this] { repaint(); };
        for (auto* c : { (juce::Component*) &lever, (juce::Component*) &knob }) addAndMakeVisible (c);
        leverLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (t, Bookends::switchId, lever);
        knobLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (t, Bookends::volumeId, knob);
        knob.setDoubleClickReturnValue (true, 0.0);
        setOpaque (true);
    }

    void resized() override
    {
        const float s = unit(), right = (float) getWidth() - gripRoom * s;
        lever.setBounds (juce::Rectangle<float> (8 * s, 3 * s, 182 * s, 34 * s).toNearestInt());                          // the name and lamp are part of the switch
        knob.setBounds (juce::Rectangle<float> (right - 82 * s, 4 * s, 32 * s, 32 * s).toNearestInt());
    }

    void paint (juce::Graphics& g) override
    {
        const float s = unit(), w = (float) getWidth() / s; const bool on = lever.getToggleState();
        g.addTransform (juce::AffineTransform::scale (s));
        const float h = baseHeight;
        g.setGradientFill ({ juce::Colour (0xff33251b), 0, 0, juce::Colour (0xff17100b), 0, h, false }); g.fillRect (0.0f, 0.0f, w + 1, h + 1);
        g.setColour (brass); g.fillRect (0.0f, 1.0f, w + 1, 1.6f); g.setColour (brass.withAlpha (0.45f)); g.fillRect (0.0f, 4.0f, w + 1, 0.7f);

        // the lamp
        const juce::Rectangle<float> lamp (14, 14, 12, 12);
        if (on) { g.setGradientFill ({ red.withAlpha (0.55f), 20, 20, red.withAlpha (0.0f), 34, 20, true }); g.fillEllipse (lamp.expanded (8)); }
        g.setColour (brass); g.fillEllipse (lamp.expanded (1.6f));
        g.setGradientFill ({ on ? juce::Colour (0xffffb08a) : juce::Colour (0xff6b2a20), 17.5f, 17, on ? red : juce::Colour (0xff2e0f0b), 24, 25, true }); g.fillEllipse (lamp);

        // the name
        g.setFont (titleFont (17.0f)); g.setColour (on ? juce::Colour (0xfff6dfa4) : brass); g.drawText ("BOOKENDS", juce::Rectangle<float> (35, 5, 104, 31), juce::Justification::centredLeft, false);

        // the lever, thrown right for on
        const juce::Rectangle<float> plate (146, 12, 36, 16);
        g.setColour (juce::Colour (0xff0d0806)); g.fillRoundedRectangle (plate, 8); g.setColour (brass); g.drawRoundedRectangle (plate, 8, 1.2f);
        const float x = on ? plate.getRight() - 8 : plate.getX() + 8;
        g.setColour (brass.darker (0.5f)); g.drawLine (plate.getCentreX(), plate.getCentreY(), x, plate.getCentreY(), 5);
        g.setGradientFill ({ juce::Colour (0xfffff0c4), x - 3, 16, juce::Colour (0xff9a7431), x + 4, 26, true }); g.fillEllipse (x - 7, plate.getCentreY() - 7, 14, 14);

        // the signal's way through, where there is room for it
        const float right = w - gripRoom, from = 200, to = right - 150;
        if (to - from > 250)
        {
            const float mid = (from + to) * 0.5f; g.setFont (smallFont (11.5f)); g.setColour (on ? cream : cream.withAlpha (0.5f));
            g.drawText ("SUPER BOOST", juce::Rectangle<float> (mid - 125, 6, 90, 30), juce::Justification::centredRight, false);
            g.drawText ("FETZER VALVE", juce::Rectangle<float> (mid + 35, 6, 90, 30), juce::Justification::centredLeft, false);
            g.setColour (on ? brass : brass.withAlpha (0.55f));
            for (int side : { -1, 1 })                                                                                    // two brass bookends
            {
                const float d = (float) side, e = mid + d * 25;
                juce::Path p; p.startNewSubPath (e, 31); p.lineTo (e, 9); p.lineTo (e - d * 4, 9); p.lineTo (e - d * 4, 27); p.lineTo (e - d * 14, 27); p.lineTo (e - d * 14, 31); p.closeSubPath(); g.fillPath (p);
            }
            const juce::Colour spines[] { juce::Colour (0xff8c2f22), juce::Colour (0xff2f5a4c), juce::Colour (0xffb58a3a), juce::Colour (0xff34456b) };
            const float tall[] { 16, 13, 17, 14 };
            for (int i = 0; i < 4; ++i) { g.setColour (spines[i].withAlpha (on ? 1.0f : 0.55f)); g.fillRect (mid - 18 + (float) i * 9.0f, 26.5f - tall[i], 8.2f, tall[i]); }
        }

        // the volume knob
        g.setFont (smallFont (11.5f)); g.setColour (on ? cream : cream.withAlpha (0.5f));
        g.drawText ("VOLUME", juce::Rectangle<float> (right - 138, 6, 50, 30), juce::Justification::centredRight, false);
        const float v = (float) knob.getValue();
        g.drawText ((v > 0.04f ? "+" : "") + juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB", juce::Rectangle<float> (right - 45, 6, 50, 30), juce::Justification::centredLeft, false);
        const juce::Point<float> c (right - 66, 20.5f); const float turn = juce::degreesToRadians (-140.0f + 280.0f * (float) knob.valueToProportionOfLength (v));
        g.setColour (brass); g.fillEllipse (c.x - 13.5f, c.y - 13.5f, 27, 27);
        g.setGradientFill ({ juce::Colour (0xff5a4335), c.x - 5, c.y - 7, juce::Colour (0xff120b07), c.x + 6, c.y + 11, true }); g.fillEllipse (c.x - 12, c.y - 12, 24, 24);
        g.setColour (cream); g.drawLine ({ c.getPointOnCircumference (4, turn), c.getPointOnCircumference (11, turn) }, 2.2f);
    }

private:
    // the pictures are painted by the strip, in one go; these two only take the mouse and the keyboard
    struct Lever final : public juce::ToggleButton { void paintButton (juce::Graphics& g, bool, bool) override { if (hasKeyboardFocus (true)) focus (g, *this); } };
    struct Knob final : public juce::Slider { void paint (juce::Graphics& g) override { if (hasKeyboardFocus (true)) focus (g, *this); } };
    static void focus (juce::Graphics& g, juce::Component& c) { g.setColour (cream.withAlpha (0.35f)); g.drawRoundedRectangle (c.getLocalBounds().toFloat().reduced (1), 4, 1); }

    float unit() const { return (float) getHeight() / (float) baseHeight; }
    static juce::Font face (juce::Typeface::Ptr t, float size) { return juce::Font (juce::FontOptions (t).withHeight (size)); }
    juce::Font titleFont (float size) const { return face (title, size); }
    juce::Font smallFont (float size) const { return face (small, size); }

    static constexpr float gripRoom = 24.0f;                                                                              // the window's corner grip
    static inline const juce::Colour brass { 0xffc9a052 }, cream { 0xfff3e6c8 }, red { 0xffe2412a };
    juce::Typeface::Ptr title = juce::Typeface::createSystemTypefaceFor (bookends::fonts::title, sizeof (bookends::fonts::title)),
                        small = juce::Typeface::createSystemTypefaceFor (bookends::fonts::small, sizeof (bookends::fonts::small));
    Lever lever; Knob knob;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> leverLink;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> knobLink;
};

class BookendsEditor final : public juce::AudioProcessorEditor
{
public:
    BookendsEditor (juce::AudioProcessorEditor* panelToWrap, juce::AudioProcessorValueTreeState& t)
        : AudioProcessorEditor (*panelToWrap->getAudioProcessor()), panel (panelToWrap), strip (t)
    {
        const bool grip = panel->resizableCorner != nullptr, resizes = panel->isResizable();
        const int w = panel->getWidth(), h = panel->getHeight();
        panel->setResizable (resizes, false);                               // the grip moves to the corner of the whole window
        ratio = (double) BookendsStrip::baseHeight / juce::jmax (1, w);
        addAndMakeVisible (*panel); addAndMakeVisible (strip);
        setResizable (resizes, grip); takeLimits();
        arranging = false; setSize (w, h + stripHeight (w));
    }

    ~BookendsEditor() override { arranging = true; }

    juce::AudioProcessorEditor* inside() const { return panel.get(); }   // the plugin's own panel

    void resized() override
    {
        if (arranging) return;
        const juce::ScopedValueSetter<bool> scope (arranging, true);
        auto r = getLocalBounds(); strip.setBounds (r.removeFromBottom (stripHeight (getWidth()))); panel->setBounds (r);
    }

    // the panel changed its own size (a section folded, a preset with its own size): the window follows
    void childBoundsChanged (juce::Component* c) override
    {
        if (arranging || c != panel.get()) return;
        const int w = panel->getWidth(), h = panel->getHeight();
        { const juce::ScopedValueSetter<bool> scope (arranging, true); takeLimits(); }
        setSize (w, h + stripHeight (w)); resized();
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff17100b)); }

private:
    // a panel with a fixed shape keeps it, and the strip grows along; beside a freely stretching one the strip stays the same height
    bool shaped() const { return panel->getConstrainer() != nullptr && panel->getConstrainer()->getFixedAspectRatio() > 0.0; }
    int stripHeight (int width) const { return shaped() ? juce::jmax (24, juce::roundToInt (ratio * width)) : BookendsStrip::baseHeight; }

    void takeLimits()
    {
        auto* own = panel->getConstrainer();
        if (own == nullptr || ! panel->isResizable()) return;
        getConstrainer()->setFixedAspectRatio (0.0);
        const int minW = own->getMinimumWidth(), maxW = own->getMaximumWidth();
        setResizeLimits (minW, own->getMinimumHeight() + stripHeight (minW), maxW, own->getMaximumHeight() + stripHeight (maxW));
        if (shaped()) getConstrainer()->setFixedAspectRatio (1.0 / (1.0 / own->getFixedAspectRatio() + ratio));
    }

    bool arranging = true; double ratio = 0.05;
    std::unique_ptr<juce::AudioProcessorEditor> panel;
    BookendsStrip strip;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BookendsEditor)
};

inline juce::AudioProcessorEditor* withBookends (juce::AudioProcessorEditor* panel, juce::AudioProcessorValueTreeState& t) { return new BookendsEditor (panel, t); }
}
