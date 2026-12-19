// TheCapture: the measurement maths against a simulated system with a known response.
#include "CaptureDsp.h"
#include <cstdio>
#include <random>

static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("FAIL: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

// linear convolution through the FFT
static std::vector<float> convolve (const std::vector<float>& x, const std::vector<double>& h)
{
    const size_t n = cap::nextPow2 (x.size() + h.size());
    std::vector<cap::cd> X (n), H (n);
    for (size_t i = 0; i < x.size(); ++i) X[i] = x[i];
    for (size_t i = 0; i < h.size(); ++i) H[i] = h[i];
    cap::fft (X, false); cap::fft (H, false);
    for (size_t i = 0; i < n; ++i) X[i] *= H[i];
    cap::fft (X, true);
    std::vector<float> y (x.size());
    for (size_t i = 0; i < y.size(); ++i) y[i] = (float) X[i].real();
    return y;
}

// a "device": round-trip delay, a direct sound, an early reflection and an exponentially decaying noise tail
static std::vector<double> makeSystem (double fs, int delay, double rt60, unsigned seed, double tailLevel = 0.3)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> g (0.0, 1.0);
    const int n = delay + (int) (rt60 * fs);
    std::vector<double> h ((size_t) n, 0.0);
    h[(size_t) delay] = 1.0;
    h[(size_t) delay + (size_t) (0.004 * fs)] = -0.4;
    for (int i = delay + (int) (0.006 * fs); i < n; ++i)
        h[(size_t) i] += tailLevel * g (rng) * std::pow (10.0, -3.0 * (i - delay) / (rt60 * fs)) * 0.05;
    return h;
}

static double errorDb (const std::vector<double>& got, const std::vector<double>& want, int len)
{
    double e = 0.0, w = 0.0;
    for (int i = 0; i < len; ++i)
    {
        const double a = i < (int) got.size() ? got[(size_t) i] : 0.0, b = i < (int) want.size() ? want[(size_t) i] : 0.0;
        e += (a - b) * (a - b); w += b * b;
    }
    return 10.0 * std::log10 (e / w);
}

// plays the stimulus on each output in turn and "records" every input, as the plugin does
static std::vector<std::vector<float>> runMeasurement (const cap::Settings& s, const std::vector<std::vector<double>>& systems,
                                                      double noiseLevel, double distortion)
{
    const auto stim = cap::makeStimulus (s);
    const int total = s.totalLength() + (int) s.sampleRate;      // a little extra, as a real recording would have
    std::vector<std::vector<float>> rec ((size_t) s.inputs, std::vector<float> ((size_t) total, 0.0f));
    std::mt19937 rng (3);
    std::normal_distribution<float> g (0.0f, 1.0f);
    for (int o = 0; o < s.outputs; ++o)
    {
        std::vector<float> out ((size_t) total, 0.0f);
        for (size_t i = 0; i < stim.size(); ++i)
        {
            const float v = stim[i];
            out[(size_t) s.stimulusStart (o) + i] = (float) (v + distortion * v * v);   // a little 2nd harmonic
        }
        for (int in = 0; in < s.inputs; ++in)
        {
            const auto y = convolve (out, systems[(size_t) (o * s.inputs + in)]);
            for (int i = 0; i < total; ++i) rec[(size_t) in][(size_t) i] += y[(size_t) i];
        }
    }
    for (auto& r : rec) for (auto& v : r) v += noiseLevel * g (rng);
    return rec;
}

static cap::Result analyse (const cap::Settings& s, const std::vector<std::vector<float>>& rec)
{
    cap::Result r;
    r.outputs = s.outputs; r.inputs = s.inputs; r.sampleRate = s.sampleRate;
    for (int o = 0; o < s.outputs; ++o)
        for (int in = 0; in < s.inputs; ++in)
        {
            const int start = s.stimulusStart (o);
            const int len = s.type == cap::Settings::sweep ? s.responseLength() : s.stimulusLength();
            std::vector<float> seg ((size_t) len, 0.0f);
            for (int i = 0; i < len && start + i < (int) rec[(size_t) in].size(); ++i) seg[(size_t) i] = rec[(size_t) in][(size_t) (start + i)];
            r.ir.push_back (cap::deconvolve (seg, s));
        }
    return r;
}

int main()
{
    const double fs = 48000.0;

    // every MLS length is maximal: the sequence repeats only after 2^n - 1 samples (checked by balance and autocorrelation)
    for (int bits = 8; bits <= 20; ++bits)
    {
        const auto m = cap::makeMls (bits);
        long sum = 0;
        for (float v : m) sum += (long) v;
        CHECK (std::abs (sum) == 1, "MLS %d bits is not balanced (%ld)", bits, sum);
        if (bits <= 14)
        {
            const int L = (int) m.size();
            bool ok = true;
            for (int k = 1; k < L && ok; k += std::max (1, L / 97))
            {
                long a = 0;
                for (int i = 0; i < L; ++i) a += (long) (m[(size_t) i] * m[(size_t) ((i + k) % L)]);
                ok = a == -1;
            }
            CHECK (ok, "MLS %d bits does not have the ideal autocorrelation", bits);
        }
    }

    // sweep, mono: noisy, slightly distorting device with 0.4 s of reverb and 300 samples of round trip
    {
        cap::Settings s; s.sampleRate = fs; s.sweepSeconds = 2.0; s.gapSeconds = 1.0; s.delaySeconds = 0.2; s.ampDb = -6.0;
        const auto sys = makeSystem (fs, 300, 0.4, 1);
        const auto rec = runMeasurement (s, { sys }, 1e-4, 0.05);
        auto r = analyse (s, rec);
        // the reference is the same device measured without noise or distortion (a sweep only covers 20 Hz .. 0.48 fs)
        const auto ref = analyse (s, runMeasurement (s, { sys }, 0.0, 0.0));
        const double band = errorDb (ref.at (0, 0), sys, (int) sys.size());
        const double e = errorDb (r.at (0, 0), ref.at (0, 0), (int) sys.size());
        std::printf ("sweep: band-limited vs full band %.1f dB (expected about -14)\n", band);
        std::printf ("sweep: error %.1f dB\n", e);
        CHECK (e < -30.0, "sweep response error %.1f dB", e);
        CHECK (r.length() == s.responseLength(), "sweep response length");
    }

    // MLS, mono, 3 repetitions
    {
        cap::Settings s; s.type = cap::Settings::mls; s.sampleRate = fs; s.mlsBits = 16; s.reps = 3; s.gapSeconds = 0.5; s.delaySeconds = 0.1;
        const auto sys = makeSystem (fs, 300, 0.4, 2);
        const auto rec = runMeasurement (s, { sys }, 1e-4, 0.0);
        auto r = analyse (s, rec);
        const double e = errorDb (r.at (0, 0), sys, (int) sys.size());
        std::printf ("MLS: error %.1f dB\n", e);
        CHECK (e < -30.0, "MLS response error %.1f dB", e);
    }

    // true stereo with a sweep: four different paths, each recovered in its own place
    {
        cap::Settings s; s.sampleRate = fs; s.sweepSeconds = 1.0; s.gapSeconds = 0.6; s.delaySeconds = 0.1; s.outputs = 2; s.inputs = 2;
        std::vector<std::vector<double>> sys;
        for (unsigned k = 0; k < 4; ++k) sys.push_back (makeSystem (fs, 200 + 37 * (int) k, 0.3, 10 + k));
        const auto rec = runMeasurement (s, sys, 1e-5, 0.0);
        auto r = analyse (s, rec);
        double worst = -999;
        for (int o = 0; o < 2; ++o) for (int i = 0; i < 2; ++i)
        {
            // each path measured alone (only its output playing, no noise) is the reference: no cross-talk between paths
            cap::Settings one = s; one.outputs = 1; one.inputs = 1;
            const auto ref = analyse (one, runMeasurement (one, { sys[(size_t) (o * 2 + i)] }, 0.0, 0.0));
            worst = std::max (worst, errorDb (r.at (o, i), ref.at (0, 0), (int) sys[(size_t) (o * 2 + i)].size()));
        }
        std::printf ("true stereo: worst error %.1f dB\n", worst);
        CHECK (worst < -30.0, "true stereo error %.1f dB", worst);

        // latency from the strongest sample, then crop and normalise
        cap::Result rr = r;
        const int lat = cap::findLatency (rr);
        CHECK (lat >= 200 && lat <= 200 + 37 * 3, "latency found %d", lat);
        cap::Post p; p.latency = 200; p.crop = true; p.cropThresholdDb = -80.0; p.normalize = true;
        cap::postProcess (rr, p);
        double peak = 0.0;
        for (auto& h : rr.ir) for (double v : h) peak = std::max (peak, std::abs (v));
        CHECK (std::abs (peak - 1.0) < 1e-9, "normalised peak %.6f", peak);
        CHECK (rr.ir[0].size() == rr.ir[3].size(), "all channels cropped the same");
    }

    // natural decay: a reverb measured with audible noise. The tail is faded at its own rate and the RT60 is found.
    {
        cap::Settings s; s.sampleRate = fs; s.sweepSeconds = 2.0; s.gapSeconds = 2.0; s.delaySeconds = 0.1; s.ampDb = -20.0;
        const auto sys = makeSystem (fs, 100, 1.2, 5, 4.0);
        const auto rec = runMeasurement (s, { sys }, 3e-4, 0.0);
        auto r = analyse (s, rec);
        cap::Result before = r;
        cap::Post p; p.naturalDecay = true; p.normalize = false;
        cap::postProcess (r, p);
        std::printf ("natural decay: RT60 %.2f s (true 1.2), noise floor %.1f dB, tail shaped from %.2f s, length %.2f -> %.2f s\n",
                     r.rt60Seconds, r.noiseFloorDb, r.decayKneeSeconds, before.length() / fs, r.length() / fs);
        CHECK (r.decayShaped, "the decay was not shaped");
        CHECK (r.rt60Seconds > 0.9 && r.rt60Seconds < 1.5, "RT60 %.2f s", r.rt60Seconds);
        // the last 100 ms must be far quieter than the noise that was there before
        auto energy = [] (const std::vector<double>& h, int from, int to) { double e = 0; for (int i = from; i < to && i < (int) h.size(); ++i) e += h[(size_t) i] * h[(size_t) i]; return e; };
        const int L = r.length();
        const double after = energy (r.at (0, 0), L - (int) (0.1 * fs), L), noise = energy (before.at (0, 0), L - (int) (0.1 * fs), L);
        CHECK (after < noise * 1e-3, "tail not faded (%.3g vs %.3g)", after, noise);
        CHECK (std::abs (r.at (0, 0).back()) < 1e-9, "tail does not end at zero");
    }

    // file plans
    {
        using L = cap::Layout;
        auto f = cap::planFiles (1, 2, L::single, cap::TrueStereoOrder::ll_lr_rl_rr);
        CHECK (f.size() == 1 && f[0].channels.size() == 2 && f[0].suffix.empty(), "stereo single file");
        f = cap::planFiles (1, 2, L::perResponse, cap::TrueStereoOrder::ll_lr_rl_rr);
        CHECK (f.size() == 2 && f[0].suffix == "_L" && f[1].suffix == "_R", "L and R mono files");
        f = cap::planFiles (1, 2, L::singleAndMono, cap::TrueStereoOrder::ll_lr_rl_rr);
        CHECK (f.size() == 3, "stereo plus L and R mono");
        f = cap::planFiles (2, 2, L::single, cap::TrueStereoOrder::ll_rr_lr_rl);
        CHECK (f[0].channels.size() == 4 && f[0].channels[1] == std::make_pair (1, 1), "true stereo order");
        f = cap::planFiles (2, 2, L::perResponse, cap::TrueStereoOrder::ll_lr_rl_rr);
        CHECK (f.size() == 4 && f[1].suffix == "_LR", "per response names");
        f = cap::planFiles (1, 1, L::singleAndMono, cap::TrueStereoOrder::ll_lr_rl_rr);
        CHECK (f.size() == 1, "mono measurement makes one file");
    }

    std::printf (failures == 0 ? "All capture checks passed\n" : "Some capture checks failed\n");
    return failures == 0 ? 0 : 1;
}
