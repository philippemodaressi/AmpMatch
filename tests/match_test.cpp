// Offline-test av tonmatchningen.
// 1) En "hemlig rigg" (amp + EQ) spelar riff A -> det blir referensfilen.
// 2) "Du" spelar ett annat riff B genom pluginets startinställning.
// 3) Matchningen ska hitta tillbaka till ett ljud nära den hemliga riggen.
// Bygg: g++ -O2 -std=c++17 -ISource tests/match_test.cpp -o match_test
#include "DSP/ToneMatch.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <chrono>

using namespace am;

static void writeWav (const std::string& path, const std::vector<float>& x, int sr, float gain = 1.0f)
{
    FILE* f = std::fopen (path.c_str(), "wb"); if (! f) return;
    float pk = 1e-9f; for (float v : x) pk = std::max (pk, std::fabs (v));
    const float g = gain > 0 ? gain : 0.7f / pk;        // gain<=0: normalisera till -3 dBFS
    const uint32_t n = (uint32_t) x.size(), bytes = n * 2;
    auto w32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto w16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); w32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    w32 (16); w16 (1); w16 (1); w32 ((uint32_t) sr); w32 ((uint32_t) sr * 2); w16 (2); w16 (16);
    std::fwrite ("data", 1, 4, f); w32 (bytes);
    for (float v : x) { int16_t s = (int16_t) std::lround (std::clamp (v * g, -1.0f, 1.0f) * 32000.0f); std::fwrite (&s, 2, 1, f); }
    std::fclose (f);
}

struct KS
{
    std::vector<float> buf; int w = 0; float delay = 100, lp = 0, mute = 1; gs::Rng rng;
    KS (float sr, uint32_t seed) { buf.assign ((size_t) (sr / 40), 0); rng.s = seed; }
    void pluck (float f, float sr, float vel)
    {
        delay = sr / f; const int L = (int) delay; float prev = 0;
        for (int i = 0; i < L; ++i) { prev = 0.6f * prev + 0.4f * rng.next(); buf[(size_t) ((w - L + i + (int) buf.size()) % (int) buf.size())] = prev * vel; }
        mute = 1;
    }
    float tick()
    {
        float rp = (float) w - delay; if (rp < 0) rp += (float) buf.size();
        const int i0 = (int) rp; const float fr = rp - (float) i0;
        const float y = buf[(size_t) (i0 % buf.size())] * (1 - fr) + buf[(size_t) ((i0 + 1) % buf.size())] * fr;
        lp = 0.5f * (y + lp); buf[(size_t) w] = lp * 0.997f * mute; w = (w + 1) % (int) buf.size();
        return y;
    }
};

// Riff: lista av (tid, [midinoter]) – ackord = flera strängar
struct Hit { float t; std::vector<int> notes; float dur; };

static std::vector<float> playRiff (const std::vector<Hit>& riff, float sr, float totalSec, uint32_t seed)
{
    std::vector<KS> strings; for (int i = 0; i < 6; ++i) strings.emplace_back (sr, seed + (uint32_t) i * 77u);
    std::vector<float> out ((size_t) (totalSec * sr));
    size_t h = 0; std::vector<float> muteAt (6, 1e9f);
    for (size_t i = 0; i < out.size(); ++i)
    {
        const float t = (float) i / sr;
        while (h < riff.size() && riff[h].t <= t)
        {
            for (size_t s = 0; s < riff[h].notes.size(); ++s)
            { strings[s].pluck (gs::midiToHz ((float) riff[h].notes[s]), sr, 0.9f); muteAt[s] = t + riff[h].dur; }
            ++h;
        }
        float y = 0;
        for (int s = 0; s < 6; ++s) { if (t > muteAt[(size_t) s]) strings[(size_t) s].mute = 0.985f; y += strings[(size_t) s].tick(); }
        out[i] = 0.25f * y + 0.0002f * strings[0].rng.next();
    }
    return out;
}

static float specError (const Bands& a, const Bands& b)
{
    double e = 0; int c = 0;
    for (int k = 0; k < NB; ++k) if (bandHz (k) >= 80 && bandHz (k) <= 8000) { const double d = a[(size_t) k] - b[(size_t) k]; e += d * d; ++c; }
    return (float) std::sqrt (e / c);
}

int main (int argc, char** argv)
{
    const float sr = argc > 2 ? (float) std::atof (argv[2]) : 48000.0f;
    const std::string dir = argc > 1 ? argv[1] : ".";

    // Riff A (referensen): powerchords + lite melodi
    std::vector<Hit> A;
    {
        float t = 0.2f;
        const int roots[] = { 40, 43, 45, 38, 40, 47, 45, 43 };
        for (int r : roots) { for (int k = 0; k < 2; ++k) { A.push_back ({ t, { r, r + 7, r + 12 }, 0.35f }); t += 0.4f; } }
        const int mel[] = { 64, 67, 69, 71, 69, 67, 64, 62, 64 };
        for (int m : mel) { A.push_back ({ t, { m }, 0.3f }); t += 0.3f; }
    }
    // Riff B ("du"): annat material
    std::vector<Hit> B;
    {
        float t = 0.2f;
        const int roots[] = { 45, 45, 48, 50, 45, 43, 41, 40 };
        for (int r : roots) { B.push_back ({ t, { r, r + 7, r + 12 }, 0.6f }); t += 0.7f; B.push_back ({ t, { r }, 0.15f }); t += 0.2f; }
        const int mel[] = { 69, 72, 74, 76, 74, 72, 69 };
        for (int m : mel) { B.push_back ({ t, { m }, 0.35f }); t += 0.35f; }
    }
    const auto diA = playRiff (A, sr, 11.0f, 1234);
    const auto diB = playRiff (B, sr, 11.0f, 98765);

    // hemlig rigg = Lead-amp + extern EQ (annan mikrofon/kabinett)
    AmpParams secret; secret.model = Lead; secret.gain = 0.75f; secret.bass = 3; secret.mid = -2; secret.treble = 2;
    if (argc > 4) { secret.model = std::atoi (argv[3]); secret.gain = (float) std::atof (argv[4]); }
    auto secretEq = [&] (std::vector<float> x)
    {
        gs::Biquad a, b, c; a.peak (1600, 1.0f, 6.0f, sr); b.shelf (220, -5.0f, sr, false); c.shelf (6000, -6.0f, sr, true);
        for (auto& v : x) v = c.process (b.process (a.process (v)));
        return x;
    };
    const auto reference = secretEq (renderThroughAmp (diA, sr, secret));
    const auto secretB   = secretEq (renderThroughAmp (diB, sr, secret));

    AmpParams start;                       // pluginets startläge
    start.model = Crunch; start.gain = 0.3f;
    const auto before = renderThroughAmp (diB, sr, start);

    const Analysis ref = combine ({ analyse (reference.data(), reference.size(), sr) });
    const auto t0 = std::chrono::steady_clock::now();
    const MatchResult m = match (diB, sr, ref, start, true);
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    if (! m.ok) { std::printf ("Matchning misslyckades\n"); return 1; }

    AmpParams after = start; after.model = m.model; after.gain = m.gain;
    auto matched = renderThroughAmp (diB, sr, after);
    FIR fir; fir.setTaps (designMinPhase (m.corrDb, 1.0f, sr));
    fir.process (matched.data(), matched.data(), (int) matched.size());

    const auto aBefore = analyse (before.data(), before.size(), sr);
    const auto aAfter  = analyse (matched.data(), matched.size(), sr);
    const auto aIdeal  = analyse (secretB.data(), secretB.size(), sr);

    std::printf ("Referens: fuzz %.1f dB, avklingning %.1f dB/s\n", m.refFlat, m.refDecay);
    std::printf ("Vald amp: %s gain %.2f (fuzz %.1f, avklingning %.1f)   [hemlig rigg: %s %.2f]\n",
                 modelName (m.model), m.gain, m.ownFlat, m.ownDecay, modelName (secret.model), secret.gain);
    std::printf ("Spektrumfel mot referensen (RMS dB, 80 Hz-8 kHz):\n");
    std::printf ("  före matchning:     %.2f dB\n", specError (aBefore.db, ref.db));
    std::printf ("  efter matchning:    %.2f dB\n", specError (aAfter.db, ref.db));
    std::printf ("  hemliga riggen (B): %.2f dB  (bästa möjliga med annat riff)\n", specError (aIdeal.db, ref.db));
    std::printf ("Matchningen tog %.1f s\n", secs);

    // prestanda i realtid
    {
        AmpSim amp; amp.prepare (sr); amp.setParams (after);
        std::vector<float> y (diB.size());
        const auto t1 = std::chrono::steady_clock::now();
        amp.process (diB.data(), y.data(), (int) y.size());
        fir.process (y.data(), y.data(), (int) y.size());
        const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t1).count();
        std::printf ("CPU: %.1f %% av en kärna\n", 100.0 * s / (diB.size() / sr));
    }

    writeWav (dir + "/1_referens.wav", reference, (int) sr, -1);
    writeWav (dir + "/2_du_fore_matchning.wav", before, (int) sr, -1);
    writeWav (dir + "/3_du_efter_matchning.wav", matched, (int) sr, -1);
    writeWav (dir + "/4_ditt_riff_genom_hemliga_riggen.wav", secretB, (int) sr, -1);
    writeWav (dir + "/0_ren_gitarr_DI.wav", diB, (int) sr, -1);

    // kurvor till plott
    FILE* f = std::fopen ((dir + "/curves.csv").c_str(), "w");
    for (int k = 0; k < NB; ++k)
        std::fprintf (f, "%.1f,%.2f,%.2f,%.2f,%.2f\n", bandHz (k), ref.db[(size_t) k], aBefore.db[(size_t) k], aAfter.db[(size_t) k], m.corrDb[(size_t) k]);
    std::fclose (f);
    return specError (aAfter.db, ref.db) < specError (aBefore.db, ref.db) ? 0 : 1;
}
