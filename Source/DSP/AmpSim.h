#pragma once
// Amp-simulator: noise gate -> tight -> 1-3 rörsteg (4x oversamplade) -> tonestack
// -> slutsteg -> presence -> kabinettsimulering. Ingen JUCE.
#include "DSPCommon.h"
#include <vector>
#include <array>

namespace am {
using namespace gs;

enum AmpModel { Clean = 0, Crunch, Lead, NumModels };
inline const char* modelName (int m)
{
    static const char* n[] = { "Clean", "Crunch", "Lead" };
    return (m >= 0 && m < NumModels) ? n[m] : "?";
}

struct AmpParams
{
    int   model = Crunch;
    float gain = 0.5f;        // 0..1
    float bass = 0, mid = 0, treble = 0, presence = 0;   // dB, ±12
    float masterDb = 0;
    bool  cab = true;
    float gateDb = -70.0f;    // noise gate (−90 = av)
};

// Snabb tanh-approximation (Padé), mjukt begränsad.
inline float fastTanh (float x)
{
    x = std::clamp (x, -4.5f, 4.5f);
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
// Asymmetrisk "rör"-kurva: jämna övertoner. DC tas bort av kopplingsfiltret efteråt.
inline float tube (float x, float bias) { return fastTanh (x + bias) - fastTanh (bias); }

// 4x oversampling med polyfas-FIR (Kaiser-fönstrad sinc)
class Oversampler4
{
public:
    static constexpr int L = 4, TPP = 24, T = L * TPP;
    Oversampler4()
    {
        const double fc = 0.5 / L * 0.92, beta = 8.0;
        auto bessel0 = [] (double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        double sum = 0;
        for (int i = 0; i < T; ++i)
        {
            const double n = i - (T - 1) * 0.5;
            const double sinc = n == 0 ? 2 * fc : std::sin (2 * 3.14159265358979323846 * fc * n) / (3.14159265358979323846 * n);
            const double r = 2.0 * i / (T - 1) - 1.0;
            const double w = bessel0 (beta * std::sqrt (std::max (0.0, 1 - r * r))) / bessel0 (beta);
            h[(size_t) i] = (float) (sinc * w); sum += h[(size_t) i];
        }
        for (auto& v : h) v = (float) (v / sum);
        reset();
    }
    void reset() { upBuf.fill (0); downBuf.fill (0); upPos = 0; downPos = 0; }

    // ett insampel -> 4 översamplade
    void up (float x, float* out)
    {
        upPos = (upPos + TPP - 1) % TPP;
        upBuf[(size_t) upPos] = x; upBuf[(size_t) (upPos + TPP)] = x;
        const float* b = &upBuf[(size_t) upPos];
        for (int p = 0; p < L; ++p)
        {
            float s = 0;
            for (int k = 0; k < TPP; ++k) s += b[k] * h[(size_t) (k * L + p)];
            out[p] = s * (float) L;
        }
    }
    // 4 översamplade -> ett utsampel
    float down (const float* in)
    {
        for (int p = 0; p < L; ++p)
        {
            downPos = (downPos + T - 1) % T;
            downBuf[(size_t) downPos] = in[p]; downBuf[(size_t) (downPos + T)] = in[p];
        }
        const float* b = &downBuf[(size_t) downPos];
        float s = 0;
        for (int k = 0; k < T; ++k) s += b[k] * h[(size_t) k];
        return s;
    }
private:
    std::array<float, T> h {};
    std::array<float, 2 * TPP> upBuf {};
    std::array<float, 2 * T> downBuf {};
    int upPos = 0, downPos = 0;
};

class AmpSim
{
public:
    void prepare (double sampleRate) { sr = (float) sampleRate; osr = sr * 4.0f; dirty = true; setParams (p); reset(); }

    void reset()
    {
        os.reset();
        for (auto* b : { &inHp, &tight, &bassF, &midF, &trebF, &presF, &cab1, &cab2, &cab3, &cab4, &cab5, &cab6 }) b->reset();
        for (auto& s : st) { s.hp = 0; s.hpx = 0; s.lp = 0; }
        sag = 0; gateEnv = 0; gateGain = 1;
    }

    void setParams (const AmpParams& np)
    {
        const bool changed = dirty || np.model != p.model || np.gain != p.gain || np.bass != p.bass || np.mid != p.mid
                          || np.treble != p.treble || np.presence != p.presence;
        p = np;
        if (! changed) return;
        dirty = false;

        const float g = std::clamp (p.gain, 0.0f, 1.0f);
        switch (p.model)
        {
            case Clean:  nStages = 1; pre = 1.0f + 6.0f * g * g;  stageG = { 1.2f + 2.5f * g, 1, 1 };        tightHz = 60;  break;
            case Crunch: nStages = 2; pre = 1.5f + 14.0f * g * g; stageG = { 2.0f + 6.0f * g, 1.5f + 3.0f * g, 1 }; tightHz = 90;  break;
            default:     nStages = 3; pre = 2.0f + 30.0f * g * g; stageG = { 3.0f + 8.0f * g, 2.5f + 5.0f * g, 2.0f + 3.0f * g }; tightHz = 130; break;
        }
        inHp.highpass (30.0f, 0.707f, sr);
        tight.highpass (tightHz, 0.6f, sr);
        for (int i = 0; i < 3; ++i)
        {
            st[(size_t) i].hpC = onePoleCoef (1.0f / (kTwoPi * (i == 0 ? 25.0f : 60.0f)), osr);
            st[(size_t) i].lpC = onePoleCoef (1.0f / (kTwoPi * (p.model == Clean ? 9000.0f : 7000.0f - 1200.0f * (float) i)), osr);
        }
        // tonestack (förenklad men musikalisk)
        bassF.shelf (120.0f, p.bass, sr, false);
        midF.peak (p.model == Lead ? 650.0f : 800.0f, 0.7f, p.mid + (p.model == Lead ? -3.0f : 0.0f), sr);
        trebF.shelf (2500.0f, p.treble, sr, true);
        presF.shelf (4500.0f, p.presence, sr, true);
        // kabinett 4x12-ish
        cab1.highpass (75.0f, 0.8f, sr);
        cab2.peak (115.0f, 1.4f, 4.0f, sr);
        cab3.peak (450.0f, 1.0f, -3.0f, sr);
        cab4.peak (2300.0f, 1.2f, 4.0f, sr);
        cab5.lowpass (5200.0f, 0.9f, sr);
        cab6.lowpass (7500.0f, 0.6f, sr);
        // ungefärlig nivåkompensation så gain-ratten inte bara blir en volymratt
        makeup = 1.0f / (0.35f + 0.65f * std::sqrt (pre * 0.25f + 0.75f));
    }
    const AmpParams& params() const { return p; }

    void process (const float* in, float* out, int n)
    {
        const float master = dbToGain (p.masterDb);
        const float gateThr = dbToGain (p.gateDb);
        const float gA = onePoleCoef (0.001f, sr), gR = onePoleCoef (0.05f, sr);
        float up[4];
        for (int i = 0; i < n; ++i)
        {
            float x = inHp.process (in[i]);
            // noise gate
            const float r = std::fabs (x);
            gateEnv += (r - gateEnv) * (r > gateEnv ? gA : gR);
            const float target = (p.gateDb <= -89.0f || gateEnv > gateThr) ? 1.0f : 0.0f;
            gateGain += (target - gateGain) * (target > gateGain ? 0.01f : 0.0008f);
            x *= gateGain;

            x = tight.process (x) * pre;
            os.up (x, up);
            for (int k = 0; k < 4; ++k)
            {
                float v = up[k];
                for (int s = 0; s < nStages; ++s)
                {
                    auto& S = st[(size_t) s];
                    v = tube (v * stageG[(size_t) s], 0.25f);
                    // kopplingskondensator (högpass) + Miller-lågpass
                    S.hp += (v - S.hp) * S.hpC; v -= S.hp;
                    S.lp += (v - S.lp) * S.lpC; v = S.lp;
                }
                up[k] = v;
            }
            float y = os.down (up);

            y = trebF.process (midF.process (bassF.process (y)));
            // slutsteg med lite "sag"
            const float drive = master * 1.4f;
            sag += (std::fabs (y) - sag) * 0.0005f;
            y = fastTanh (y * drive / (1.0f + 0.6f * sag)) / std::max (0.6f, fastTanh (drive));
            y = presF.process (y);
            if (p.cab) y = cab6.process (cab5.process (cab4.process (cab3.process (cab2.process (cab1.process (y)))))) * 1.3f;
            out[i] = y * makeup * 0.7f;
        }
    }

private:
    struct Stage { float hp = 0, hpx = 0, lp = 0, hpC = 0, lpC = 0; };
    float sr = 48000, osr = 192000;
    AmpParams p;
    bool dirty = true;
    Oversampler4 os;
    Biquad inHp, tight, bassF, midF, trebF, presF, cab1, cab2, cab3, cab4, cab5, cab6;
    std::array<Stage, 3> st;
    std::array<float, 3> stageG { 1, 1, 1 };
    int nStages = 2;
    float pre = 1, tightHz = 90, makeup = 1, sag = 0, gateEnv = 0, gateGain = 1;
};

} // namespace am
