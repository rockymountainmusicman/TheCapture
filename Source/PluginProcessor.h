#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "dsp/CaptureDsp.h"
#include "bookends/Bookends.h"

// TheCapture: measures impulse responses from inside a DAW (or as a standalone app). The plugin plays a sweep or MLS on its output,
// which goes to the gear (or a loudspeaker), and records its input, which comes back from the gear (or a microphone). The
// responses are worked out on a background thread, written as WAV or text files, and optionally copied to The Workshop's IR library.
class TheCaptureProcessor : public juce::AudioProcessor
{
public:
    TheCaptureProcessor();
    ~TheCaptureProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TheCapture"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    umberfield::Bookends bookends { *this, apvts };   // the pedal's booster and Fetzer Valve, around the whole plugin
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // --- measurement (message thread) ---
    enum Phase { idle = 0, running = 1, analysing = 2 };
    juce::String start (bool latencyRun = false);          // returns an error message, or empty when started
    void stop();
    bool isBusy() const { return phase.load() != idle; }
    double getSampleRateNow() const { return sr; }
    cap::Settings currentSettings() const;                 // from the parameters, at the current sampling rate

    // what the editor shows while it runs
    std::atomic<int> phase { idle };
    std::atomic<juce::int64> position { 0 }, totalLength { 0 };
    std::atomic<bool> latencyRunActive { false };
    std::atomic<float> outPeak { 0.0f }, inPeak[2] { { 0.0f }, { 0.0f } };    // editor reads with exchange (0)

    // results of the last measurement
    struct Display
    {
        juce::String name;                          // "L", "LR", "mono" ...
        std::vector<float> envelopeDb;              // 600 points over the response, dB re. the largest sample
        std::vector<float> magnitudeDb;             // 400 points, 20 Hz .. 20 kHz on a log scale, 1/6-octave smoothed
        double seconds = 0.0;
    };
    struct Report
    {
        bool ok = false;
        juce::StringArray lines;                    // shown under the displays
        std::vector<Display> responses;
        juce::Array<juce::File> files;
    };
    Report getReport() const { const juce::ScopedLock sl (reportLock); return report; }
    int reportVersion() const { return reportCounter.load(); }

    // settings that are not parameters
    juce::File getFolder() const;
    void setFolder (const juce::File&);
    juce::String getBaseName() const;
    void setBaseName (const juce::String&);
    int getLatencySamples() const { return (int) state.getProperty ("latency", 0); }
    double getLatencyRate() const { return (double) state.getProperty ("latencyRate", 0.0); }
    static juce::File workshopIrLibrary();         // AppData / Roaming / The Workshop / IRs

    // A short log of what the plugin did (AppData / Roaming / TheCapture / TheCapture-log.txt), so the last line before a
    // host crash shows what was going on. Each line is written and flushed at once; the file is restarted when it passes 256 kB.
    static void logStep (const juce::String& what);

private:
    class Worker;
    void analyse();                                // on the worker thread
    void finish (Report);
    juce::Array<juce::File> writeFiles (const cap::Result&, juce::StringArray& lines, juce::String& error);

    double sr = 48000.0;
    juce::ValueTree state { "CaptureSettings" };

    // the measurement in progress (set up on the message thread before 'phase' goes to running)
    cap::Settings settings;
    std::vector<float> stimulus;
    std::vector<std::vector<float>> recording;
    std::atomic<float> peakAfterDelay[2] { { 0.0f }, { 0.0f } };
    std::unique_ptr<Worker> worker;
    juce::SpinLock bufferLock;                     // held by the audio thread while it uses stimulus / recording
    std::shared_ptr<std::atomic<bool>> alive { std::make_shared<std::atomic<bool>> (true) };   // for callbacks that may outlive the plugin

    juce::CriticalSection reportLock;
    Report report;
    std::atomic<int> reportCounter { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TheCaptureProcessor)
};
