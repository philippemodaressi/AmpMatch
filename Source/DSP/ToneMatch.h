#pragma once
// Tonmatchning: analyserar referensljud och din egen gitarr, väljer amp/gain
// och räknar fram en minimum-fas FIR-EQ som gör att du låter som referensen.
#include "AmpSim.h"
#include <complex>
#include <vector>
#include <array>
#include <functional>

namespace am {

// ---------- FFT (radix-2, iterativ) ----------
inline void fft (std::vector<std::complex<double>>& a, bool inverse)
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
        const double ang = 2.0 * 3.14159265358979323846 / (double) len * (inverse ? 1 : -1);
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1);
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v; a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse) for (auto& x : a) x /= (double) n;
}

// ---------- Bandspektrum: 1/12-oktavsband 40 Hz .. ~12 kHz ----------
constexpr int NB = 100;
inline float bandHz (int k) { return 40.0f * std::exp2 ((float) k / 12.0f); }
using Bands = std::array<float, NB>;

struct Analysis
{
    Bands db {};          // normaliserat (medel 150 Hz–4 kHz = 0 dB)
    float flatDb = -15;   // spektral "fuzz" 800 Hz–4 kHz: högre = mer distortion (intermodulation)
    float decayDbs = -20; // hur snabbt toner klingar av (dB/s): närmare 0 = mer kompression/sustain
    float seconds = 0;    // hur mycket ljud som faktiskt användes
    bool  valid = false;
};

inline void normalise (Bands& b)
{
    double s = 0; int c = 0;
    for (int k = 0; k < NB; ++k) if (bandHz (k) >= 150 && bandHz (k) <= 4000) { s += b[(size_t) k]; ++c; }
    const float m = (float) (s / std::max (c, 1));
    for (auto& v : b) v -= m;
}

inline Analysis analyse (const float* x, size_t n, float sr)
{
    Analysis A;
    const int N = sr > 60000 ? 8192 : 4096, hop = N / 4;
    if (n < (size_t) N * 2) return A;

    std::vector<double> win ((size_t) N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * i / (N - 1));

    // vilka FFT-bins hör till vilket band (1/6-oktav brett fönster runt bandets mitt)
    std::array<int, NB> lo {}, hi {};
    for (int k = 0; k < NB; ++k)
    {
        const float fc = bandHz (k);
        int a = (int) std::ceil (fc * std::exp2 (-1.0f / 12.0f) * N / sr), b = (int) std::floor (fc * std::exp2 (1.0f / 12.0f) * N / sr);
        const int nearest = (int) std::lround (fc * N / sr);
        if (b < a) a = b = nearest;
        lo[(size_t) k] = std::clamp (a, 1, N / 2 - 1); hi[(size_t) k] = std::clamp (b, 1, N / 2 - 1);
    }

    std::vector<std::array<float, NB>> frames;
    std::vector<float> rms, flat;
    std::vector<std::pair<int, int>> flatBands;                    // tersband för "fuzz"-mätningen
    for (float f0 = 800.0f; f0 * 1.26f < 4000.0f; f0 *= 1.26f)
        flatBands.push_back ({ (int) (f0 * N / sr), std::max ((int) (f0 * 1.26f * N / sr), (int) (f0 * N / sr) + 2) });
    std::vector<std::complex<double>> buf ((size_t) N);
    for (size_t s = 0; s + (size_t) N <= n; s += (size_t) hop)
    {
        double e = 0;
        for (int i = 0; i < N; ++i) { const double v = x[s + (size_t) i]; e += v * v; buf[(size_t) i] = v * win[(size_t) i]; }
        fft (buf, false);
        std::array<float, NB> bp {};
        for (int k = 0; k < NB; ++k)
        {
            double p = 0;
            for (int b = lo[(size_t) k]; b <= hi[(size_t) k]; ++b) p += std::norm (buf[(size_t) b]);
            bp[(size_t) k] = (float) (p / (hi[(size_t) k] - lo[(size_t) k] + 1));
        }
        frames.push_back (bp);
        rms.push_back ((float) std::sqrt (e / N));
        double fa = 0;                                             // spektral flathet (geo/aritm. medel)
        for (auto& fb : flatBands)
        {
            double lg = 0, ar = 0;
            for (int b = fb.first; b < fb.second; ++b) { const double pw = std::norm (buf[(size_t) b]) + 1.0e-20; lg += std::log (pw); ar += pw; }
            const int cnt = fb.second - fb.first;
            fa += lg / cnt - std::log (ar / cnt);
        }
        flat.push_back ((float) (fa / (double) flatBands.size() * 4.3429));
    }
    const float maxR = *std::max_element (rms.begin(), rms.end());
    if (maxR < 1.0e-6f) return A;

    std::array<double, NB> acc {};
    int used = 0;
    std::vector<float> fl;
    const float hopSec = (float) hop / sr;
    for (size_t f = 0; f < frames.size(); ++f)
        if (rms[f] > maxR * 0.0178f)                       // ignorera tystnad (-35 dB)
        {
            for (int k = 0; k < NB; ++k) acc[(size_t) k] += frames[f][(size_t) k];
            ++used;
            fl.push_back (flat[f]);
        }
    if (used < 4) return A;

    // Avklingning mäts per oktavband (80 Hz–5 kHz): lutningen i ett band påverkas inte av EQ.
    std::vector<float> octMedians;
    for (int o = 1; o <= 6; ++o)
    {
        std::vector<float> lv (frames.size());
        float mx = -300;
        for (size_t f = 0; f < frames.size(); ++f)
        {
            double pw = 0; for (int k = 12 * o; k < 12 * o + 12; ++k) pw += frames[f][(size_t) k];
            lv[f] = 10.0f * (float) std::log10 (pw + 1.0e-20); mx = std::max (mx, lv[f]);
        }
        std::vector<float> d;
        for (size_t f = 1; f < frames.size(); ++f)
            if (lv[f] > mx - 30.0f && rms[f] > maxR * 0.0178f)
            {
                const float r = (lv[f] - lv[f - 1]) / hopSec;
                if (r < 0 && r > -100) d.push_back (r);
            }
        if (d.size() >= 4) { std::nth_element (d.begin(), d.begin() + (long) d.size() / 2, d.end()); octMedians.push_back (d[d.size() / 2]); }
    }
    for (int k = 0; k < NB; ++k) A.db[(size_t) k] = 10.0f * (float) std::log10 (acc[(size_t) k] / used + 1.0e-20);
    normalise (A.db);
    auto median = [] (std::vector<float>& v, float def)
    { if (v.empty()) return def; std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end()); return v[v.size() / 2]; };
    A.flatDb = median (fl, -15.0f);
    A.decayDbs = median (octMedians, -20.0f);
    A.seconds = (float) used * (float) hop / sr;
    A.valid = true;
    return A;
}

// Medelvärde av flera referensfiler (varje fil väger lika).
inline Analysis combine (const std::vector<Analysis>& v)
{
    Analysis R; int c = 0;
    for (auto& a : v) if (a.valid)
    {
        for (int k = 0; k < NB; ++k) R.db[(size_t) k] += a.db[(size_t) k];
        R.flatDb += a.flatDb; R.decayDbs += a.decayDbs; R.seconds += a.seconds; ++c;
    }
    if (c == 0) return R;
    for (auto& d : R.db) d /= (float) c;
    R.flatDb = (R.flatDb + 15.0f) / (float) c; R.decayDbs = (R.decayDbs + 20.0f) / (float) c; R.valid = true;
    normalise (R.db);
    return R;
}

// Korrektionskurva = referens − egen, utjämnad och begränsad.
inline Bands correctionCurve (const Bands& ref, const Bands& own, float maxDb = 15.0f)
{
    Bands raw {}, out {};
    for (int k = 0; k < NB; ++k) raw[(size_t) k] = ref[(size_t) k] - own[(size_t) k];
    for (int k = 0; k < NB; ++k)                                   // utjämning ±1/6 oktav
    {
        float s = 0; int c = 0;
        for (int j = std::max (0, k - 2); j <= std::min (NB - 1, k + 2); ++j) { s += raw[(size_t) j]; ++c; }
        out[(size_t) k] = std::clamp (s / (float) c, -maxDb, maxDb);
    }
    normalise (out);
    const float kLo = 7.0f, kHi0 = 12.0f * std::log2 (9000.0f / 40.0f);
    for (int k = 0; k < NB; ++k)                                   // tona ut i kanterna
    {
        float w = 1.0f;
        if ((float) k < kLo) w = 0.5f - 0.5f * std::cos (3.14159265f * (float) k / kLo);
        if ((float) k > kHi0) w = 0.5f + 0.5f * std::cos (3.14159265f * std::min (1.0f, ((float) k - kHi0) / ((float) (NB - 1) - kHi0)));
        out[(size_t) k] = std::clamp (out[(size_t) k], -maxDb, maxDb) * w;
    }
    return out;
}

inline float interpBands (const Bands& b, float f)
{
    const float pos = 12.0f * std::log2 (std::max (f, 1.0f) / 40.0f);
    if (pos <= 0) return b[0];
    if (pos >= NB - 1) return b[NB - 1];
    const int i = (int) pos; const float fr = pos - (float) i;
    return b[(size_t) i] + (b[(size_t) i + 1] - b[(size_t) i]) * fr;
}

// Minimum-fas FIR (ingen latens) via kepstrum-metoden.
inline std::vector<float> designMinPhase (const Bands& corrDb, float amount, float sr, int taps = 1024)
{
    const int N = sr > 60000 ? 16384 : 8192;
    std::vector<std::complex<double>> X ((size_t) N);
    for (int i = 0; i <= N / 2; ++i)
    {
        const float f = (float) i * sr / (float) N;
        const double ln = (double) interpBands (corrDb, f) * amount / 20.0 * std::log (10.0);
        X[(size_t) i] = ln;
        if (i > 0 && i < N / 2) X[(size_t) (N - i)] = ln;
    }
    fft (X, true);                                   // reellt kepstrum
    for (int i = 1; i < N / 2; ++i) X[(size_t) i] *= 2.0;
    for (int i = N / 2 + 1; i < N; ++i) X[(size_t) i] = 0.0;
    X[0] = X[0].real(); X[(size_t) N / 2] = X[(size_t) N / 2].real();
    fft (X, false);
    for (auto& v : X) v = std::exp (v);
    fft (X, true);
    std::vector<float> h ((size_t) taps);
    const int fade = taps / 4;
    for (int i = 0; i < taps; ++i)
    {
        double w = 1.0;
        if (i >= taps - fade) w = 0.5 + 0.5 * std::cos (3.14159265358979 * (i - (taps - fade)) / fade);
        h[(size_t) i] = (float) (X[(size_t) i].real() * w);
    }
    return h;
}

// Direktform-FIR med dubblerad ringbuffert (kontinuerligt minne -> snabb inre loop).
class FIR
{
public:
    void setTaps (const std::vector<float>& t)
    {
        if (t.size() != taps.size()) { taps.assign (t.size(), 0); buf.assign (t.size() * 2, 0); pos = 0; }
        // lagras baklänges så att den inre loopen går framåt i minnet
        for (size_t i = 0; i < t.size(); ++i) taps[i] = t[t.size() - 1 - i];
    }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }
    bool empty() const { return taps.empty(); }

    void process (const float* in, float* out, int n)
    {
        const size_t L = taps.size();
        if (L == 0) { if (in != out) std::copy (in, in + n, out); return; }
        for (int i = 0; i < n; ++i)
        {
            buf[pos] = in[i]; buf[pos + L] = in[i];
            pos = (pos + 1) % L;
            const float* b = &buf[pos];          // b[0] äldst ... b[L-1] nyast
            float a0 = 0, a1 = 0, a2 = 0, a3 = 0, a4 = 0, a5 = 0, a6 = 0, a7 = 0;
            size_t k = 0;
            for (; k + 8 <= L; k += 8)
            {
                a0 += b[k] * taps[k];         a1 += b[k + 1] * taps[k + 1];
                a2 += b[k + 2] * taps[k + 2]; a3 += b[k + 3] * taps[k + 3];
                a4 += b[k + 4] * taps[k + 4]; a5 += b[k + 5] * taps[k + 5];
                a6 += b[k + 6] * taps[k + 6]; a7 += b[k + 7] * taps[k + 7];
            }
            float s = ((a0 + a1) + (a2 + a3)) + ((a4 + a5) + (a6 + a7));
            for (; k < L; ++k) s += b[k] * taps[k];
            out[i] = s;
        }
    }
private:
    std::vector<float> taps, buf;
    size_t pos = 0;
};

// ---------- Hela matchningen ----------
struct MatchResult
{
    int model = Crunch;
    float gain = 0.5f;
    Bands corrDb {}, refDb {}, ownDb {};
    float refFlat = 0, refDecay = 0, ownFlat = 0, ownDecay = 0;
    bool ok = false;
};

inline std::vector<float> renderThroughAmp (const std::vector<float>& di, float sr, const AmpParams& p)
{
    AmpSim amp; amp.prepare (sr); amp.setParams (p);
    std::vector<float> y (di.size());
    for (size_t s = 0; s < di.size(); s += 1024)
        amp.process (di.data() + s, y.data() + s, (int) std::min<size_t> (1024, di.size() - s));
    return y;
}

// di: din torra gitarr (inspelad med "Lyssna"). progress(0..1) anropas under sökningen.
inline MatchResult match (const std::vector<float>& di, float sr, const Analysis& ref,
                          const AmpParams& current, bool matchGain,
                          const std::function<void (float)>& progress = {})
{
    MatchResult R;
    if (! ref.valid || di.size() < (size_t) (2 * sr)) return R;
    R.refFlat = ref.flatDb; R.refDecay = ref.decayDbs; R.refDb = ref.db;

    AmpParams best = current;
    if (matchGain)
    {
        const int G = 9;
        float bestErr = 1e9f; int done = 0;
        for (int m = 0; m < NumModels; ++m)
            for (int g = 0; g < G; ++g)
            {
                AmpParams c = current; c.model = m; c.gain = (float) g / (float) (G - 1);
                const auto y = renderThroughAmp (di, sr, c);
                const Analysis a = analyse (y.data(), y.size(), sr);
                if (! a.valid) continue;
                // avstånd i "distortion-rymden": främst fuzz (EQ-oberoende), lite sustain
                const float err = std::fabs (a.flatDb - ref.flatDb) + 0.1f * std::fabs (a.decayDbs - ref.decayDbs)
                                + (m != current.model ? 0.1f : 0.0f);
                if (err < bestErr) { bestErr = err; best = c; }
                if (progress) progress (0.9f * (float) ++done / (float) (NumModels * G));
            }
    }
    const auto y = renderThroughAmp (di, sr, best);
    const Analysis own = analyse (y.data(), y.size(), sr);
    if (progress) progress (1.0f);
    if (! own.valid) return R;
    R.model = best.model; R.gain = best.gain;
    R.ownDb = own.db; R.ownFlat = own.flatDb; R.ownDecay = own.decayDbs;
    R.corrDb = correctionCurve (ref.db, own.db);
    R.ok = true;
    return R;
}

} // namespace am
