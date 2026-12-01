#pragma once
// Små DSP-byggstenar utan beroenden (ingen JUCE) så att kärnan kan testas fristående.
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace gs {

constexpr float kPi    = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
inline float gainToDb (float g)  { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
inline float midiToHz (float m)  { return 440.0f * std::exp2 ((m - 69.0f) / 12.0f); }
inline float hzToMidi (float f)  { return 69.0f + 12.0f * std::log2 (f / 440.0f); }

// Koefficient per sampel som ger -60 dB efter t60 sekunder.
inline float t60Coef (float t60s, float sr) { return std::exp (-6.907755f / (std::max (t60s, 1.0e-4f) * sr)); }
// En-pols utjämning: andel per sampel för tidskonstant tau.
inline float onePoleCoef (float tauSec, float sr) { return 1.0f - std::exp (-1.0f / (std::max (tauSec, 1.0e-6f) * sr)); }

// ---- Sinustabell (fas i cykler 0..1) ----
struct SineTable
{
    static constexpr int N = 4096;
    float t[N + 1];
    SineTable() { for (int i = 0; i <= N; ++i) t[i] = std::sin (kTwoPi * (float) i / (float) N); }
    static const float* data() { static SineTable s; return s.t; }
};

inline float fastSin (const float* tab, float ph)
{
    ph -= std::floor (ph);
    const float x = ph * (float) SineTable::N;
    int i = (int) x;
    if (i >= SineTable::N) i = SineTable::N - 1;
    const float fr = x - (float) i;
    return tab[i] + (tab[i + 1] - tab[i]) * fr;
}

// ---- Brusgenerator ----
struct Rng
{
    uint32_t s = 0x12345678u;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s & 0xFFFFFF) / 8388608.0f - 1.0f; }
    float uni()  { return 0.5f * (next() + 1.0f); }
};

// ---- PolyBLEP för alias-fria saw/pulse ----
inline float polyBlep (float t, float dt)
{
    if (t < dt)        { t /= dt;               return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt;   return t * t + t + t + 1.0f; }
    return 0.0f;
}
inline float sawBlep (float ph, float dt)            { return 2.0f * ph - 1.0f - polyBlep (ph, dt); }
inline float pulseBlep (float ph, float dt, float pw)
{
    float v = ph < pw ? 1.0f : -1.0f;
    v += polyBlep (ph, dt);
    float t2 = ph + 1.0f - pw; t2 -= std::floor (t2);
    v -= polyBlep (t2, dt);
    return v;
}

// ---- RBJ-biquad ----
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void lowpass (float fc, float q, float sr)  { design (fc, q, sr, false); }
    void highpass (float fc, float q, float sr) { design (fc, q, sr, true); }
    void peak (float fc, float q, float gainDb, float sr)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f), w0 = kTwoPi * std::min (fc, 0.45f * sr) / sr;
        const float c = std::cos (w0), alpha = std::sin (w0) / (2.0f * q), a0 = 1 + alpha / A;
        b0 = (1 + alpha * A) / a0; b1 = -2 * c / a0; b2 = (1 - alpha * A) / a0; a1 = -2 * c / a0; a2 = (1 - alpha / A) / a0;
    }
    void shelf (float fc, float gainDb, float sr, bool high)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f), w0 = kTwoPi * std::min (fc, 0.45f * sr) / sr;
        const float c = std::cos (w0), s = std::sin (w0), alpha = s / 2.0f * std::sqrt (2.0f);   // S = 1
        const float sq = 2.0f * std::sqrt (A) * alpha;
        float B0, B1, B2, A0, A1, A2;
        if (! high)
        {
            B0 = A * ((A + 1) - (A - 1) * c + sq); B1 = 2 * A * ((A - 1) - (A + 1) * c); B2 = A * ((A + 1) - (A - 1) * c - sq);
            A0 = (A + 1) + (A - 1) * c + sq;       A1 = -2 * ((A - 1) + (A + 1) * c);    A2 = (A + 1) + (A - 1) * c - sq;
        }
        else
        {
            B0 = A * ((A + 1) + (A - 1) * c + sq); B1 = -2 * A * ((A - 1) + (A + 1) * c); B2 = A * ((A + 1) + (A - 1) * c - sq);
            A0 = (A + 1) - (A - 1) * c + sq;       A1 = 2 * ((A - 1) - (A + 1) * c);      A2 = (A + 1) - (A - 1) * c - sq;
        }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    void reset() { z1 = z2 = 0; }
    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
private:
    void design (float fc, float q, float sr, bool hp)
    {
        const float w0 = kTwoPi * std::min (fc, 0.45f * sr) / sr;
        const float c = std::cos (w0), alpha = std::sin (w0) / (2.0f * q);
        const float a0 = 1.0f + alpha;
        if (hp) { b0 = (1 + c) * 0.5f; b1 = -(1 + c); b2 = b0; }
        else    { b0 = (1 - c) * 0.5f; b1 = 1 - c;    b2 = b0; }
        a1 = -2.0f * c; a2 = 1.0f - alpha;
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }
};

// ---- Zavalishin/Simper state-variable filter (lågpass) ----
struct SVF
{
    float ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0;
    void set (float fc, float res, float sr)
    {
        fc = std::clamp (fc, 20.0f, 0.45f * sr);
        const float g = std::tan (kPi * fc / sr);
        const float k = 2.0f - 1.95f * std::clamp (res, 0.0f, 1.0f);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void reset() { ic1 = ic2 = 0; }
    float lp (float v0)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        return v2;
    }
};

// ---- ADSR (linjär attack, exponentiell decay/release) ----
struct Env
{
    enum Stage { Idle, Att, Dec, Sus, Rel } st = Idle;
    float v = 0, attInc = 1, decC = 0, sus = 1, relC = 0;

    void set (float a, float d, float s, float r, float sr)
    {
        attInc = 1.0f / std::max (1.0f, a * sr);
        decC = t60Coef (d, sr); sus = s; relC = t60Coef (r, sr);
    }
    void noteOn()  { st = Att; }
    void noteOff() { if (st != Idle) st = Rel; }
    void kill (float sr) { relC = t60Coef (0.01f, sr); st = Rel; }
    bool idle() const { return st == Idle; }
    float next()
    {
        switch (st)
        {
            case Att: v += attInc; if (v >= 1.0f) { v = 1.0f; st = Dec; } break;
            case Dec: v = sus + (v - sus) * decC;
                      if (v - sus < 1.0e-4f) { v = sus; st = (sus <= 0.0f ? Idle : Sus); } break;
            case Sus: v = sus; break;
            case Rel: v *= relC; if (v < 1.0e-5f) { v = 0; st = Idle; } break;
            default: break;
        }
        return v;
    }
};

} // namespace gs
