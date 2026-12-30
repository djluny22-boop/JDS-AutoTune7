#pragma once
#include <vector>
#include <cmath>
#include <algorithm>

// Detección YIN + desplazamiento TD-PSOLA (conserva los formantes).
struct Settings {
    float retuneMs = 20, flex = 0, humanize = 0, transpose = 0, formant = 0, a4 = 440;
    int noteMask = 0xFFF;   // bit 0 = Do
    int midiNote = -1;      // >=0 fuerza esa nota
};

class PitchCorrector {
public:
    static constexpr int N = 1 << 15, M = N - 1, hop = 256;
    float detectedMidi = -1, targetMidi = -1;

    void prepare(double sampleRate, float minHz, float maxHz) {
        sr = sampleRate;
        maxP = (int)(sr / minHz); minP = (int)(sr / maxHz);
        latency = 3 * maxP + 8;
        for (auto& v : in)  v.assign(N, 0.f);
        for (auto& v : out) v.assign(N, 0.f);
        weight.assign(N, 0.f); mono.assign(N, 0.f); d.assign(maxP + 2, 0.f);
        w = 0; nextSynth = mark = 0; corr = 0; held = 0; period = sr / 200; voiced = false;
        detectedMidi = targetMidi = -1;
    }
    int getLatency() const { return latency; }

    void process(float* left, float* right, int num, const Settings& s) {
        float* io[2] = { left, right ? right : left };
        for (int i = 0; i < num; ++i) {
            const float l = io[0][i], r = io[1][i];
            in[0][w & M] = l; in[1][w & M] = r; mono[w & M] = 0.5f * (l + r);
            ++w;
            if (w % hop == 0) analyse(s);
            while (nextSynth + 2 * period <= (double)w) grain(s);

            const long long t = w - 1 - latency;
            float y[2] = { 0, 0 };
            if (t >= 0) {
                const float g = 1.f / std::max(weight[t & M], 0.35f);
                for (int c = 0; c < 2; ++c) { y[c] = out[c][t & M] * g; out[c][t & M] = 0; }
                weight[t & M] = 0;
            }
            io[0][i] = y[0];
            if (right) right[i] = y[1];
        }
    }

private:
    void analyse(const Settings& s) {
        const int W = maxP;
        if (w < 2 * W + 2) return;
        const long long start = w - 2 * W - 1;
        double sum = 0; int best = -1;
        d[0] = 1;
        for (int tau = 1; tau <= maxP; ++tau) {
            float acc = 0;
            for (int j = 0; j < W; ++j) {
                const float x = mono[(start + j) & M] - mono[(start + j + tau) & M];
                acc += x * x;
            }
            sum += acc;
            d[tau] = sum > 0 ? (float)(acc * tau / sum) : 1.f;
        }
        for (int tau = std::max(2, minP); tau < maxP; ++tau)
            if (d[tau] < 0.15f) {
                while (tau + 1 < maxP && d[tau + 1] < d[tau]) ++tau;
                best = tau; break;
            }
        float energy = 0;
        for (int j = 0; j < W; ++j) { const float x = mono[(start + j) & M]; energy += x * x; }
        voiced = best > 0 && energy / W > 1.0e-6f;
        if (!voiced) { period = sr / 200; corr = 0; held = 0; detectedMidi = targetMidi = -1; return; }

        const float a = d[best - 1], b = d[best], c = d[best + 1], den = a - 2 * b + c;
        period = best + (std::abs(den) > 1.0e-9f ? 0.5f * (a - c) / den : 0.f);
        const float midi = 69.f + 12.f * std::log2((float)(sr / period) / s.a4);
        detectedMidi = midi;

        float target = midi;
        if (s.midiNote >= 0) target = (float)s.midiNote;
        else if (s.noteMask != 0) {
            float bestDist = 100;
            for (int n = (int)midi - 12; n <= (int)midi + 12; ++n)
                if (s.noteMask & (1 << (((n % 12) + 12) % 12))) {
                    float dist = std::abs(n - midi);
                    if (n == (int)targetMidi) dist -= 0.15f;   // histéresis
                    if (dist < bestDist) { bestDist = dist; target = (float)n; }
                }
        }
        const double dt = hop / sr;
        held = (target == targetMidi) ? held + dt : 0;
        targetMidi = target;

        float diff = target - midi;
        const float window = 1.f - 0.9f * s.flex / 100.f;
        if (s.flex > 0 && std::abs(diff) > window) diff *= std::pow(window / std::abs(diff), 2.f);
        double tau = s.retuneMs * 0.001;
        tau += s.humanize * 0.004 * std::clamp((held - 0.1) / 0.3, 0.0, 1.0);  // notas largas
        const float k = tau <= 0 ? 1.f : (float)(1.0 - std::exp(-dt / tau));
        corr += (diff - corr) * k;
    }

    void grain(const Settings& s) {
        const double P = period;
        double ratio = 1, f = 1;
        if (voiced) {
            ratio = std::clamp(std::pow(2.0, (corr + s.transpose) / 12.0), 0.5, 2.0);
            f = std::pow(2.0, s.formant / 12.0);
            if (std::abs(mark - nextSynth) > 2 * P) mark = nextSynth;
            while (mark + 0.5 * P < nextSynth) mark += P;
            while (mark - 0.5 * P > nextSynth) mark -= P;
        } else mark = nextSynth;

        const int half = (int)P;
        const long long centre = (long long)std::floor(nextSynth);
        const double frac = nextSynth - centre;
        for (int k = -half; k <= half; ++k) {
            const long long o = centre + k;
            const double x = k - frac;
            if (o < 0 || o < w - 1 - latency || std::abs(x) >= P) continue;
            const float h = 0.5f + 0.5f * (float)std::cos(3.14159265358979 * x / P);
            const double src = mark + x * f;
            if (src < 0) continue;
            const long long i0 = (long long)src;
            const float fr = (float)(src - i0);
            for (int c = 0; c < 2; ++c)
                out[c][o & M] += h * (in[c][i0 & M] * (1 - fr) + in[c][(i0 + 1) & M] * fr);
            weight[o & M] += h;
        }
        nextSynth += P / ratio;
    }

    double sr = 44100, period = 220, nextSynth = 0, mark = 0, held = 0;
    float corr = 0; bool voiced = false;
    int maxP = 441, minP = 55, latency = 1331;
    long long w = 0;
    std::vector<float> in[2], out[2], weight, mono, d;
};
