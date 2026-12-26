#pragma once
// Bookends in a JUCE plugin. What each plugin does with it (the same few lines everywhere):
//   parameters   Bookends::with (createLayout()) adds the switch (off by default) and the volume, last, so automation keeps its order
//   processor    a member after the value tree: umberfield::Bookends bookends { *this, apvts };
//   prepare      bookends.prepare (sampleRate);
//   processBlock const auto bookended = bookends.around (buffer);    first line: the booster now, the Fetzer Valve on the way out
//   state        bookends.off(); before a saved state is put back, so songs from before Bookends open without it
//   editor       return umberfield::withBookends (new Editor (*this), apvts);    the strip under the panel (BookendsStrip.h)
#include "BookendsDsp.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace umberfield
{
class Bookends
{
public:
    using Tree = juce::AudioProcessorValueTreeState;
    static constexpr const char* switchId = "bookends";
    static constexpr const char* volumeId = "bookendsVolume";

    // where the stages go: around the plugin; both behind it (instruments, which have nothing coming in); or both in front (a
    // limiter, whose ceiling has to stay the last word)
    enum class Place { around, behind, inFront };

    static Tree::ParameterLayout with (Tree::ParameterLayout layout)
    {
        // a two-way choice rather than AudioParameterBool, which reports in-between values that a saved session then rounds
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { switchId, 1 }, "Bookends", juce::StringArray { "Off", "On" }, 0));
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { volumeId, 1 }, "Bookends Volume",
            juce::NormalisableRange<float> (-24.0f, 18.0f, 0.1f), 0.0f, juce::AudioParameterFloatAttributes().withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1); })
                .withValueFromStringFunction ([] (const juce::String& t) { return t.trim().getFloatValue(); })));
        return layout;
    }

    // every parameter but these two: choosing a factory preset leaves Bookends as it is
    static juce::Array<juce::AudioProcessorParameter*> others (const juce::Array<juce::AudioProcessorParameter*>& all)
    {
        juce::Array<juce::AudioProcessorParameter*> list;
        for (auto* p : all)
            if (auto* q = dynamic_cast<juce::AudioProcessorParameterWithID*> (p); q == nullptr || (q->paramID != switchId && q->paramID != volumeId)) list.add (p);
        return list;
    }

    Bookends (juce::AudioProcessor& p, Tree& t, Place where = Place::around)
        : processor (p), tree (t), place (where), on (t.getRawParameterValue (switchId)), volume (t.getRawParameterValue (volumeId)), bypass (t.getRawParameterValue ("bypass"))
    {
        jassert (on != nullptr && volume != nullptr);
    }

    void prepare (double rate) { front.prepare (rate); back.prepare (rate); }

    void off() { for (auto* id : { switchId, volumeId }) if (auto* p = tree.getParameter (id)) p->setValueNotifyingHost (p->getDefaultValue()); }

    class Around
    {
    public:
        Around (Bookends& b, juce::AudioBuffer<float>& a) : bookends (b), buffer (a) { bookends.before (buffer); }
        ~Around() { bookends.after (buffer); }
    private:
        Bookends& bookends; juce::AudioBuffer<float>& buffer;
        JUCE_DECLARE_NON_COPYABLE (Around)
    };
    [[nodiscard]] Around around (juce::AudioBuffer<float>& buffer) { return { *this, buffer }; }

private:
    bool playing() const { return on->load() > 0.5f && (bypass == nullptr || bypass->load() < 0.5f); }

    void before (juce::AudioBuffer<float>& b)
    {
        const juce::ScopedNoDenormals noDenormals; const int channels = juce::jmin (2, processor.getMainBusNumInputChannels(), b.getNumChannels());
        if (place == Place::behind || channels < 1) return;
        front.process (b.getArrayOfWritePointers(), channels, b.getNumSamples(), playing());
        if (place == Place::inFront) back.process (b.getArrayOfWritePointers(), channels, b.getNumSamples(), playing(), gain());
    }
    void after (juce::AudioBuffer<float>& b)
    {
        const juce::ScopedNoDenormals noDenormals; const int channels = juce::jmin (2, processor.getMainBusNumOutputChannels(), b.getNumChannels());
        if (place == Place::inFront || channels < 1) return;
        if (place == Place::behind) front.process (b.getArrayOfWritePointers(), channels, b.getNumSamples(), playing());
        back.process (b.getArrayOfWritePointers(), channels, b.getNumSamples(), playing(), gain());
    }
    double gain() const { return juce::Decibels::decibelsToGain ((double) volume->load()); }

    juce::AudioProcessor& processor; Tree& tree; const Place place;
    std::atomic<float>*on, *volume, *bypass;
    bookends::Front front; bookends::Back back;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Bookends)
};
}
