#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "bookends/BookendsStrip.h"

namespace
{
    using APF = juce::AudioParameterFloat;
    using APC = juce::AudioParameterChoice;
    using APB = juce::AudioParameterBool;
    using API = juce::AudioParameterInt;

    std::unique_ptr<APF> fl (const char* id, const char* name, juce::NormalisableRange<float> r, float def, int decimals, const char* unit)
    {
        return std::make_unique<APF> (juce::ParameterID { id, 1 }, name, r, def,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([decimals] (float v, int) { return juce::String (v, decimals); })
                .withValueFromStringFunction ([] (const juce::String& t) { return t.getFloatValue(); })
                .withLabel (unit));
    }

    juce::StringArray mlsChoices()
    {
        juce::StringArray s;
        for (int b = 8; b <= 20; ++b) s.add (juce::String ((1 << b) - 1) + " samples");
        return s;
    }

    float raw (const juce::AudioProcessorValueTreeState& a, const char* id) { return a.getRawParameterValue (id)->load(); }
}

// The measurement runs on the audio thread (play and record); the maths and the files are done here, on a background thread.
class TheCaptureProcessor::Worker : public juce::Thread
{
public:
    explicit Worker (TheCaptureProcessor& p) : juce::Thread ("TheCapture analysis"), owner (p) {}
    void run() override
    {
        while (! threadShouldExit())
        {
            if (owner.phase.load() == analysing) { owner.analyse(); return; }
            if (owner.phase.load() == idle) return;            // stopped
            wait (40);
        }
    }
private:
    TheCaptureProcessor& owner;
};

juce::AudioProcessorValueTreeState::ParameterLayout TheCaptureProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<APC> (juce::ParameterID { "type", 1 }, "Signal", juce::StringArray { "Sine sweep", "MLS (noise)" }, 0));
    l.add (fl ("time",  "Sweep time",  { 0.1f, 60.f, 0.1f, 0.5f }, 5.f, 1, "s"));
    l.add (std::make_unique<APC> (juce::ParameterID { "mlsbits", 1 }, "MLS length", mlsChoices(), 7));      // 32767
    l.add (std::make_unique<API> (juce::ParameterID { "reps", 1 }, "MLS repetitions", 2, 10, 2));
    l.add (fl ("amp",   "Level",       { -96.f, 0.f, 0.1f }, -6.f, 1, "dB"));
    l.add (fl ("gap",   "Gap",         { 0.f, 60.f, 0.1f, 0.5f }, 5.f, 1, "s"));
    l.add (fl ("delay", "Start delay", { 0.f, 60.f, 0.1f, 0.5f }, 0.5f, 1, "s"));
    l.add (std::make_unique<APC> (juce::ParameterID { "outs", 1 }, "Outputs", juce::StringArray { "1 (mono, on both outputs)", "2 (left, then right)" }, 0));
    l.add (std::make_unique<APC> (juce::ParameterID { "ins", 1 },  "Inputs",  juce::StringArray { "1 (input 1)", "2 (stereo)" }, 0));

    l.add (std::make_unique<APB> (juce::ParameterID { "decay", 1 },  "Natural decay", true));
    l.add (std::make_unique<APB> (juce::ParameterID { "crop", 1 },   "Auto crop", false));
    l.add (fl ("thresh", "Crop threshold", { -96.f, -6.f, 0.5f }, -60.f, 1, "dB"));
    l.add (std::make_unique<APB> (juce::ParameterID { "normalize", 1 }, "Normalize", true));
    l.add (std::make_unique<APB> (juce::ParameterID { "latcomp", 1 }, "Remove latency", false));
    l.add (fl ("minlevel", "Minimum input level", { -150.f, 0.f, 0.5f }, -60.f, 1, "dB"));

    l.add (std::make_unique<APC> (juce::ParameterID { "format", 1 }, "Format",
        juce::StringArray { "WAV 24-bit", "WAV 16-bit", "WAV 32-bit float", "Text (.txt)" }, 0));
    l.add (std::make_unique<APC> (juce::ParameterID { "layout", 1 }, "Save as",
        juce::StringArray { "One file (stereo / multi-channel)", "One file per output", "Separate mono files (L and R)", "Both: one file and mono files" }, 0));
    l.add (std::make_unique<APC> (juce::ParameterID { "tsorder", 1 }, "True stereo order",
        juce::StringArray { "LL, LR, RL, RR", "LL, RR, LR, RL", "LL, LR, RR, RL" }, 0));
    l.add (std::make_unique<APB> (juce::ParameterID { "overwrite", 1 }, "Overwrite files", false));
    l.add (std::make_unique<APB> (juce::ParameterID { "tolib", 1 }, "Copy to The Workshop IR library", true));
    return l;
}

TheCaptureProcessor::TheCaptureProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", umberfield::Bookends::with (createLayout()))
{
    state.setProperty ("folder", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("TheCapture").getFullPathName(), nullptr);
    state.setProperty ("name", "capture", nullptr);
    logStep (juce::String ("plugin created in ") + juce::PluginHostType().getHostDescription()
             + (juce::PluginHostType::getPluginLoadedAs() == juce::AudioProcessor::wrapperType_Standalone ? " (standalone)" : ""));
}

TheCaptureProcessor::~TheCaptureProcessor()
{
    logStep ("plugin closing");
    alive->store (false);
    phase = idle;
    if (worker != nullptr) worker->stopThread (30000);   // the analysis checks for 'idle' between responses
}

bool TheCaptureProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    const bool okIn  = in  == juce::AudioChannelSet::mono() || in  == juce::AudioChannelSet::stereo();
    const bool okOut = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return okIn && okOut;
}

void TheCaptureProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    bookends.prepare (sampleRate);
    logStep ("prepareToPlay " + juce::String (sampleRate) + " Hz, block " + juce::String (samplesPerBlock)
             + ", in " + juce::String (getTotalNumInputChannels()) + " / out " + juce::String (getTotalNumOutputChannels()));
    if (isBusy() && std::abs (sampleRate - sr) > 0.5) stop();     // a measurement cannot carry on at another rate
    if (sampleRate > 0.0) sr = sampleRate;
}

cap::Settings TheCaptureProcessor::currentSettings() const
{
    cap::Settings s;
    s.type = (int) raw (apvts, "type");
    s.sampleRate = sr;
    s.sweepSeconds = raw (apvts, "time");
    s.mlsBits = 8 + (int) raw (apvts, "mlsbits");
    s.reps = (int) raw (apvts, "reps");
    s.ampDb = raw (apvts, "amp");
    s.gapSeconds = raw (apvts, "gap");
    s.delaySeconds = raw (apvts, "delay");
    s.outputs = 1 + (int) raw (apvts, "outs");
    s.inputs = 1 + (int) raw (apvts, "ins");
    return s;
}

//==============================================================================
juce::String TheCaptureProcessor::start (bool latencyRun)
{
    logStep (juce::String (latencyRun ? "Measure latency" : "Start") + " pressed");
    if (isBusy()) return "A measurement is already running";
    if (worker != nullptr) { worker->stopThread (5000); worker.reset(); }

    auto s = currentSettings();
    if (latencyRun)
    {
        // a short sweep through a loopback cable: output 1 straight into input 1
        s.type = cap::Settings::sweep; s.sweepSeconds = 1.0; s.gapSeconds = 1.0; s.delaySeconds = 0.2; s.outputs = 1; s.inputs = 1;
    }
    if (! cap::fitsInMemory (s)) return "That sweep time and gap are too long at this sampling rate: shorten them";
    if (getTotalNumOutputChannels() < 1 || getTotalNumInputChannels() < 1) return "The plugin needs at least one input and one output";
    if (s.outputs > getTotalNumOutputChannels()) return "Two outputs need a stereo output on this track";
    if (s.inputs > getTotalNumInputChannels())   return "Two inputs need a stereo input on this track";

    // build the new buffers first, then swap them in while the audio thread is not using the old ones
    std::vector<float> newStimulus;
    std::vector<std::vector<float>> newRecording;
    try
    {
        newStimulus = cap::makeStimulus (s);
        newRecording.assign ((size_t) s.inputs, std::vector<float> ((size_t) s.totalLength(), 0.0f));
    }
    catch (const std::bad_alloc&) { return "Not enough memory for a measurement this long"; }
    {
        const juce::SpinLock::ScopedLockType sl (bufferLock);
        stimulus.swap (newStimulus);
        recording.swap (newRecording);
    }

    settings = s;
    for (auto& p : peakAfterDelay) p = 0.0f;
    position = 0;
    totalLength = s.totalLength();
    latencyRunActive = latencyRun;

    worker = std::make_unique<Worker> (*this);
    phase = running;                            // the audio thread starts playing on its next block
    worker->startThread();
    logStep ("measurement running: " + juce::String (s.totalLength()) + " samples at " + juce::String (s.sampleRate) + " Hz, "
             + juce::String (s.outputs) + " out / " + juce::String (s.inputs) + " in");
    return {};
}

void TheCaptureProcessor::stop()
{
    logStep ("Stop");
    phase = idle;
    if (worker != nullptr) { worker->stopThread (30000); worker.reset(); }
}

void TheCaptureProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto bookended = bookends.around (buffer);
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (n <= 0 || buffer.getNumChannels() <= 0) return;      // some hosts send empty blocks (parameter flushes)
    const int numIn = juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels()), numOut = buffer.getNumChannels();

    // input meters
    for (int c = 0; c < juce::jmin (2, numIn); ++c)
    {
        const float pk = buffer.getMagnitude (c, 0, n);
        if (pk > inPeak[c].load()) inPeak[c].store (pk);
    }

    if (phase.load() != running || numIn < 1 || numOut < 1)
    {
        buffer.clear();                         // idle: send nothing to the gear (no feedback loop through it)
        return;
    }

    // never wait on the audio thread: if the message thread is swapping the buffers right now, skip this block
    const juce::SpinLock::ScopedTryLockType bl (bufferLock);
    if (! bl.isLocked() || phase.load() != running || (int) recording.size() < settings.inputs)
    {
        buffer.clear();
        return;
    }

    const auto& s = settings;
    const juce::int64 pos = position.load();
    const juce::int64 total = totalLength.load();
    const int count = (int) juce::jmin ((juce::int64) n, total - pos);

    // record first (the input and output share the buffer)
    for (int c = 0; c < s.inputs; ++c)
    {
        const float* src = buffer.getReadPointer (juce::jmin (c, numIn - 1));
        auto& rec = recording[(size_t) c];
        for (int i = 0; i < count; ++i) rec[(size_t) (pos + i)] = src[i];
        if (pos + count > s.delayLength())
        {
            const int from = (int) juce::jmax ((juce::int64) 0, (juce::int64) s.delayLength() - pos);
            float pk = peakAfterDelay[c].load();
            for (int i = from; i < count; ++i) pk = juce::jmax (pk, std::abs (src[i]));
            peakAfterDelay[c].store (pk);
        }
    }

    // then play: each output channel's stimulus in its own slot
    buffer.clear();
    float opk = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        const juce::int64 t = pos + i;
        for (int o = 0; o < s.outputs; ++o)
        {
            const juce::int64 k = t - s.stimulusStart (o);
            if (k < 0 || k >= (juce::int64) stimulus.size()) continue;
            const float v = stimulus[(size_t) k];
            opk = juce::jmax (opk, std::abs (v));
            if (s.outputs == 1) { for (int c = 0; c < numOut; ++c) buffer.setSample (c, i, v); }   // mono: on both outputs
            else if (o < numOut) buffer.setSample (o, i, v);
        }
    }
    if (opk > outPeak.load()) outPeak.store (opk);

    position = pos + count;
    if (pos + count >= total)
    {
        int expected = running;                       // only if Stop was not pressed meanwhile
        phase.compare_exchange_strong (expected, analysing);   // the worker thread picks it up
    }
}

//==============================================================================
namespace
{
    // the views the editor draws: an energy envelope over time and a smoothed magnitude response
    TheCaptureProcessor::Display makeDisplay (const std::vector<double>& h, double fs, const juce::String& name)
    {
        TheCaptureProcessor::Display d;
        d.name = name;
        d.seconds = (double) h.size() / fs;
        double peak = 1e-30;
        for (double v : h) peak = std::max (peak, std::abs (v));

        const int points = 600;
        d.envelopeDb.assign ((size_t) points, -150.0f);
        for (int p = 0; p < points && ! h.empty(); ++p)
        {
            const size_t a = h.size() * (size_t) p / points, b = std::max (a + 1, h.size() * (size_t) (p + 1) / points);
            double m = 0.0;
            for (size_t i = a; i < b && i < h.size(); ++i) m = std::max (m, std::abs (h[i]));
            d.envelopeDb[(size_t) p] = (float) (20.0 * std::log10 (m / peak + 1e-12));
        }

        const size_t n = cap::nextPow2 (std::min<size_t> (std::max<size_t> (h.size(), 4096), (size_t) 1 << 20));
        std::vector<cap::cd> X (n);
        for (size_t i = 0; i < std::min (h.size(), n); ++i) X[i] = h[i];
        cap::fft (X, false);
        std::vector<double> pw (n / 2);
        for (size_t k = 0; k < n / 2; ++k) pw[k] = std::norm (X[k]);

        const int bins = 400;
        d.magnitudeDb.assign ((size_t) bins, -150.0f);
        double maxDb = -1e9;
        std::vector<double> mags ((size_t) bins);
        for (int b = 0; b < bins; ++b)
        {
            const double f = 20.0 * std::pow (1000.0, (double) b / (bins - 1));
            const double lo = f / std::pow (2.0, 1.0 / 12.0), hi = f * std::pow (2.0, 1.0 / 12.0);       // 1/6 octave wide
            const size_t k0 = (size_t) std::max (1.0, std::floor (lo * n / fs)), k1 = (size_t) std::min ((double) n / 2 - 1, std::ceil (hi * n / fs));
            double sum = 0.0; size_t cnt = 0;
            for (size_t k = k0; k <= k1 && k < pw.size(); ++k) { sum += pw[k]; ++cnt; }
            mags[(size_t) b] = cnt > 0 && f < fs * 0.5 ? 10.0 * std::log10 (sum / (double) cnt + 1e-30) : -300.0;
            maxDb = std::max (maxDb, mags[(size_t) b]);
        }
        for (int b = 0; b < bins; ++b) d.magnitudeDb[(size_t) b] = (float) std::max (-150.0, mags[(size_t) b] - maxDb);
        return d;
    }

    juce::String responseName (int o, int i, int outs, int ins)
    {
        if (outs == 1 && ins == 1) return "mono";
        juce::String n;
        if (outs > 1) n << (o == 0 ? "L" : "R");
        if (ins > 1)  n << (i == 0 ? "L" : "R");
        return outs == 1 ? "in " + n : (ins == 1 ? "out " + n : n);
    }

    juce::String db (double v) { return juce::String (v, 2) + " dB"; }
}

void TheCaptureProcessor::analyse()
{
    const auto s = settings;
    Report rep;
    logStep ("analysing");

    cap::Result r;
    r.outputs = s.outputs; r.inputs = s.inputs; r.sampleRate = s.sampleRate;
    const int segLen = s.type == cap::Settings::sweep ? s.responseLength() : s.stimulusLength();
    try
    {
        for (int o = 0; o < s.outputs; ++o)
            for (int in = 0; in < s.inputs; ++in)
            {
                if (phase.load() != analysing) return;                 // stopped
                const auto& rec = recording[(size_t) in];
                const size_t from = (size_t) s.stimulusStart (o);
                std::vector<float> seg ((size_t) segLen, 0.0f);
                for (size_t i = 0; i < seg.size() && from + i < rec.size(); ++i) seg[i] = rec[from + i];
                r.ir.push_back (cap::deconvolve (seg, s));
            }
    }
    catch (const std::bad_alloc&)
    {
        rep.lines.add ("Not enough memory to work out the response. Use a shorter sweep or gap.");
        finish (rep);
        return;
    }

    for (int c = 0; c < s.inputs; ++c)
    {
        const double pk = 20.0 * std::log10 (peakAfterDelay[c].load() + 1e-12);
        r.inputPeakDb.push_back (pk);
        rep.lines.add ("Input " + juce::String (c == 0 ? "L" : "R") + " peak: " + db (pk) + (pk > -0.1 ? "   (clipping: lower the input gain)" : ""));
    }

    if (latencyRunActive.load())
    {
        const int lat = cap::findLatency (r);
        if (r.inputPeakDb[0] < -60.0)
            rep.lines.add ("Nothing came back on input 1. Connect output 1 straight to input 1 (a loopback cable) and try again.");
        else
        {
            juce::MessageManager::callAsync ([this, lat, rate = s.sampleRate, flag = alive]
            {
                if (! flag->load()) return;            // the plugin was closed meanwhile
                state.setProperty ("latency", lat, nullptr);
                state.setProperty ("latencyRate", rate, nullptr);
            });
            rep.ok = true;
            rep.lines.add ("Round trip latency: " + juce::String (lat) + " samples (" + juce::String (1000.0 * lat / s.sampleRate, 2)
                           + " ms at " + juce::String ((int) s.sampleRate) + " Hz). Remove latency will take this off the start of new captures.");
        }
        rep.responses.push_back (makeDisplay (r.ir[0], s.sampleRate, "loopback"));
        finish (rep);
        return;
    }

    // minimum level check: a dead input (muted microphone, unplugged cable) writes no files
    const double minLevel = raw (apvts, "minlevel");
    for (int c = 0; c < s.inputs; ++c)
        if (minLevel > -149.0 && r.inputPeakDb[(size_t) c] < minLevel)
        {
            rep.lines.add ("Input " + juce::String (c == 0 ? "L" : "R") + " peaked below the minimum level (" + db (minLevel)
                           + "), so no files were written. Check the routing and the input gain.");
            finish (rep);
            return;
        }

    cap::Post post;
    post.naturalDecay = raw (apvts, "decay") > 0.5f;
    post.crop = raw (apvts, "crop") > 0.5f;
    post.cropThresholdDb = raw (apvts, "thresh");
    post.normalize = raw (apvts, "normalize") > 0.5f;
    if (raw (apvts, "latcomp") > 0.5f)
    {
        if (std::abs (getLatencyRate() - s.sampleRate) < 0.5) post.latency = getLatencySamples();
        else rep.lines.add ("Remove latency is on, but the latency was measured at another sampling rate (or not yet): nothing was removed.");
    }
    cap::postProcess (r, post);

    if (r.latencyRemoved > 0) rep.lines.add ("Latency removed: " + juce::String (r.latencyRemoved) + " samples");
    if (r.decayShaped)
        rep.lines.add ("Natural decay: RT60 about " + juce::String (r.rt60Seconds, 2) + " s, noise floor " + db (r.noiseFloorDb)
                       + ", tail faded from " + juce::String (r.decayKneeSeconds, 3) + " s");
    if (r.cropped)
        rep.lines.add ("Cropped: start " + juce::String (r.cropStart / s.sampleRate, 4) + " s, length " + juce::String (r.length() / s.sampleRate, 4) + " s");
    if (post.normalize) rep.lines.add ("Normalization gain: " + db (r.normalizationGainDb));

    juce::String err;
    rep.files = writeFiles (r, rep.lines, err);
    if (err.isNotEmpty()) rep.lines.add (err);
    rep.ok = err.isEmpty() && ! rep.files.isEmpty();

    for (int o = 0; o < s.outputs; ++o)
        for (int in = 0; in < s.inputs; ++in)
            rep.responses.push_back (makeDisplay (r.at (o, in), s.sampleRate, responseName (o, in, s.outputs, s.inputs)));
    finish (rep);
}

void TheCaptureProcessor::finish (Report rep)
{
    logStep ("finished: " + (rep.lines.isEmpty() ? juce::String ("no report") : rep.lines[rep.lines.size() - 1]));
    {
        const juce::ScopedLock sl (reportLock);
        report = std::move (rep);
    }
    {
        const juce::SpinLock::ScopedLockType sl (bufferLock);
        std::vector<std::vector<float>>().swap (recording);
    }
    ++reportCounter;
    phase = idle;
}

void TheCaptureProcessor::logStep (const juce::String& what)
{
    static juce::CriticalSection lock;
    const juce::ScopedLock sl (lock);
    const auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("TheCapture");
    dir.createDirectory();
    const auto f = dir.getChildFile ("TheCapture-log.txt");
    if (f.getSize() > 256 * 1024) f.deleteFile();
    juce::FileOutputStream out (f);
    if (! out.openedOk()) return;
    out << juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") << "v" JucePlugin_VersionString "  " << what << "\r\n";
    out.flush();
}

juce::File TheCaptureProcessor::workshopIrLibrary()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("The Workshop").getChildFile ("IRs");
}

juce::Array<juce::File> TheCaptureProcessor::writeFiles (const cap::Result& r, juce::StringArray& lines, juce::String& error)
{
    juce::Array<juce::File> written;
    auto folder = getFolder();
    if (! folder.isDirectory() && ! folder.createDirectory()) { error = "Could not create the folder " + folder.getFullPathName(); return written; }

    const int format = (int) raw (apvts, "format");          // 0 wav24, 1 wav16, 2 wav32f, 3 txt
    const bool overwrite = raw (apvts, "overwrite") > 0.5f;
    const auto layout = (cap::Layout) (int) raw (apvts, "layout");
    const auto order = (cap::TrueStereoOrder) (int) raw (apvts, "tsorder");
    const auto plans = cap::planFiles (r.outputs, r.inputs, layout, order);
    const juce::String ext = format == 3 ? ".txt" : ".wav";
    const auto base = juce::File::createLegalFileName (getBaseName().trim().isEmpty() ? juce::String ("capture") : getBaseName().trim());

    // without Overwrite, a measurement never replaces a file: the whole set gets the next free number instead
    juce::String stem = base;
    if (! overwrite)
        for (int n = 2; n < 10000; ++n)
        {
            bool clash = false;
            for (auto& p : plans) clash = clash || folder.getChildFile (stem + juce::String (p.suffix) + ext).exists();
            if (! clash) break;
            stem = base + " " + juce::String (n);
        }

    const int len = r.length();
    for (auto& p : plans)
    {
        const auto file = folder.getChildFile (stem + juce::String (p.suffix) + ext);
        const int nch = (int) p.channels.size();
        std::vector<std::vector<float>> data ((size_t) nch, std::vector<float> ((size_t) len));
        for (int c = 0; c < nch; ++c)
        {
            const auto& h = r.at (p.channels[(size_t) c].first, p.channels[(size_t) c].second);
            for (int i = 0; i < len; ++i) data[(size_t) c][(size_t) i] = (float) h[(size_t) i];
        }

        file.deleteFile();
        bool ok = false;
        if (format == 3)
        {
            juce::FileOutputStream out (file);
            if (out.openedOk())
            {
                juce::String line;
                for (int i = 0; i < len; ++i)
                {
                    line.clear();
                    for (int c = 0; c < nch; ++c) line << (c > 0 ? "\t" : "") << juce::String (data[(size_t) c][(size_t) i], 9);
                    out << line << "\n";
                }
                out.flush();
                ok = out.getStatus().wasOk();
            }
        }
        else
        {
            juce::WavAudioFormat wav;
            const int bits = format == 1 ? 16 : format == 2 ? 32 : 24;     // 32 bits is written as floating point
            if (auto* stream = file.createOutputStream().release())
            {
                std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream, r.sampleRate, (unsigned int) nch, bits, {}, 0));
                if (w == nullptr) delete stream;
                else
                {
                    std::vector<const float*> ptrs;
                    for (auto& ch : data) ptrs.push_back (ch.data());
                    ok = w->writeFromFloatArrays (ptrs.data(), nch, len);
                }
            }
        }
        if (! ok) { error = "Could not write " + file.getFullPathName(); return written; }
        written.add (file);
        lines.add ("File: " + file.getFullPathName());
    }

    // also into The Workshop's IR library, where The Sculptor's load dialog starts (never replacing a different file)
    if (raw (apvts, "tolib") > 0.5f && format != 3)
    {
        const auto lib = workshopIrLibrary();
        lib.createDirectory();
        for (auto& f : written)
        {
            auto dest = lib.getChildFile (f.getFileName());
            for (int n = 2; dest.existsAsFile() && n < 1000; ++n)
                dest = lib.getChildFile (f.getFileNameWithoutExtension() + " (" + juce::String (n) + ")" + f.getFileExtension());
            if (f.copyFileTo (dest)) lines.add ("Copied to The Workshop IR library: " + dest.getFileName());
        }
    }
    return written;
}

//==============================================================================
juce::File TheCaptureProcessor::getFolder() const { return juce::File (state.getProperty ("folder").toString()); }
void TheCaptureProcessor::setFolder (const juce::File& f) { state.setProperty ("folder", f.getFullPathName(), nullptr); }
juce::String TheCaptureProcessor::getBaseName() const { return state.getProperty ("name").toString(); }
void TheCaptureProcessor::setBaseName (const juce::String& n) { state.setProperty ("name", n, nullptr); }

juce::AudioProcessorEditor* TheCaptureProcessor::createEditor() { return umberfield::withBookends (new TheCaptureEditor (*this), apvts); }

void TheCaptureProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement root ("TheCaptureState");
    if (auto p = apvts.copyState().createXml()) root.addChildElement (p.release());
    if (auto s = state.createXml()) root.addChildElement (s.release());
    copyXmlToBinary (root, dest);
}

void TheCaptureProcessor::setStateInformation (const void* data, int size)
{
    bookends.off();   // songs from before Bookends open without it
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("TheCaptureState")) return;
    if (auto* p = xml->getChildByName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*p));
    if (auto* s = xml->getChildByName ("CaptureSettings"))
    {
        auto t = juce::ValueTree::fromXml (*s);
        for (int i = 0; i < t.getNumProperties(); ++i)
            state.setProperty (t.getPropertyName (i), t.getProperty (t.getPropertyName (i)), nullptr);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TheCaptureProcessor(); }
