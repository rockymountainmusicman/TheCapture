#pragma once

// TheCapture: impulse-response measurement (JUCE-free, so it can be tested on its own).
//
//   Sweep  an exponential sine sweep from 20 Hz to just under half the sampling rate. Recovered by dividing the recording's
//          spectrum by the sweep's (regularised outside the swept band). Harmonic distortion lands before the main response
//          and falls outside the window that is kept, so sweeps are tolerant of slightly non-linear gear.
//   MLS    a maximum length sequence (2^n - 1 samples, sounds like white noise), played several times in a row. The first
//          period lets the system settle; the others are averaged and circularly cross-correlated with the sequence.
//
// The measurement plays each output channel in turn (an optional delay first, then the stimulus, then a gap) while every input
// channel is recorded. Responses are kept per (output, input) pair.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <string>
#include <vector>

namespace cap
{
    using cd = std::complex<double>;
    constexpr double kPi = 3.141592653589793;

    //==============================================================================
    // In-place radix-2 FFT (size must be a power of two). inverse = true also divides by n.
    inline void fft (std::vector<cd>& a, bool inverse)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = 2.0 * kPi / (double) len * (inverse ? 1.0 : -1.0);
            const cd wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                cd w (1.0, 0.0);
                const size_t half = len >> 1;
                for (size_t k = 0; k < half; ++k)
                {
                    const cd u = a[i + k], v = a[i + k + half] * w;
                    a[i + k] = u + v;
                    a[i + k + half] = u - v;
                    if ((k & 63) == 63) w = std::polar (1.0, ang * (double) (k + 1));   // keeps the twiddles accurate on long FFTs
                    else w *= wl;
                }
            }
        }
        if (inverse) for (auto& x : a) x /= (double) n;
    }

    inline size_t nextPow2 (size_t n) { size_t p = 1; while (p < n) p <<= 1; return p; }

    //==============================================================================
    struct Settings
    {
        enum Type { sweep = 0, mls = 1 };
        int type = sweep;
        double sampleRate = 48000.0;
        double sweepSeconds = 5.0;        // 0.1 .. 60
        int mlsBits = 15;                 // 8 .. 20 (length 2^n - 1)
        int reps = 2;                     // MLS repetitions, 2 .. 10
        double ampDb = -6.0;              // -96 .. 0
        double gapSeconds = 5.0;          // after each output channel
        double delaySeconds = 0.5;        // before the first channel
        int outputs = 1, inputs = 1;      // 1 or 2 each

        int sweepLength() const   { return std::max (1, (int) std::lround (sweepSeconds * sampleRate)); }
        int gapLength() const     { return std::max (0, (int) std::lround (gapSeconds * sampleRate)); }
        int delayLength() const   { return std::max (0, (int) std::lround (delaySeconds * sampleRate)); }
        int mlsLength() const     { return (1 << std::clamp (mlsBits, 8, 20)) - 1; }
        int stimulusLength() const { return type == sweep ? sweepLength() : mlsLength() * std::clamp (reps, 2, 10); }
        double amplitude() const  { return std::pow (10.0, std::clamp (ampDb, -96.0, 0.0) / 20.0); }

        // samples from the start of one output channel's stimulus to the start of the next
        int slotLength() const    { return stimulusLength() + gapLength(); }
        int stimulusStart (int out) const { return delayLength() + out * slotLength(); }
        int totalLength() const   { return delayLength() + outputs * slotLength(); }
        int responseLength() const { return type == sweep ? sweepLength() + gapLength() : mlsLength(); }
    };

    // The longest sweep + gap the FFT is allowed to handle (keeps memory to a few hundred MB at most).
    constexpr size_t kMaxFft = (size_t) 1 << 24;
    inline bool fitsInMemory (const Settings& s)
    {
        if (s.type != Settings::sweep) return true;
        return nextPow2 ((size_t) s.responseLength() + (size_t) s.sweepLength()) <= kMaxFft;
    }

    //==============================================================================
    // Stimuli (unit amplitude; the caller scales by Settings::amplitude())

    constexpr double kSweepLow = 20.0;
    inline double sweepHigh (double fs) { return 0.48 * fs; }

    inline std::vector<float> makeSweep (const Settings& s)
    {
        const int n = s.sweepLength();
        const double fs = s.sampleRate, f1 = kSweepLow, f2 = sweepHigh (fs), T = (double) n / fs;
        const double k = std::log (f2 / f1);
        std::vector<float> x ((size_t) n);
        const int fadeIn = std::min (n / 4, (int) (0.01 * fs)), fadeOut = std::min (n / 4, (int) (0.005 * fs));
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / fs;
            double v = std::sin (2.0 * kPi * f1 * T / k * (std::exp (t * k / T) - 1.0));
            if (i < fadeIn)      v *= 0.5 - 0.5 * std::cos (kPi * i / fadeIn);
            if (i >= n - fadeOut) v *= 0.5 - 0.5 * std::cos (kPi * (n - 1 - i) / fadeOut);
            x[(size_t) i] = (float) v;
        }
        return x;
    }

    // Fibonacci LFSR taps for maximal length sequences, n = 8 .. 20 (checked by the test)
    inline std::vector<int> mlsTaps (int bits)
    {
        switch (bits)
        {
            case 8:  return { 8, 6, 5, 4 };
            case 9:  return { 9, 5 };
            case 10: return { 10, 7 };
            case 11: return { 11, 9 };
            case 12: return { 12, 6, 4, 1 };
            case 13: return { 13, 4, 3, 1 };
            case 14: return { 14, 5, 3, 1 };
            case 15: return { 15, 14 };
            case 16: return { 16, 15, 13, 4 };
            case 17: return { 17, 14 };
            case 18: return { 18, 11 };
            case 19: return { 19, 6, 2, 1 };
            default: return { 20, 17 };
        }
    }

    // one period, as +1 / -1
    inline std::vector<float> makeMls (int bits)
    {
        bits = std::clamp (bits, 8, 20);
        const auto taps = mlsTaps (bits);
        const int len = (1 << bits) - 1;
        std::vector<float> m ((size_t) len);
        uint32_t reg = 1;
        for (int i = 0; i < len; ++i)
        {
            const uint32_t out = reg & 1u;
            m[(size_t) i] = out ? -1.0f : 1.0f;
            uint32_t fb = 0;
            for (int t : taps) fb ^= (reg >> (bits - t)) & 1u;
            reg = (reg >> 1) | (fb << (bits - 1));
        }
        return m;
    }

    // the whole stimulus for one output channel (sweep once, or the MLS 'reps' times), scaled
    inline std::vector<float> makeStimulus (const Settings& s)
    {
        std::vector<float> x;
        if (s.type == Settings::sweep) x = makeSweep (s);
        else
        {
            const auto m = makeMls (s.mlsBits);
            for (int r = 0; r < std::clamp (s.reps, 2, 10); ++r) x.insert (x.end(), m.begin(), m.end());
        }
        const float a = (float) s.amplitude();
        for (auto& v : x) v *= a;
        return x;
    }

    //==============================================================================
    // Recovering the impulse response from what was recorded during one output channel's slot

    // rec: the recording from the start of the sweep, at least responseLength() samples (zero-padded if shorter)
    inline std::vector<double> deconvolveSweep (const std::vector<float>& rec, const Settings& s)
    {
        const auto sweep = makeSweep (s);
        const int irLen = s.responseLength();
        const size_t n = nextPow2 ((size_t) irLen + sweep.size());
        std::vector<cd> R (n), S (n);
        for (size_t i = 0; i < std::min (rec.size(), (size_t) irLen); ++i) R[i] = rec[i];
        for (size_t i = 0; i < sweep.size(); ++i) S[i] = sweep[i];
        fft (R, false);
        fft (S, false);

        const double fs = s.sampleRate, lo = kSweepLow, hi = sweepHigh (fs);
        double peak = 0.0;
        for (auto& v : S) peak = std::max (peak, std::norm (v));
        for (size_t k = 0; k < n; ++k)
        {
            const size_t kk = k <= n / 2 ? k : n - k;
            const double f = (double) kk * fs / (double) n;
            // inside the swept band: a tiny regulariser; outside it: heavy, so nothing is boosted that was never played
            double eps = 1.0e-10;
            if (f < lo)  eps = f < lo * 0.5 ? 1.0 : 1.0e-10 + (1.0 - f / lo) * 2.0 * 0.01;
            if (f > hi)  eps = 1.0e-2;
            R[k] = R[k] * std::conj (S[k]) / (std::norm (S[k]) + eps * peak);
        }
        fft (R, true);
        std::vector<double> h ((size_t) irLen);
        for (int i = 0; i < irLen; ++i) h[(size_t) i] = R[(size_t) i].real() / s.amplitude();
        return h;
    }

    // rec: the recording from the start of the MLS (all 'reps' periods)
    inline std::vector<double> deconvolveMls (const std::vector<float>& rec, const Settings& s)
    {
        const auto m = makeMls (s.mlsBits);
        const int L = (int) m.size(), reps = std::clamp (s.reps, 2, 10);

        // average every period but the first
        std::vector<double> y ((size_t) L, 0.0);
        for (int r = 1; r < reps; ++r)
            for (int i = 0; i < L; ++i)
            {
                const size_t idx = (size_t) r * (size_t) L + (size_t) i;
                y[(size_t) i] += idx < rec.size() ? rec[idx] : 0.0f;
            }
        for (auto& v : y) v /= (double) (reps - 1);

        // circular cross-correlation c[k] = sum_n y[n] m[(n - k) mod L], through a linear correlation against two periods
        const size_t n = nextPow2 ((size_t) L * 3);
        std::vector<cd> Y (n), M (n);
        for (int i = 0; i < L; ++i) Y[(size_t) i] = y[(size_t) i];
        for (int i = 0; i < 2 * L; ++i) M[(size_t) i] = m[(size_t) (i % L)];
        fft (Y, false);
        fft (M, false);
        for (size_t k = 0; k < n; ++k) Y[k] = std::conj (Y[k]) * M[k];
        fft (Y, true);       // Y[j] = sum_n y[n] m2[n + j]

        std::vector<double> c ((size_t) L);
        double sum = 0.0;
        for (int k = 0; k < L; ++k) { c[(size_t) k] = Y[(size_t) (L - k)].real(); sum += c[(size_t) k]; }
        // c[k] = A ((L + 1) h[k] - sum h), so h[k] = (c[k] + sum c) / (A (L + 1))
        const double a = s.amplitude();
        std::vector<double> h ((size_t) L);
        for (int k = 0; k < L; ++k) h[(size_t) k] = (c[(size_t) k] + sum) / (a * (double) (L + 1));
        return h;
    }

    inline std::vector<double> deconvolve (const std::vector<float>& rec, const Settings& s)
    {
        return s.type == Settings::sweep ? deconvolveSweep (rec, s) : deconvolveMls (rec, s);
    }

    //==============================================================================
    // A finished measurement: one response per (output, input) pair, all the same length

    struct Result
    {
        int outputs = 1, inputs = 1;
        double sampleRate = 48000.0;
        std::vector<std::vector<double>> ir;     // index: out * inputs + in
        std::vector<double> inputPeakDb;         // per input, over the whole measurement after the initial delay
        double normalizationGainDb = 0.0;
        int cropStart = 0, latencyRemoved = 0;
        bool cropped = false;

        // natural decay: where the tail met the noise, how fast it was decaying, and how low the noise was
        bool decayShaped = false;
        double rt60Seconds = 0.0, noiseFloorDb = 0.0, decayKneeSeconds = 0.0;

        int length() const { return ir.empty() ? 0 : (int) ir[0].size(); }
        std::vector<double>& at (int out, int in) { return ir[(size_t) (out * inputs + in)]; }
        const std::vector<double>& at (int out, int in) const { return ir[(size_t) (out * inputs + in)]; }
    };

    inline std::string channelName (int index, int count) { return count == 2 ? (index == 0 ? "L" : "R") : std::to_string (index); }

    // removes 'latency' leading samples (the measured round trip), then optionally crops and normalises
    struct Post
    {
        int latency = 0;                 // samples
        bool crop = false;
        double cropThresholdDb = -60.0;  // relative to the largest sample of all responses
        bool normalize = true;
        bool naturalDecay = false;       // fade the noise after the tail at the tail's own decay rate
    };

    //==============================================================================
    // Natural decay. The response's energy envelope (10 ms windows, all channels together) is followed from its peak. The noise
    // floor is the level of the last tenth of the response. Where the envelope comes within 5 dB of that floor (the knee), the
    // measured tail has ended and only noise remains. The decay rate is fitted from 5 dB below the peak down to 10 dB above the noise, and from
    // the knee on every channel is faded at that rate, so the noise turns into a smooth continuation of the decay. The response
    // ends once the fade is 100 dB down. If nothing usable is found, only a short fade is put on the last 20 ms (no click).
    inline void shapeDecay (Result& r)
    {
        const int len = r.length();
        const double fs = r.sampleRate;
        auto shortFade = [&] (int end)
        {
            const int n = std::min (end, (int) (0.02 * fs));
            for (auto& h : r.ir)
            {
                h.resize ((size_t) end);
                for (int i = 0; i < n; ++i) h[(size_t) (end - 1 - i)] *= 0.5 - 0.5 * std::cos (kPi * i / n);
            }
        };
        const int win = std::max (16, (int) (0.01 * fs));
        const int numWin = len / win;
        if (numWin < 20) { if (len > 0) shortFade (len); return; }

        std::vector<double> env ((size_t) numWin, 0.0);
        for (auto& h : r.ir)
            for (int w = 0; w < numWin; ++w)
                for (int i = w * win; i < (w + 1) * win; ++i) env[(size_t) w] += h[(size_t) i] * h[(size_t) i];
        std::vector<double> db ((size_t) numWin);
        for (int w = 0; w < numWin; ++w) db[(size_t) w] = 10.0 * std::log10 (env[(size_t) w] / win + 1e-30);

        const int peakW = (int) (std::max_element (db.begin(), db.end()) - db.begin());
        double noise = 0.0;
        const int tailFrom = numWin - std::max (2, numWin / 10);
        for (int w = tailFrom; w < numWin; ++w) noise += env[(size_t) w] / win;
        noise = 10.0 * std::log10 (noise / (numWin - tailFrom) + 1e-30);
        r.noiseFloorDb = noise - db[(size_t) peakW];

        // the knee: the first window after the peak whose smoothed level is within 5 dB of the noise
        int knee = -1;
        for (int w = peakW + 1; w < tailFrom; ++w)
        {
            double sm = 0.0; int cnt = 0;
            for (int k = std::max (peakW + 1, w - 2); k <= std::min (numWin - 1, w + 2); ++k) { sm += db[(size_t) k]; ++cnt; }
            if (sm / cnt < noise + 5.0) { knee = w; break; }
        }
        if (knee < 0 || db[(size_t) peakW] - noise < 15.0) { shortFade (len); return; }

        // fitted decay rate (dB per window) from 5 dB below the peak to 10 dB above the noise
        int from = peakW;
        while (from < knee && db[(size_t) from] > db[(size_t) peakW] - 5.0) ++from;
        int to = from;                                      // stop 10 dB above the noise, where noise no longer bends the line
        while (to < knee && db[(size_t) to] > noise + 10.0) ++to;
        double slope = 0.0;
        if (to - from >= 3)
        {
            double sx = 0, sy = 0, sxx = 0, sxy = 0; const double n = to - from;
            for (int w = from; w < to; ++w) { sx += w; sy += db[(size_t) w]; sxx += (double) w * w; sxy += w * db[(size_t) w]; }
            slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        }
        else slope = (noise - db[(size_t) peakW]) / std::max (1, knee - peakW);
        if (slope > -0.05) slope = -0.05;                   // at least 5 dB per second (in 10 ms windows)

        const double dbPerSample = slope / win;
        r.rt60Seconds = -60.0 / (slope / (win / fs));
        r.decayKneeSeconds = (double) (knee * win) / fs;

        const int start = knee * win;
        const int fadeLen = (int) std::min ((double) (len - start), 100.0 / -dbPerSample);
        const int end = std::min (len, start + fadeLen);
        for (auto& h : r.ir)
        {
            for (int i = start; i < end; ++i) h[(size_t) i] *= std::pow (10.0, dbPerSample * (i - start) / 20.0);
            h.resize ((size_t) end);
        }
        const int tail = std::min (end - start, (int) (0.005 * fs));     // the last few ms go smoothly to zero
        for (auto& h : r.ir)
            for (int i = 0; i < tail; ++i) h[(size_t) (end - 1 - i)] *= 0.5 - 0.5 * std::cos (kPi * i / tail);
        r.decayShaped = true;
    }

    inline void postProcess (Result& r, const Post& p)
    {
        if (r.ir.empty()) return;
        const int lat = std::clamp (p.latency, 0, std::max (0, r.length() - 1));
        if (lat > 0)
            for (auto& h : r.ir) h.erase (h.begin(), h.begin() + lat);
        r.latencyRemoved = lat;

        if (p.naturalDecay) shapeDecay (r);

        double peak = 0.0;
        for (auto& h : r.ir) for (double v : h) peak = std::max (peak, std::abs (v));

        if (p.crop && peak > 0.0)
        {
            const double thr = peak * std::pow (10.0, std::clamp (p.cropThresholdDb, -150.0, 0.0) / 20.0);
            int first = r.length(), last = -1;
            for (auto& h : r.ir)
                for (int i = 0; i < (int) h.size(); ++i)
                    if (std::abs (h[(size_t) i]) >= thr) { first = std::min (first, i); last = std::max (last, i); }
            if (last >= first)
            {
                for (auto& h : r.ir) h = std::vector<double> (h.begin() + first, h.begin() + last + 1);
                r.cropStart = first;
                r.cropped = true;
            }
        }

        r.normalizationGainDb = 0.0;
        if (p.normalize && peak > 0.0)
        {
            const double g = 1.0 / peak;
            for (auto& h : r.ir) for (auto& v : h) v *= g;
            r.normalizationGainDb = 20.0 * std::log10 (g);
        }
    }

    // finds the round-trip latency from a loopback measurement: where the response peaks
    inline int findLatency (const Result& r)
    {
        int best = 0;
        double peak = -1.0;
        for (auto& h : r.ir)
            for (int i = 0; i < (int) h.size(); ++i)
                if (std::abs (h[(size_t) i]) > peak) { peak = std::abs (h[(size_t) i]); best = i; }
        return best;
    }

    //==============================================================================
    // How the responses go into files

    enum class Layout { single = 0, perOutput = 1, perResponse = 2, singleAndMono = 3 };
    enum class TrueStereoOrder { ll_lr_rl_rr = 0, ll_rr_lr_rl = 1, ll_lr_rr_rl = 2 };

    struct FilePlan
    {
        std::string suffix;                              // "" or "_L", "_LR", ...
        std::vector<std::pair<int, int>> channels;       // (out, in) per file channel
    };

    inline std::vector<FilePlan> planFiles (int outputs, int inputs, Layout layout, TrueStereoOrder order)
    {
        std::vector<FilePlan> files;
        auto single = [&]
        {
            FilePlan f;
            if (outputs == 2 && inputs == 2)
            {
                const std::pair<int, int> LL { 0, 0 }, LR { 0, 1 }, RL { 1, 0 }, RR { 1, 1 };
                if (order == TrueStereoOrder::ll_rr_lr_rl)      f.channels = { LL, RR, LR, RL };
                else if (order == TrueStereoOrder::ll_lr_rr_rl) f.channels = { LL, LR, RR, RL };
                else                                            f.channels = { LL, LR, RL, RR };
            }
            else
                for (int o = 0; o < outputs; ++o) for (int i = 0; i < inputs; ++i) f.channels.push_back ({ o, i });
            files.push_back (f);
        };
        auto mono = [&]
        {
            for (int o = 0; o < outputs; ++o)
                for (int i = 0; i < inputs; ++i)
                {
                    FilePlan f;
                    if (outputs > 1) f.suffix += channelName (o, outputs);
                    if (inputs > 1)  f.suffix += channelName (i, inputs);
                    if (! f.suffix.empty()) f.suffix = "_" + f.suffix;
                    f.channels = { { o, i } };
                    files.push_back (f);
                }
        };

        switch (layout)
        {
            case Layout::single: single(); break;
            case Layout::perOutput:
                for (int o = 0; o < outputs; ++o)
                {
                    FilePlan f;
                    if (outputs > 1) f.suffix = "_" + channelName (o, outputs);
                    for (int i = 0; i < inputs; ++i) f.channels.push_back ({ o, i });
                    files.push_back (f);
                }
                break;
            case Layout::perResponse: mono(); break;
            case Layout::singleAndMono:
                single();
                if (outputs * inputs > 1) mono();
                break;
        }
        return files;
    }
}
