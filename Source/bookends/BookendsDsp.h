#pragma once
// Bookends: the two amplifiers of Umberto's hand-built pedal, put around a whole plugin. JUCE-free.
//
//   guitar -> MOSFET booster with a fixed 5k resistor -> the plugin -> volume knob -> Fetzer Valve JFET stage -> out
//
// The same file is in every Umberfield plugin. The circuits are TremGem's Full Pedal, unchanged (StrikerDsp.h, VibeStage.h and
// Adaa.h there); they sit in a namespace of their own here, so they never clash with a plugin that has those files too.
// Volume at 0 dB is as loud as without Bookends. Switched off, both stages are a plain wire.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace umberfield::bookends
{
namespace striker
{
constexpr double Vcc = 9.0, Rd = 5100.0, Rg = 10.0e6, Cin = 0.1e-6, Pot = 5000.0, Wiper = 8.0;
constexpr double Vt = 1.824, K = 0.1233;                    // BS170: threshold and transconductance factor
constexpr double pi = 3.14159265358979323846;

inline double knobOhms (double pos) { return Wiper + Pot * (std::pow (81.0, 1.0 - std::clamp (pos, 0.0, 1.0)) - 1.0) / 80.0; }

// drain voltage for a gate voltage: square law, exact in all three regions
inline double drain (double vg, double Rs)
{
    const double u = vg - Vt;
    if (u <= 0.0) return Vcc;
    const double Rt = Rd + Rs, ov = 2.0 * u / (1.0 + std::sqrt (1.0 + 2.0 * K * Rs * u));   // written so it holds down to Rs = 0
    double I = 0.5 * K * ov * ov;
    if (Vcc - I * Rt < ov)                                  // the drain has come down to meet the source: it can go no further
    {
        const double A = K * (0.5 * Rt * Rt - Rs * Rt), B = K * (u * Rt + Vcc * Rs - Vcc * Rt) + 1.0, C = K * (0.5 * Vcc * Vcc - Vcc * u);
        I = (-B + std::sqrt (std::max (0.0, B * B - 4.0 * A * C))) / (2.0 * A);
    }
    return Vcc - I * Rd;
}

struct Bias { double vg, vd, gain, inputOhms; };
inline Bias bias (double Rs)                                // where the circuit idles, and its gain there
{
    double lo = Vt, hi = 5.0;
    for (int i = 0; i < 48; ++i) { const double m = 0.5 * (lo + hi); (0.5 * drain (m, Rs) > m ? lo : hi) = m; }
    const double vg = 0.5 * (lo + hi), h = 1.0e-5, a = (drain (vg - h, Rs) - drain (vg + h, Rs)) / (2.0 * h);
    const double up = Rg / (1.0 + a);
    return { vg, drain (vg, Rs), a, up * Rg / (up + Rg) };
}

struct Params { double boost = 0.4; bool hardwired = false; int pickup = 0; bool match = true; double output = 1.0; };

class Channel
{
public:
    void prepare (double rate, const Params& p) { sr = rate; rs = target (p); settle(); reset(); }
    void reset()
    {
        const auto b = bias (rs); shift = b.vg; idle = b.vd; vgIdle = b.vg;
        x1 = shift; rising = 0.5 * drain (x1, rs); c1 = c2 = drain (x1, rs); hx = 0.0; hy = 0.0; z1 = z2 = 0.0;
    }

    // one sample; meter gets the highest swing (1 = the stage has run out of voltage)
    double process (double x, const Params& p, double& swing)
    {
        const double t = target (p);
        if (--count <= 0 || p.pickup != pickup)
        {
            count = 32; pickup = p.pickup;
            if (std::abs (t - rs) > 1.0e-3 * (t + 1.0))      // glide in proportion, so the sweep sounds even
            {
                const double k = 1.0 - std::exp (-32.0 / (0.012 * sr));
                rs = std::exp (std::log (rs + 1.0) + k * (std::log (t + 1.0) - std::log (rs + 1.0))) - 1.0;
                if (std::abs (t - rs) <= 1.0e-3 * (t + 1.0)) rs = t;
            }
            settle();
        }
        const double ramp = 1.0 / 32.0;
        rsNow += (rs - rsNow) * ramp * 4.0; vgIdle2 += (vgIdle - vgIdle2) * ramp * 4.0; levelNow += (level - levelNow) * ramp * 4.0;
        const double moved = vgIdle2 - vgPrev; vgPrev = vgIdle2; shift += moved;

        if (pickup > 0) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; x = y; }

        // the curve averaged between samples (second-order ADAA by quadrature), so clipping does not fold back as aliasing
        static constexpr double gt[6] = { 0.0337652428984240, 0.1693953067668678, 0.3806904069584015, 0.6193095930415985, 0.8306046932331322, 0.9662347571015760 };
        static constexpr double gw[6] = { 0.0856622461895852, 0.1803807865240693, 0.2339569672863455, 0.2339569672863455, 0.1803807865240693, 0.0856622461895852 };
        const double vg = x + shift, d = vg - x1; double fall = 0.0, rise = 0.0;
        const double wide = std::abs (d) * gainNow; const int parts = wide < 3.0 ? 1 : std::min (12, 1 + (int) (wide / 6.0));
        for (int s = 0; s < parts; ++s)
            for (int k = 0; k < 6; ++k)
            {
                const double at = (s + gt[k]) / parts, v = gw[k] / parts * drain (x1 + at * d, rsNow);
                fall += (1.0 - at) * v; rise += at * v;
            }
        const double raw = rising + fall; x1 = vg; rising = rise;
        constexpr double a = 0.26794919243112270647;         // undo that average's gentle top-end loss
        const double vd = 6.0 * a * raw - 2.0 * a * c1 - a * a * c2; c2 = c1; c1 = vd;

        // the 0.1u charges through the two 10M: slow, and pulled about when the stage clips one side harder than the other
        shift += ((raw - vg) - vg) / (Rg * Cin * sr);

        const double up = Vcc - idle, down = idle;
        swing = std::max (swing, raw > idle ? (raw - idle) / up : (idle - raw) / down);
        const double y = drain (vgIdle2, rsNow) - vd; hy = hpf * (hy + y + hx); hx = -y;                       // output capacitor; upright polarity
        return hy * levelNow * p.output;
    }

    double gain() const { return gainNow; }
    double inputOhms() const { return ohms; }

private:
    static double target (const Params& p) { return p.hardwired ? 0.0 : knobOhms (p.boost); }

    void settle()
    {
        if (rs < solvedRs || rs > solvedRs)
        {
            const auto b = bias (rs); vgIdle = b.vg; idle = b.vd; gainNow = b.gain; ohms = b.inputOhms; solvedRs = rs; solvedPickup = -1;
            double e = 0.0, m = 0.0, v[48];                                            // loudness of a picked note through the curve
            for (int i = 0; i < 48; ++i) { v[i] = drain (b.vg + 0.2 * std::sin (2.0 * pi * (i + 0.5) / 48.0), rs); m += v[i] / 48.0; }
            for (double q : v) e += (q - m) * (q - m) / 48.0;
            matched = 0.2 * std::sqrt (0.5) / std::sqrt (e);
        }
        if (first) { rsNow = rs; vgIdle2 = vgPrev = vgIdle; }
        if (pickup > 0 && pickup != solvedPickup) loading();
        solvedPickup = pickup;
    }

    // What this input does to a pickup, compared with the 1M interface input the guitar was recorded through.
    void loading()
    {
        const bool hb = pickup == 2;
        const double L = hb ? 4.5 : 2.5, R = hb ? 8500.0 : 6000.0, pots = hb ? 250.0e3 : 125.0e3, cable = 600.0e-12;
        const double cg = 24.0e-12 + 7.0e-12 * (1.0 + gainNow);                        // the transistor's own capacitance grows with gain too
        auto poly = [&] (double load, double C, std::array<double, 3>& q) { const double G = 1.0 / pots + 1.0 / load; q = { L * C, R * C + L * G, 1.0 + R * G }; };
        std::array<double, 3> n, d; poly (1.0e6, cable, n); poly (ohms, cable + cg, d);
        const double f0 = std::min (1.0 / (2.0 * pi * std::sqrt (d[0])), sr * 0.4), c = 2.0 * pi * f0 / std::tan (pi * f0 / sr);
        auto z = [c] (const std::array<double, 3>& q) { return std::array<double, 3> { q[0] * c * c + q[1] * c + q[2], 2.0 * (q[2] - q[0] * c * c), q[0] * c * c - q[1] * c + q[2] }; };
        const auto N = z (n), D = z (d);
        b0 = N[0] / D[0]; b1 = N[1] / D[0]; b2 = N[2] / D[0]; a1 = D[1] / D[0]; a2 = D[2] / D[0];
    }

public:
    void setLevel (const Params& p) { level = p.match ? matched : 1.0; if (first) { levelNow = level; first = false; } hpf = std::exp (-2.0 * pi * 3.0 / sr); }
    void restart() { first = true; }

private:
    double sr = 48000, rs = 500, rsNow = 500, solvedRs = -1, vgIdle = 2, vgIdle2 = 2, vgPrev = 2, idle = 5, gainNow = 1, ohms = 1.0e6, matched = 1, level = 1, levelNow = 1, hpf = 0.9996;
    double shift = 2, x1 = 0, rising = 0, c1 = 0, c2 = 0, hx = 0, hy = 0, z1 = 0, z2 = 0, b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    int count = 0, pickup = 0, solvedPickup = -1; bool first = true;
};

class Engine
{
public:
    void prepare (double rate, const Params& p) { for (auto& c : ch) { c.restart(); c.prepare (rate, p); c.setLevel (p); } }
    void reset() { for (auto& c : ch) c.reset(); }
    template <class T> void process (T* const* x, int channels, int n, const Params& p)
    {
        swing = 0.0;
        for (int c = 0; c < std::min (channels, 2); ++c)
            for (int i = 0; i < n; ++i)
            {
                ch[(size_t) c].setLevel (p);
                const double in = std::isfinite ((double) x[c][i]) ? std::clamp ((double) x[c][i], -16.0, 16.0) : 0.0;
                x[c][i] = (T) ch[(size_t) c].process (in, p, swing);
            }
    }
    double lastSwing() const { return swing; }
    double gain() const { return ch[0].gain(); }
    double inputOhms() const { return ch[0].inputOhms(); }
private:
    std::array<Channel, 2> ch; double swing = 0.0;
};
}

// The Fetzer Valve: a common-source JFET whose source resistor is sized (Rs = 0.83 Vp / Idss) to bend it from its own square law
// to the 3/2-power law of a triode. Average J201, 9 V supply, parts from the published design notes: gain about 4.8 (13.6 dB).
namespace fetzer
{
    constexpr double Vcc = 9.0, Vp = 0.83, Idss = 0.64e-3, Rs = 1076.0, Rd = 10.3e3, gateOhms = 1.0e6;

    // drain voltage for a gate voltage, exact in cut-off, saturation and the triode region
    inline double drain (double vg)
    {
        const double K = 2.0 * Idss / (Vp * Vp), u = vg + Vp;
        if (u <= 0.0) return Vcc;
        const double Rt = Rd + Rs, ov = 2.0 * u / (1.0 + std::sqrt (1.0 + 2.0 * K * Rs * u));
        double I = 0.5 * K * ov * ov;
        if (Vcc - I * Rt < ov)
        {
            const double A = K * (0.5 * Rt * Rt - Rs * Rt), B = K * (u * Rt + Vcc * Rs - Vcc * Rt) + 1.0, C = K * (0.5 * Vcc * Vcc - Vcc * u);
            I = (-B + std::sqrt (std::max (0.0, B * B - 4.0 * A * C))) / (2.0 * A);
        }
        return Vcc - I * Rd;
    }
}

namespace adaa
{
    // undoes the gentle top-end loss of the averaging below. Zero latency.
    struct Compensator
    {
        static constexpr double a = 0.26794919243112270647;     // 2 - sqrt 3
        double z1 = 0.0, z2 = 0.0;
        void reset (double v = 0.0) { z1 = z2 = v; }
        double process (double x)
        {
            const double y = 6.0 * a * x - 2.0 * a * z1 - a * a * z2;
            z2 = z1; z1 = y;
            return y;
        }
    };

    // the curve averaged between samples (second-order ADAA by quadrature), so clipping does not fold back as aliasing
    struct QuadAdaa2
    {
        double x1 = 0.0, rising1 = 0.0;
        template <class Fn> void reset (Fn&& f, double x0 = 0.0) { x1 = x0; rising1 = 0.5 * f (x0); }
        template <class Fn> double process (double x, Fn&& f)
        {
            static constexpr double gt[4] = { 0.0694318442029737, 0.3300094782075719, 0.6699905217924281, 0.9305681557970263 };
            static constexpr double gw[4] = { 0.1739274225687269, 0.3260725774312731, 0.3260725774312731, 0.1739274225687269 };
            const double d = x - x1;
            double falling = 0.0, rising = 0.0;
            for (int k = 0; k < 4; ++k)
            {
                const double v = gw[k] * f (x1 + gt[k] * d);
                falling += (1.0 - gt[k]) * v;
                rising  += gt[k] * v;
            }
            const double y = rising1 + falling;
            x1 = x; rising1 = rising;
            return y;
        }
    };
}

// off <-> on, over 30 ms
struct Fade
{
    float w = 0.0f, step = 0.001f;
    void prepare (double rate) { step = (float) (1.0 / (0.03 * rate)); }
    float next (bool on) { w = on ? std::min (1.0f, w + step) : std::max (0.0f, w - step); return w; }
};

// Half a second of silence: the stage has rung out and can rest until something plays.
struct Rest
{
    double quiet = 0.0;
    bool resting (float* const* x, int channels, int n, double rate)
    {
        float peak = 0.0f;
        for (int c = 0; c < channels; ++c) for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (x[c][i]));
        if (! (peak < 1.0e-7f)) { quiet = 0.0; return false; }
        if (quiet > 0.5 * rate) return true;
        quiet += n; return false;
    }
};

inline double safe (float x) { return std::isfinite (x) ? std::clamp ((double) x, -16.0, 16.0) : 0.0; }

// In front: the booster, brought back to the level it was given, so the plugin behind it is driven no harder than before.
class Front
{
public:
    void prepare (double rate) { sr = rate; fade.prepare (rate); fade.w = 0.0f; start(); }

    void process (float* const* x, int channels, int n, bool on)
    {
        if (! on && fade.w <= 0.0f) return;
        if (on && fade.w <= 0.0f) start();
        if (rest.resting (x, channels, n, sr) && fade.w >= 1.0f && on) return;
        const auto p = fixed(); double swing = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const float w = fade.next (on);
            for (int c = 0; c < std::min (channels, 2); ++c)
            {
                const double y = booster[(size_t) c].process (safe (x[c][i]), p, swing) * unity;
                x[c][i] = w >= 1.0f ? (float) y : w <= 0.0f ? x[c][i] : x[c][i] + (float) (y - x[c][i]) * w;
            }
        }
    }

private:
    static striker::Params fixed() { striker::Params p; p.boost = 0.0; p.match = false; return p; }    // 0 = the 5k resistor
    void start()
    {
        const auto p = fixed();
        for (auto& b : booster) { b.restart(); b.prepare (sr, p); b.setLevel (p); }
        unity = 1.0 / booster[0].gain(); rest.quiet = 0.0;
    }

    double sr = 48000.0, unity = 1.0; Fade fade; Rest rest;
    std::array<striker::Channel, 2> booster;
};

// Behind: the volume knob, then the Fetzer Valve. The JFET makes up about 14 dB, so at 0 dB it is fed a small signal and stays clean.
class Back
{
public:
    void prepare (double rate)
    {
        sr = rate; fade.prepare (rate); fade.w = 0.0f;
        dcPole = std::exp (-2.0 * 3.14159265358979323846 * 5.0 / rate); glide = 1.0 - std::exp (-1.0 / (0.02 * rate)); start();
    }

    void process (float* const* x, int channels, int n, bool on, double volume)
    {
        if (! on && fade.w <= 0.0f) return;
        if (on && fade.w <= 0.0f) { start(); knob = volume; }
        if (rest.resting (x, channels, n, sr) && fade.w >= 1.0f && on) { knob = volume; return; }
        for (int i = 0; i < n; ++i)
        {
            const float w = fade.next (on); knob += (volume - knob) * glide;
            for (size_t c = 0; c < (size_t) std::min (channels, 2); ++c)
            {
                // the JFET turns the signal over, so it is fed upside down and comes out upright
                const double d = comp[c].process (jfet[c].process (-safe (x[c][i]) * knob * unity, fetzer::drain)) - idle;
                dcY[c] = dcPole * (dcY[c] + d - dcX[c]); dcX[c] = d;                                    // the output capacitor
                x[c][i] = w >= 1.0f ? (float) dcY[c] : w <= 0.0f ? x[c][i] : x[c][i] + (float) (dcY[c] - x[c][i]) * w;
            }
        }
    }

private:
    void start()
    {
        idle = fetzer::drain (0.0); unity = 0.002 / (fetzer::drain (-0.001) - fetzer::drain (0.001)); rest.quiet = 0.0;
        for (size_t c = 0; c < 2; ++c) { jfet[c].reset (fetzer::drain); comp[c].reset (idle); dcX[c] = dcY[c] = 0.0; }
    }

    double sr = 48000.0, idle = 0.0, unity = 1.0, knob = 1.0, glide = 0.001, dcPole = 0.999; Fade fade; Rest rest;
    std::array<adaa::QuadAdaa2, 2> jfet; std::array<adaa::Compensator, 2> comp; std::array<double, 2> dcX {}, dcY {};
};
}
