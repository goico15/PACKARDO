#include "Analyzer.h"
#include <algorithm>
#include <cmath>
using namespace juce;

namespace
{
    constexpr double pi = MathConstants<double>::pi;
    // Perfiles de Albrecht y Shanahan (2013): cuanto aparece cada grado en musica mayor y menor.
    constexpr float majorProfile[] { 0.238f, 0.006f, 0.111f, 0.006f, 0.137f, 0.094f, 0.016f, 0.214f, 0.009f, 0.080f, 0.008f, 0.081f };
    constexpr float minorProfile[] { 0.220f, 0.006f, 0.104f, 0.123f, 0.019f, 0.103f, 0.012f, 0.214f, 0.062f, 0.022f, 0.061f, 0.052f };
    constexpr float majorTriad[] { 1, 0, 0, 0, 0.8f, 0, 0, 0.9f, 0, 0, 0, 0 }, minorTriad[] { 1, 0, 0, 0.8f, 0, 0, 0, 0.9f, 0, 0, 0, 0 };

    using Vec = std::array<float, 12>;
    // Cada nota suena con su quinta (3er armonico) y su tercera mayor (5to armonico).
    Vec makeTemplate (const float* p, int root)
    {
        Vec v {}; for (int n = 0; n < 12; ++n) { v[(size_t) ((n + root) % 12)] += p[n]; v[(size_t) ((n + root + 7) % 12)] += 0.22f * p[n]; v[(size_t) ((n + root + 4) % 12)] += 0.08f * p[n]; }
        return v;
    }
    std::array<Vec, 24> makeTemplates (const float* maj, const float* min) { std::array<Vec, 24> t; for (int i = 0; i < 12; ++i) { t[(size_t) i] = makeTemplate (maj, i); t[(size_t) i + 12] = makeTemplate (min, i); } return t; }
    float correlation (const Vec& a, const Vec& b)
    {
        float ma = 0, mb = 0, ab = 0, aa = 0, bb = 0; for (size_t i = 0; i < 12; ++i) { ma += a[i] / 12; mb += b[i] / 12; }
        for (size_t i = 0; i < 12; ++i) { ab += (a[i] - ma) * (b[i] - mb); aa += (a[i] - ma) * (a[i] - ma); bb += (b[i] - mb) * (b[i] - mb); }
        return aa > 0 && bb > 0 ? ab / std::sqrt (aa * bb) : 0.0f;
    }
    int orderOf (int n) { int o = 0; while ((1 << o) < n) ++o; return o; }
    std::vector<float> hann (int n) { std::vector<float> w ((size_t) n); for (int i = 0; i < n; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * pi * i / n)); return w; }
}

Analyzer::Analyzer (double sampleRate, double capacitySeconds, bool wholeFile)
    : sr (sampleRate), file (wholeFile), hop (roundToInt (sr * 0.01)), envSize (sr > 60000 ? (sr > 120000 ? 4096 : 2048) : 1024), envCap ((int) (capacitySeconds * 100) + 400),
      decim (jmax (1, (int) (sr / 11000))), lowRate (sr / decim), lowCap ((int) (capacitySeconds * lowRate / lowHop) + 8), envFft (orderOf (envSize)), lowFft (orderOf (lowSize)),
      envWin (hann (envSize)), lowWin (hann (lowSize))
{
    const double top = jmin (16000.0, sr * 0.45);       // 36 bandas logaritmicas
    for (int i = 0; i <= 36; ++i) { const int b = jmax (1, roundToInt (30.0 * std::pow (top / 30.0, i / 36.0) * envSize / sr)); if (bands.empty() || b > bands.back()) bands.push_back (b); }
    for (size_t i = 0; i + 1 < bands.size(); ++i) { const double f = bands[i] * sr / envSize; if (f < 180) ++lowBands; else if (f < 2500) ++midBands; }
    now.assign (bands.size() - 1, 0); prev1 = prev2 = now;

    const int taps = 8 * decim + 1; double sum = 0; fir.resize ((size_t) taps);
    for (int i = 0; i < taps; ++i)
    {
        const double x = (i - taps / 2) * 0.45 * 2.0 / decim, s = std::abs (x) < 1e-9 ? 1.0 : std::sin (pi * x) / (pi * x), w = 0.42 - 0.5 * std::cos (2 * pi * (i + 1) / (taps + 1)) + 0.08 * std::cos (4 * pi * (i + 1) / (taps + 1));
        fir[(size_t) i] = (float) (s * w); sum += s * w;
    }
    for (auto& v : fir) v = (float) (v / sum);

    envRing.resize ((size_t) envSize); lowRing.resize ((size_t) lowSize); decRing.resize (fir.size());
    fftIn.resize ((size_t) jmax (envSize, lowSize)); fftOut.resize (fftIn.size());
    env.resize ((size_t) envCap); wMin.resize ((size_t) envCap); wMax.resize ((size_t) envCap);
    fine.resize ((size_t) (lowCap * fineBins)); fineWeight.resize ((size_t) lowCap); acf.resize (maxLag + 2);
    chords.reserve (1024); onsetDelay = hop * 1.0;
    clear();
}

void Analyzer::newSegment()
{
    const bool had = res.keyLevel != Level::unknown || res.tempoLevel != Level::unknown;
    std::fill (envRing.begin(), envRing.end(), C()); std::fill (lowRing.begin(), lowRing.end(), C()); std::fill (decRing.begin(), decRing.end(), C());
    envPos = lowPos = decPos = hopCount = decCount = lowCount = 0; envCount = lowCountTotal = 0; primed = 0; quiet = 0; gated = false;
    std::fill (prev1.begin(), prev1.end(), -80.0f); prev2 = prev1; curMin = curMax = 0; curPower = 0;
    chords.clear(); chordNow = chordNext = -1; chordRepeat = 0; keyPending = -1; keyVotes = keyMiss = tempoVotes = tempoMiss = 0; tempoPending = 0; tuning = 0;
    res.stale = had; res.seconds = 0; res.viewFrames = 0; res.numOnsets = 0; res.viewStart = 0; res.chord = -1; res.numChords = 0; res.meter = 0;
}
void Analyzer::clear() { res = {}; newSegment(); res = {}; }

void Analyzer::push (const float* l, const float* r, int n, const AnalyzerSettings& s)
{
    set = s;
    for (int i = 0; i < n; ++i)
    {
        const float a = std::isfinite (l[i]) ? jlimit (-8.0f, 8.0f, l[i]) : 0.0f, b = r == nullptr ? a : std::isfinite (r[i]) ? jlimit (-8.0f, 8.0f, r[i]) : 0.0f;
        const C x (a, b);       // L y R van como parte real e imaginaria: se suman energias, asi la contrafase no se cancela
        curMin = jmin (curMin, a, b); curMax = jmax (curMax, a, b); curPower += 0.5 * (a * a + b * b);
        envRing[(size_t) envPos] = x; if (++envPos == envSize) envPos = 0;
        decRing[(size_t) decPos] = x; if (++decPos == (int) decRing.size()) decPos = 0;
        if (++decCount == decim)
        {
            decCount = 0; C y; int k = decPos; for (float c : fir) { y += decRing[(size_t) k] * c; if (++k == (int) decRing.size()) k = 0; }
            lowRing[(size_t) lowPos] = y; if (++lowPos == lowSize) lowPos = 0;
            if (++lowCount == lowHop) { lowCount = 0; chromaFrame(); }
        }
        if (++hopCount == hop) { hopCount = 0; envelopeFrame(); }
    }
}

//============================================================================== cuadro de 10 ms
void Analyzer::envelopeFrame()
{
    const double power = curPower / hop; const float lo = curMin, hi = curMax; curPower = 0; curMin = curMax = 0;
    if (! file)
    {
        quiet = power < 1.0e-6 ? quiet + 1 : 0;                     // -60 dBFS
        if (quiet == 0 && gated) { newSegment(); }                  // vuelve la senal: tramo nuevo
        if (quiet > 250) { gated = true; res.active = false; return; }
        if (quiet > 0 && envCount == 0) { lowCountTotal = 0; res.active = false; return; }
    }
    res.active = true;
    int p = envPos; for (int i = 0; i < envSize; ++i) { fftIn[(size_t) i] = envRing[(size_t) p] * envWin[(size_t) i]; if (++p == envSize) p = 0; }
    envFft.perform (fftIn.data(), fftOut.data(), false);
    const float norm = 8.0f / ((float) envSize * (float) envSize); std::array<float, 3> group {};
    for (size_t b = 0; b + 1 < bands.size(); ++b)
    {
        float e = 0; for (int k = bands[b]; k < bands[b + 1]; ++k) e += std::norm (fftOut[(size_t) k]) + std::norm (fftOut[(size_t) (envSize - k)]);
        now[b] = 10.0f * std::log10 (e * norm + 1.0e-8f);
        const float rise = primed >= 2 ? jlimit (0.0f, 30.0f, now[b] - prev2[b]) : 0.0f; const int g = (int) b < lowBands ? 0 : (int) b < lowBands + midBands ? 1 : 2;
        group[(size_t) g] += rise / (float) jmax (1, g == 0 ? lowBands : g == 1 ? midBands : (int) bands.size() - 1 - lowBands - midBands);
    }
    std::swap (prev2, prev1); std::swap (prev1, now); ++primed;
    const auto at = (size_t) (envCount % envCap); env[at] = group; wMin[at] = lo; wMax[at] = hi; ++envCount;
    res.seconds = (double) envCount * hop / sr;
    if (! file) { if (envCount % 50 == 0) evaluate (set); if (envCount % 5 == 0) updateView(); }
}

//============================================================================== cuadro de tonos (unos 93 ms, ventana de 370 ms)
void Analyzer::chromaFrame()
{
    if (gated) return;
    int p = lowPos; for (int i = 0; i < lowSize; ++i) { fftIn[(size_t) i] = lowRing[(size_t) p] * lowWin[(size_t) i]; if (++p == lowSize) p = 0; }
    lowFft.perform (fftIn.data(), fftOut.data(), false);
    const int first = (int) (50 * lowSize / lowRate), last = jmin (lowSize / 2 - 20, (int) (2100 * lowSize / lowRate)); static thread_local std::vector<float> mag; mag.resize ((size_t) last + 20);
    const float norm = 8.0f / ((float) lowSize * (float) lowSize); float top = 0, total = 0;
    for (int k = 0; k < last + 20; ++k) mag[(size_t) k] = std::sqrt ((std::norm (fftOut[(size_t) k]) + std::norm (fftOut[(size_t) ((lowSize - k) % lowSize)])) * norm);
    for (int k = first; k < last; ++k) { top = jmax (top, mag[(size_t) k]); total += mag[(size_t) k] * mag[(size_t) k]; }

    const auto slot = (size_t) (lowCountTotal % lowCap); float* out = fine.data() + slot * fineBins; std::fill (out, out + fineBins, 0.0f); float weight = 0;
    if (top > 3.0e-4f)
    {
        float sum = 0, tonal = 0;
        for (int k = first; k < last; ++k)
        {
            const float m = mag[(size_t) k], a = mag[(size_t) k - 1], c = mag[(size_t) k + 1];
            if (m < top * 0.012f || m <= a || m < c) continue;
            float around = 0; const int from = jmax (1, k - 14); for (int j = from; j <= k + 14; ++j) around += mag[(size_t) j]; around /= (float) (k + 15 - from);
            if (m < around * 2.4f) continue;                          // solo picos claros: el ruido y los golpes quedan afuera
            const float la = std::log (a + 1e-9f), lm = std::log (m + 1e-9f), lc = std::log (c + 1e-9f), d = 0.5f * (la - lc) / (la - 2 * lm + lc);
            const double f = (k + d) * lowRate / lowSize; if (f < 52) continue;
            double pc = std::fmod (69.0 + 12.0 * std::log2 (f / 440.0), 12.0); if (pc < 0) pc += 12.0;
            const float w = std::sqrt (m) * (f > 1000 ? (float) (1000.0 / f) : 1.0f);
            out[jmin (fineBins - 1, (int) (pc * 10.0))] += w; sum += w;
            for (int j = k - 2; j <= k + 2; ++j) tonal += mag[(size_t) j] * mag[(size_t) j];
        }
        if (sum > 0) { weight = jlimit (0.0f, 1.0f, tonal / total); weight *= weight; for (int i = 0; i < fineBins; ++i) out[i] *= weight / sum; }
    }
    fineWeight[slot] = weight; ++lowCountTotal;

    // Acorde: ultimos 5 cuadros contra 24 triadas.
    static const auto triads = makeTemplates (majorTriad, minorTriad);
    std::array<float, fineBins> recent {}; float w = 0; const int n = (int) jmin ((int64) 5, lowCountTotal);
    for (int i = 1; i <= n; ++i) { const auto s = (size_t) ((lowCountTotal - i) % lowCap); w += fineWeight[s] / 5.0f; for (int j = 0; j < fineBins; ++j) recent[(size_t) j] += fine[s * fineBins + (size_t) j]; }
    int best = -1; const auto c = fold (recent.data(), tuning); float score = 0;
    if (w > 0.25f) for (int i = 0; i < 24; ++i) if (const float r = correlation (c, triads[(size_t) i]); r > score) { score = r; best = i; }
    if (score < 0.72f) best = -1;
    if (best == chordNow) { chordRepeat = 0; chordNext = best; }
    else
    {
        if (best != chordNext) { chordNext = best; chordRepeat = 0; }
        if (++chordRepeat >= (best < 0 ? 5 : 3))
        {
            const double t = jmax (0.0, ((double) lowCountTotal - 5.0) * lowHop / lowRate); chordNow = best; chordRepeat = 0;
            if (! file && chords.size() >= 512) chords.erase (chords.begin(), chords.begin() + 256);
            chords.push_back ({ best, t });
        }
    }
    res.chord = chordNow;
}

//============================================================================== tonalidad
double Analyzer::foldTuning (const float* f, float& conc) const
{
    const double ref = 12.0 * std::log2 (set.a4 / 440.0); std::complex<double> z; double sum = 0;
    for (int i = 0; i < fineBins; ++i) { z += (double) f[i] * std::polar (1.0, 2 * pi * ((i + 0.5) / 10.0 - ref)); sum += f[i]; }
    conc = sum > 0 ? (float) (std::abs (z) / sum) : 0.0f; return std::arg (z) / (2 * pi);
}
std::array<float, 12> Analyzer::fold (const float* f, double tune) const
{
    const double shift = 12.0 * std::log2 (set.a4 / 440.0) + tune; std::array<float, 12> c {};
    for (int i = 0; i < fineBins; ++i) if (f[i] > 0) { const double q = (i + 0.5) / 10.0 - shift, n = std::round (q), w = std::cos (pi * (q - n)); c[(size_t) (((int) n % 12 + 12) % 12)] += f[i] * (float) (w * w); }
    return c;
}

void Analyzer::evalKey()
{
    static const auto templates = makeTemplates (majorProfile, minorProfile);
    const int n = (int) jmin (lowCountTotal, (int64) lowCap, file ? lowCountTotal : (int64) (set.history * lowRate / lowHop));
    std::array<float, fineBins> sum {}; float weight = 0;
    for (int i = 1; i <= n; ++i) { const auto s = (size_t) ((lowCountTotal - i) % lowCap); weight += fineWeight[s]; for (int j = 0; j < fineBins; ++j) sum[(size_t) j] += fine[s * fineBins + (size_t) j]; }
    const double tonal = weight * lowHop / lowRate; float conc = 0; const double t = foldTuning (sum.data(), conc);
    const bool tuned = conc > 0.45f && tonal > 1.0; tuning = tuned ? t : 0.0;

    auto c = fold (sum.data(), tuning); const float top = *std::max_element (c.begin(), c.end()); float mean = 0, var = 0;
    for (float v : c) mean += v / 12; for (float v : c) var += (v - mean) * (v - mean) / 12;
    const float contrast = mean > 0 ? std::sqrt (var) / mean : 0; int classes = 0; for (float v : c) if (v > top * 0.2f) ++classes;
    std::array<KeyCand, 24> all; for (int i = 0; i < 24; ++i) all[(size_t) i] = { i, correlation (c, templates[(size_t) i]) };
    std::stable_sort (all.begin(), all.end(), [] (const KeyCand& a, const KeyCand& b) { return a.score > b.score; });

    // Sin notas suficientes, o con todo parejo (ruido), no se opina.
    const float ease = set.sensitivity * 0.01f, margin = all[0].score - all[1].score;
    const bool known = tonal >= 3.0 - 1.5 * ease && classes >= 3 && contrast > 0.36f - 0.1f * ease && all[0].score > 0.6f - 0.15f * ease;
    Level level = Level::unknown;
    if (known) level = all[0].score >= 0.8f && margin >= 0.08f && tonal >= 4 && classes >= 5 ? Level::high : all[0].score >= 0.68f && margin >= 0.035f && classes >= 5 ? Level::medium : Level::low;

    auto publish = [&] { std::copy (all.begin(), all.begin() + 3, res.keys.begin()); res.keyLevel = level; };
    const bool hadOld = res.keyLevel != Level::unknown;
    if (file) publish();
    else if (known)
    {
        keyMiss = 0;
        if (hadOld && ! res.stale && all[0].key == res.keys[0].key) { publish(); keyVotes = 0; keyPending = -1; }
        else
        {
            if (all[0].key != keyPending) { keyPending = all[0].key; keyVotes = 0; }
            if (++keyVotes >= (hadOld && ! res.stale ? 5 : 2)) { publish(); keyVotes = 0; keyPending = -1; res.stale = false; }
        }
    }
    else { keyVotes = 0; if (++keyMiss >= 12) res.keyLevel = Level::unknown; }
    for (size_t i = 0; i < 12; ++i) res.chroma[i] = top > 0 && tonal > 0.3 ? c[i] / top : 0.0f;
    res.tuningKnown = tuned; res.tuningCents = (float) (t * 100.0);
}

//============================================================================== ritmo
std::vector<float> Analyzer::novelty (int from, int to) const
{
    const int n = to - from; std::vector<float> e ((size_t) jmax (0, n)), o (e.size()); std::vector<double> acc (e.size() + 1);
    for (int i = 0; i < n; ++i) { const auto& g = env[(size_t) ((from + i) % envCap)]; e[(size_t) i] = 0.4f * g[0] + 0.35f * g[1] + 0.25f * g[2]; acc[(size_t) i + 1] = acc[(size_t) i] + e[(size_t) i]; }
    for (int i = 0; i < n; ++i) { const int a = jmax (0, i - 40), b = jmin (n, i + 41); o[(size_t) i] = jlimit (0.0f, 20.0f, e[(size_t) i] - (float) ((acc[(size_t) b] - acc[(size_t) a]) / (b - a))); }
    return o;
}
std::vector<int> Analyzer::peaks (const std::vector<float>& e, int from, int to, float threshold) const
{
    std::vector<int> r; const int n = (int) e.size();
    for (int i = jmax (from, 1); i < jmin (to, n - 1); ++i)
    {
        if (e[(size_t) i] < threshold) continue; bool top = true;
        for (int j = jmax (0, i - 3); j <= jmin (n - 1, i + 3) && top; ++j) top = j == i || e[(size_t) j] < e[(size_t) i] || (j > i && e[(size_t) j] <= e[(size_t) i]);
        if (top && (r.empty() || i - r.back() >= 5)) r.push_back (i);
    }
    return r;
}
float Analyzer::acfAt (double lag) const { const int i = (int) lag; if (i < 0 || i >= maxLag) return 0; const float f = (float) (lag - i); return acf[(size_t) i] * (1 - f) + acf[(size_t) i + 1] * f; }
double Analyzer::comb (double lag) const
{
    double s = 0; int n = 0; for (int k = 1; k <= 4 && k * lag < maxLag; ++k) { s += acfAt (k * lag); ++n; } return n > 0 ? s / n : 0.0;
}
double Analyzer::refine (double lag) const       // todos los multiplos hasta 8 s afinan el periodo
{
    double best = lag, bestScore = -1e9;
    for (double w : { 0.02, 0.0015 })
    {
        const double mid = best; bestScore = -1e9;
        for (int i = -40; i <= 40; ++i)
        {
            const double t = mid * (1.0 + w * i / 40.0); double s = 0, d = 0; for (int k = 1; k * t < maxLag; ++k) { s += k * acfAt (k * t); d += k; }
            if (d > 0 && s / d > bestScore) { bestScore = s / d; best = t; }
        }
    }
    return best;
}

void Analyzer::evalTempo()
{
    const int total = (int) jmin (envCount, (int64) envCap), window = file ? total : jmin (total, (int) (set.history * 100)), end = (int) envCount, from = end - window;
    const float ease = set.sensitivity * 0.01f; std::vector<TempoCand> found; bool known = false; double period = 0;
    std::vector<float> o; std::vector<int> hits;
    if (window >= 400)
    {
        o = novelty (from, end); hits = peaks (o, 0, window, onsetThreshold());
        std::vector<float> x (o.size()); double mean = 0;
        auto at = [&] (int i) { return o[(size_t) jlimit (0, window - 1, i)]; };
        for (int i = 0; i < window; ++i) { x[(size_t) i] = 0.4f * at (i) + 0.24f * (at (i - 1) + at (i + 1)) + 0.06f * (at (i - 2) + at (i + 2)); mean += x[(size_t) i]; }
        mean /= window; for (auto& v : x) v -= (float) mean;
        double zero = 0; for (float v : x) zero += v * v; std::fill (acf.begin(), acf.end(), 0.0f);
        if (zero > 0 && hits.size() >= 4)
        {
            for (int lag = 0; lag <= jmin (maxLag, (int) (window * 0.7)); ++lag) { float s = 0; for (int i = lag; i < window; ++i) s += x[(size_t) i] * x[(size_t) (i - lag)]; acf[(size_t) lag] = (float) (s / (window - lag) / (zero / window)); }
            const double rate = sr / hop, lo = jmin (set.minBpm, set.maxBpm), hi = jmax (set.minBpm, set.maxBpm), centre = jmin (125.0, 1.33 * std::sqrt (lo * hi));
            std::vector<std::pair<double, double>> curve;
            for (double b = lo; b <= hi * 1.0001; b *= 1.004)
            {
                const double lag = 60.0 * rate / b, c = comb (lag), oct = std::log2 (b / centre); double s = c * std::exp (-0.5 * oct * oct);
                // Si solo suena uno de cada dos o tres pulsos, el pulso es mas lento.
                const double later = jmax (acfAt (2 * lag), acfAt (3 * lag)); if (later > 0) s *= 0.4 + 0.6 * jlimit (0.0, 1.0, 2.0 * acfAt (lag) / later);
                // Si a la mitad del pulso suena igual de fuerte, el pulso es el rapido.
                if (b * 2 <= hi && c > 0) s *= 1.0 - 0.5 * jlimit (0.0, 1.0, (comb (lag * 0.5) / c - 0.92) / 0.06);
                curve.push_back ({ b, s });
            }
            std::vector<std::pair<double, double>> tops;
            for (size_t i = 0; i < curve.size(); ++i) if (curve[i].second > 0.05 && (i == 0 || curve[i].second > curve[i - 1].second) && (i + 1 == curve.size() || curve[i].second >= curve[i + 1].second)) tops.push_back (curve[i]);
            std::sort (tops.begin(), tops.end(), [] (auto& a, auto& b) { return a.second > b.second; });
            if (! tops.empty())
            {
                double bpm = 60.0 * rate / refine (60.0 * rate / tops[0].first);
                if (set.tempoPref == 1 && bpm * 0.5 >= lo) bpm *= 0.5; else if (set.tempoPref == 2 && bpm * 2 <= hi) bpm *= 2;
                auto score = [&] (double b) { return (float) jlimit (0.0, 1.0, comb (60.0 * rate / b)); };
                found.push_back ({ bpm, score (bpm) });
                for (double b : { bpm * 0.5, bpm * 2 }) if (b >= lo && b <= hi) found.push_back ({ b, score (b) });
                for (size_t i = 1; i < tops.size() && found.size() < 4; ++i)
                {
                    bool rel = false; for (const auto& f : found) rel = rel || std::abs (tops[i].first / f.bpm - 1) < 0.04;
                    if (! rel) { const double b = 60.0 * rate / refine (60.0 * rate / tops[i].first); if (score (b) > 0.5f * found[0].score) found.push_back ({ b, score (b) }); break; }
                }
                known = found[0].score > 0.32f - 0.16f * ease; period = 60.0 * rate / bpm;
            }
        }
    }

    auto publish = [&]
    {
        res.numTempos = (int) found.size(); for (size_t i = 0; i < 4; ++i) res.tempos[i] = i < found.size() ? found[i] : TempoCand {};
        res.tempoLevel = ! known ? Level::unknown : found[0].score >= 0.55f ? Level::high : found[0].score >= 0.35f ? Level::medium : Level::low;
        res.halfDouble = false; for (size_t i = 1; i < found.size(); ++i) { const double r = found[i].bpm / found[0].bpm; if ((std::abs (r - 0.5) < 0.01 || std::abs (r - 2) < 0.02) && found[i].score > 0.8f * found[0].score) res.halfDouble = true; }
    };
    const bool hadOld = res.tempoLevel != Level::unknown; bool shown = false;
    if (file) { publish(); shown = known; }
    else if (known)
    {
        tempoMiss = 0; const double b = found[0].bpm;
        if (hadOld && ! res.stale && std::abs (b / res.tempos[0].bpm - 1) < 0.03) { publish(); tempoVotes = 0; tempoPending = 0; shown = true; }
        else
        {
            if (tempoPending <= 0 || std::abs (b / tempoPending - 1) > 0.03) tempoVotes = 0;
            tempoPending = b; if (++tempoVotes >= (hadOld && ! res.stale ? 5 : 2)) { publish(); tempoVotes = 0; tempoPending = 0; res.stale = false; shown = true; }
        }
    }
    else { tempoVotes = 0; if (++tempoMiss >= 12) res.tempoLevel = Level::unknown; }
    if (! shown) { if (! known) res.meter = 0; return; }

    // Fase: donde caen los pulsos. En archivo, alrededor del tramo que se muestra.
    const int viewEnd = file ? jmin (window, window / 2 + Analysis::viewSize / 2) : window, a = jmax (0, viewEnd - 1200); double bestPhase = 0, bestSum = -1;
    for (double ph = 0; ph < period; ph += 0.25)
    {
        double s = 0; for (double q = viewEnd - 3 - ph; q >= a + 1; q -= period) { const int i = (int) q; const float f = (float) (q - i); s += o[(size_t) i] * (1 - f) + o[(size_t) jmin (window - 1, i + 1)] * f; }
        s /= std::floor ((viewEnd - 4 - ph - a) / period) + 1; if (s > bestSum) { bestSum = s; bestPhase = viewEnd - 3 - ph; }
    }
    res.beatPhase = frameTime (from + bestPhase); evalMeter (period, from + bestPhase, from, end);
}

void Analyzer::evalMeter (double period, double phase, int from, int to)
{
    // Cada pulso se describe con 12 numeros (3 bandas en 4 momentos). Si los pulsos se repiten cada 4 o cada 3, eso es el compas.
    res.meter = 0; std::vector<std::array<float, 12>> v; double q = phase; while (q - period > from + 3) q -= period; if (file && (to - from) > 30000) to = from + 30000;
    for (; q + period < to - 3; q += period)
    {
        std::array<float, 12> f {}; for (int s = 0; s < 4; ++s) { const int c = roundToInt (q + period * s / 4); for (int j = c - 2; j <= c + 2; ++j) for (size_t b = 0; b < 3; ++b) f[(size_t) s * 3 + b] = jmax (f[(size_t) s * 3 + b], env[(size_t) (((j % envCap) + envCap) % envCap)][b]); }
        v.push_back (f);
    }
    if (v.size() < 12) return;
    std::array<float, 12> mean {}; for (auto& f : v) for (size_t i = 0; i < 12; ++i) mean[i] += f[i] / (float) v.size();
    float power = 0, level = 0; for (auto& f : v) for (size_t i = 0; i < 12; ++i) { f[i] -= mean[i]; power += f[i] * f[i] / (float) v.size(); } for (float m : mean) level += m * m;
    if (power < 0.02f * level || power < 1.0f) return;              // todos los pulsos iguales: no hay acentos que contar
    auto sim = [&] (size_t lag) { float s = 0; for (size_t i = lag; i < v.size(); ++i) for (size_t k = 0; k < 12; ++k) s += v[i][k] * v[i - lag][k]; return s / (float) (v.size() - lag) / power; };
    const float s3 = sim (3), s4 = sim (4); const float need = 0.65f - 0.2f * set.sensitivity * 0.01f;
    if (s4 > need && s4 > s3 + 0.25f) res.meter = 4; else if (s3 > need && s3 > s4 + 0.25f) res.meter = 3;
}

//============================================================================== resultado
void Analyzer::evaluate (const AnalyzerSettings& s) { set = s; evalKey(); evalTempo(); if (file) updateView(); }

void Analyzer::updateView()
{
    const int total = (int) jmin (envCount, (int64) envCap), end = file ? jmin (total, total / 2 + Analysis::viewSize / 2) : (int) envCount, n = jmin (total, end, (int) Analysis::viewSize), from = end - n;
    res.viewFrames = n; res.frameSeconds = hop / sr; res.viewStart = from * res.frameSeconds;
    for (int i = 0; i < n; ++i) { const auto a = (size_t) ((from + i) % envCap); res.waveMin[(size_t) i] = wMin[a]; res.waveMax[(size_t) i] = wMax[a]; }
    const auto o = novelty (from, end); res.numOnsets = 0;
    for (int i : peaks (o, 0, n - 3, onsetThreshold())) if (res.numOnsets < (int) res.onsets.size()) res.onsets[(size_t) res.numOnsets++] = frameTime (from + i);
    res.numChords = 0; const double viewEnd = end * res.frameSeconds;
    for (size_t i = chords.size(); i-- > 0 && res.numChords < 8;) if (chords[i].chord >= 0 && (! file || chords[i].time <= viewEnd)) res.chords[(size_t) res.numChords++] = chords[i];     // primero el ultimo
    if (file) { res.chord = -1; for (const auto& c : chords) if (c.time <= viewEnd) res.chord = c.chord; }
}
