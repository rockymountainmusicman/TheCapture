#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Shared look for the pedal plugins: dark panels, a glowing accent arc and a pointer knob.
class PedalLookAndFeel : public juce::LookAndFeel_V4
{
public:
    explicit PedalLookAndFeel (juce::Colour accentColour) : accent (accentColour)
    {
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff22232a));
        setColour (juce::ComboBox::outlineColourId, accent.withAlpha (0.5f));
        setColour (juce::ComboBox::textColourId, juce::Colours::white);
        setColour (juce::ComboBox::arrowColourId, accent);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1b1c22));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.35f));
        setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0x33ffffff));
        setColour (juce::Slider::thumbColourId, accent);
        setColour (juce::Slider::trackColourId, accent);
        setColour (juce::Slider::backgroundColourId, juce::Colour (0xff2b2b2f));
        setColour (juce::ToggleButton::tickColourId, accent);
        setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle, juce::Slider&) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (6.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
        const auto centre = bounds.getCentre();
        const float angle = startAngle + sliderPos * (endAngle - startAngle);

        // knob body
        const float body = radius * 0.78f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff45454b), centre.x, centre.y - body,
                                                 juce::Colour (0xff17171a), centre.x, centre.y + body, false));
        g.fillEllipse (centre.x - body, centre.y - body, body * 2.0f, body * 2.0f);
        g.setColour (juce::Colour (0x40000000));
        g.drawEllipse (centre.x - body, centre.y - body, body * 2.0f, body * 2.0f, 1.5f);

        // value arc
        juce::Path track;
        track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff2b2b2f));
        g.strokePath (track, juce::PathStrokeType (3.5f));

        juce::Path value;
        value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, angle, true);
        g.setColour (accent);
        g.strokePath (value, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));

        // pointer
        juce::Path pointer;
        pointer.addRoundedRectangle (-1.8f, -body * 0.92f, 3.6f, body * 0.5f, 1.5f);
        g.setColour (juce::Colours::white);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    }

private:
    juce::Colour accent;
};
