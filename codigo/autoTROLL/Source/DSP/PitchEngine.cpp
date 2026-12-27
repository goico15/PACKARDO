#include "PitchEngine.h"
using namespace juce;

void PitchEngine::prepare (double sampleRate)
{
    sr = sampleRate;
    ringSize = nextPowerOfTwo ((int) (sr * 0.16)); mask = ringSize - 1;
    for (auto& r : ring) r.assign ((size_t) ringSize, 0.0f);
    filtered.assign ((size_t) ringSize, 0.0f);
    decim = jmax (1, roundToInt (sr / 11025.0));
    tick = roundToInt (sr * 0.003);
    dec.assign (1024, 0.0f); energy.assign (1025, 0.0);
    hpA = std::exp (-MathConstants<double>::twoPi * 45.0 / sr);
    const double k = std::tan (MathConstants<double>::pi * 2500.0 / sr), q = 1.0 / MathConstants<double>::sqrt2;
    const double norm = 1.0 / (1.0 + k / q + k * k);
    b0 = k * k * norm; a1 = 2.0 * (k * k - 1.0) * norm; a2 = (1.0 - k / q + k * k) * norm;
    energyA = 1.0f - std::exp (-1.0f / (float) (sr * 0.005));
    reset();
}

void PitchEngine::reset()
{
    for (auto& r : ring) std::fill (r.begin(), r.end(), 0.0f);
    std::fill (filtered.begin(), filtered.end(), 0.0f);
    n = 0; hpX = hpY = 0; lpState = {}; rawEnergy = filtEnergy = 0;
    voiced = false; voicedTicks = jumpTicks = 0; period = 0; confidence = midiIn = corr = slowMidi = sustain = 0;
    target = candidate = -1; candidateTicks = 0; voiceStart = targetSince = 0; lastVoiced = -1000000;
    vibAmount = p.vibAmount; vibRate = p.vibRate; vibPhase = 0; vibVoice = -1;
    firstMark = 0; lastMark = -1;
    delay = oldDelay = latencyFor (sr, p.highQuality); delayMix = 1;
    place (a, 0, -delay, false); place (b, 1, 1 - delay, false);
    telemetry.voiced = false; telemetry.confidence = 0; telemetry.target = -1; telemetry.level = 0;
}

void PitchEngine::setParams (const EngineParams& next)
{
    p = next; if ((p.mask & 4095) == 0) p.mask = 4095;
    const int d = latencyFor (sr, p.highQuality);
    if (d != delay) { oldDelay = delay; delay = d; delayMix = 0; }
}

//============================================================================== audio
void PitchEngine::place (Grain& g, double centre, double source, bool isVoiced)
{
    g.centre = centre; g.source = source; g.voiced = isVoiced;
    const double off = source - centre, base = std::floor (off + 1.0e-7), frac = jmax (0.0, off - base);
    g.base = (int64) base; g.whole = frac < 1.0e-6;
    if (g.whole) return;
    double sum = 0; std::array<double, taps> h;
    for (int i = 0; i < taps; ++i)
    {
        const double x = (i - (taps / 2 - 1)) - frac, px = MathConstants<double>::pi * x;
        const double w = 0.42 + 0.5 * std::cos (px / (taps / 2)) + 0.08 * std::cos (2.0 * px / (taps / 2));
        h[(size_t) i] = (std::abs (x) < 1.0e-9 ? 1.0 : std::sin (px) / px) * w; sum += h[(size_t) i];
    }
    for (int i = 0; i < taps; ++i) g.h[(size_t) i] = (float) (h[(size_t) i] / sum);
}

float PitchEngine::read (int ch, const Grain& g) const
{
    const auto& r = ring[(size_t) ch]; const int64 at = n + g.base;
    if (g.whole) return r[(size_t) (at & mask)];
    float y = 0;
    for (int i = 0; i < taps; ++i) y += g.h[(size_t) i] * r[(size_t) ((at + i - (taps / 2 - 1)) & mask)];
    return y;
}

void PitchEngine::processSample (const float* in, float* wet, float* dry, int channels)
{
    float mid = 0;
    for (int c = 0; c < channels; ++c)
    {
        const float x = std::isfinite (in[c]) ? jlimit (-16.0f, 16.0f, in[c]) : 0.0f;
        ring[(size_t) c][(size_t) (n & mask)] = x; mid += x;
    }
    if (channels > 1) mid *= 0.5f;

    // Copia filtrada (45 Hz - 2.5 kHz) solo para analizar.
    hpY = hpA * (hpY + mid - hpX); hpX = mid;
    const double lp = b0 * hpY + 2.0 * b0 * lpState[0] + b0 * lpState[1] - a1 * lpState[2] - a2 * lpState[3];
    lpState = { hpY, lpState[0], lp, lpState[2] };
    filtered[(size_t) (n & mask)] = (float) lp;
    rawEnergy += energyA * (mid * mid - rawEnergy); filtEnergy += energyA * ((float) (lp * lp) - filtEnergy);

    if (n % tick == 0) analyse();
    while ((double) n >= b.centre) spawn();

    const double t = ((double) n - a.centre) / (b.centre - a.centre);
    const bool same = a.base == b.base && a.whole && b.whole;
    const float w = same ? 0.0f : 0.5f - 0.5f * (float) std::cos (MathConstants<double>::pi * jlimit (0.0, 1.0, t));
    if (delayMix < 1.0f) delayMix = jmin (1.0f, delayMix + (float) (1.0 / (sr * 0.01)));
    for (int c = 0; c < channels; ++c)
    {
        const float x = read (c, a);
        wet[c] = same ? x : x + w * (read (c, b) - x);
        const auto& r = ring[(size_t) c]; const float d = r[(size_t) ((n - delay) & mask)];
        dry[c] = delayMix >= 1.0f ? d : d * delayMix + (1.0f - delayMix) * r[(size_t) ((n - oldDelay) & mask)];
    }
    ++n;
}

//============================================================================== detector
void PitchEngine::analyse()
{
    const double low = sr / decim;
    const int lagMin = jmax (3, (int) (low / p.fMax) - 1), lagMax = (int) std::ceil (low / p.fMin) + 1, minWin = (int) (low * 0.006);
    auto window = [minWin] (int lag) { return jmax (minWin, lag * 5 / 4); };
    const int total = jmin ((int) dec.size(), lagMax + 1 + window (lagMax + 1));
    for (int i = 0; i < total; ++i)          // dec[0] es lo mas nuevo
    {
        dec[(size_t) i] = filt (n - (int64) i * decim);
        energy[(size_t) i + 1] = energy[(size_t) i] + (double) dec[(size_t) i] * dec[(size_t) i];
    }

    float found = 0, score = 0;
    const bool loud = filtEnergy > 3.0e-6f && filtEnergy > rawEnergy * 0.04f;   // -55 dBFS, y no una "s"
    if (loud)
    {
        std::array<float, 512> s {}; float best = 0;
        for (int l = lagMin - 1; l <= lagMax; ++l)
        {
            const int w = window (l); float c = 0;
            for (int i = 0; i < w; ++i) c += dec[(size_t) i] * dec[(size_t) (i + l)];
            s[(size_t) l] = (float) (2.0 * c / (energy[(size_t) w] + energy[(size_t) (l + w)] - energy[(size_t) l] + 1.0e-9));
        }
        auto isPeak = [&s] (int l) { return s[(size_t) l] > s[(size_t) l - 1] && s[(size_t) l] >= s[(size_t) l + 1]; };
        for (int l = lagMin; l < lagMax; ++l) if (isPeak (l)) best = jmax (best, s[(size_t) l]);
        int pick = 0;
        for (int l = lagMin; l < lagMax && pick == 0; ++l) if (isPeak (l) && s[(size_t) l] >= best * 0.9f) pick = l;   // el primero evita la octava de abajo
        if (voiced && pick > 0 && s[(size_t) pick] < best * 0.97f)     // dudoso: vale la continuidad
        {
            const double prev = period / decim;
            for (int l = jmax (lagMin, (int) (prev * 0.87)); l < jmin (lagMax, (int) (prev * 1.15) + 1); ++l)
                if (isPeak (l) && s[(size_t) l] >= best * 0.92f) { pick = l; break; }
        }
        if (pick > 0 && best > 0.4f) found = refine (pick, score);
    }
    if (found > 0 && (found < sr / p.fMax * 0.97 || found > sr / p.fMin * 1.03)) found = 0;
    confidence = found > 0 ? jlimit (0.0f, 1.0f, score) : 0.0f;

    const bool good = found > 0 && confidence > (voiced ? 0.6f : 0.8f);
    voicedTicks = good ? voicedTicks + 1 : 0;
    if (good && voiced && std::abs (std::log2 (found / period)) > 0.25)     // salto grande: confirmar
    {
        jumpTicks = jumpPeriod > 0 && std::abs (std::log2 (found / jumpPeriod)) < 0.06 ? jumpTicks + 1 : 1;
        jumpPeriod = found;
        if (jumpTicks >= 3) { period = found; jumpTicks = 0; lastMark = firstMark - 1; }
    }
    else if (good) { period = found; jumpTicks = 0; }

    const bool now = good && (voiced || voicedTicks >= 2);
    if (now && ! voiced)
    {
        lastMark = firstMark - 1;
        if ((double) (n - lastVoiced) > sr * 0.05) { voiceStart = n; corr = 0; target = -1; sustain = 0; }
    }
    voiced = now;
    track ((float) (tick / sr));
}

float PitchEngine::refine (int lag, float& score) const
{
    const int c = lag * decim, r = decim + 1, w = jmax ((int) (sr * 0.006), c * 5 / 4);
    std::array<float, 64> s {}; const int count = jmin (63, 2 * r + 1);
    double e0 = 0; for (int i = 0; i < w; ++i) { const double x = filt (n - i); e0 += x * x; }
    int best = 0;
    for (int k = 0; k < count; ++k)
    {
        const int l = c - r + k; double x = 0, e = 1.0e-9;
        for (int i = 0; i < w; ++i) { const float o = filt (n - i - l); x += filt (n - i) * o; e += o * o; }
        s[(size_t) k] = (float) (2.0 * x / (e0 + e));
        if (s[(size_t) k] > s[(size_t) best]) best = k;
    }
    score = s[(size_t) best];
    if (best == 0 || best == count - 1) return (float) (c - r + best);
    const float l = s[(size_t) best - 1], m = s[(size_t) best], h = s[(size_t) best + 1], den = l - 2 * m + h;
    return (float) (c - r + best) + (std::abs (den) > 1.0e-9f ? jlimit (-0.5f, 0.5f, 0.5f * (l - h) / den) : 0.0f);
}

int PitchEngine::nearestNote (float midi) const
{
    int best = -1; float dist = 1000;
    for (int m = (int) std::floor (midi) - 12; m <= (int) midi + 13; ++m)
        if ((p.mask >> (((m % 12) + 12) % 12)) & 1) { const float d = std::abs (midi - (float) m); if (d < dist) { dist = d; best = m; } }
    return best;
}

//============================================================================== nota objetivo, Speed, Humanize
void PitchEngine::track (float dt)
{
    auto towards = [dt] (float& v, float to, float ms) { v += (to - v) * (ms < 0.1f ? 1.0f : 1.0f - std::exp (-dt * 1000.0f / ms)); };
    towards (vibAmount, p.vibAmount * p.vibDepth, 20); towards (vibRate, p.vibRate, 30);

    if (voiced)
    {
        midiIn = 69.0f + 12.0f * std::log2 ((float) (sr / period) / p.a4);
        const int want = nearestNote (midiIn);
        const bool allowed = target >= 0 && ((p.mask >> (target % 12)) & 1);
        if (! allowed) { target = want; targetSince = n; slowMidi = midiIn; candidateTicks = 0; }
        else if (want != target && std::abs (midiIn - (float) want) + 0.15f < std::abs (midiIn - (float) target))   // histeresis
        {
            candidateTicks = want == candidate ? candidateTicks + 1 : 1; candidate = want;
            if (candidateTicks >= 2) { target = want; targetSince = n; candidateTicks = 0; }
        }
        else candidateTicks = 0;

        // Humanize: en notas sostenidas corrige el centro de la nota y deja vivas sus variaciones.
        const bool held = (double) (n - targetSince) > sr * 0.12;
        towards (sustain, held ? 1.0f : 0.0f, held ? 100.0f : 30.0f);
        towards (slowMidi, midiIn, 10.0f + 170.0f * sustain);
        const float heard = midiIn + (slowMidi - midiIn) * p.humanize * sustain;
        towards (corr, ((float) target - heard) * p.strength, p.speedMs);
        lastVoiced = n;
    }
    telemetry.voiced = voiced; telemetry.confidence = confidence; telemetry.level = std::sqrt (rawEnergy);
    telemetry.midiIn = midiIn; telemetry.midiOut = midiIn + corr; telemetry.target = voiced ? target : -1;
}

//============================================================================== marcas de pulso
std::pair<double, double> PitchEngine::pulseOffset (double at) const
{
    const int64 c = (int64) std::llround (at); const int half = (int) (period * 0.5);
    double re = 0, im = 0, e = 1.0e-12;
    for (int i = -half; i <= half; ++i)
    {
        const double x = filt (c + i), q = x * x, ang = MathConstants<double>::twoPi * i / period;
        re += q * std::cos (ang); im += q * std::sin (ang); e += q;
    }
    return { std::atan2 (im, re) / MathConstants<double>::twoPi * period + ((double) c - at), std::sqrt (re * re + im * im) / e };
}

void PitchEngine::startMarks()
{
    const double c = (double) n - period * 0.5 - 2.0;
    double at = c + pulseOffset (c).first; if (at > c) at -= period;
    firstMark = lastMark = 0; markPos[0] = at; markCum[0] = 0;
}

double PitchEngine::markAt (int64 j) const
{
    if (j > lastMark) return markPos[(size_t) (lastMark % markCount)] + (double) (j - lastMark) * period;
    const int64 lo = jmax (firstMark, lastMark - markCount + 1);
    return j < lo ? markPos[(size_t) (lo % markCount)] - (double) (lo - j) * period : markPos[(size_t) (j % markCount)];
}
double PitchEngine::cumAt (int64 j) const { return markCum[(size_t) (jlimit (jmax (firstMark, lastMark - markCount + 1), lastMark, j) % markCount)]; }

void PitchEngine::advanceMarks()
{
    const int range = (int) std::ceil (period * 0.05) + 2, half = (int) (period * 0.5), step = jmax (1, roundToInt (sr / 24000.0));
    for (;;)
    {
        const double last = markPos[(size_t) (lastMark % markCount)];
        if (last + period * 1.5 + range + 3 > (double) n) return;
        const int64 from = (int64) std::llround (last), to = from + (int64) std::llround (period);
        std::array<float, 400> s {}; int best = 0; const int count = jmin (400, 2 * range + 1);
        for (int k = 0; k < count; ++k)
        {
            float x = 0, e = 1.0e-9f;
            for (int i = -half; i <= half; i += step) { const float o = filt (to - range + k + i); x += filt (from + i) * o; e += o * o; }
            s[(size_t) k] = x / std::sqrt (e);
            if (s[(size_t) k] > s[(size_t) best]) best = k;
        }
        double next = last + period;
        if (best > 0 && best < count - 1 && s[(size_t) best] > 0)
        {
            const float l = s[(size_t) best - 1], m = s[(size_t) best], h = s[(size_t) best + 1], den = l - 2 * m + h;
            next = last + (double) (to - from) - range + best + (std::abs (den) > 1.0e-12f ? jlimit (-0.5f, 0.5f, 0.5f * (l - h) / den) : 0.0f);
        }
        // Acerca de a poco la marca al centro del pulso. cum lo recuerda para no tocar el tono.
        const auto [off, focus] = pulseOffset (next);
        const double pull = jlimit (-0.04 * period, 0.04 * period, off * 0.15 * focus), cum = markCum[(size_t) (lastMark % markCount)] + pull;
        ++lastMark;
        markPos[(size_t) (lastMark % markCount)] = next + pull; markCum[(size_t) (lastMark % markCount)] = cum;
    }
}

//============================================================================== siguiente grano
void PitchEngine::spawn()
{
    a = b;
    if (! voiced) { const double c = a.centre + (a.voiced ? jmax (sr * 0.005, period) : sr * 0.003); place (b, c, c - delay, false); return; }

    const bool fresh = lastMark < firstMark;
    if (fresh) startMarks();
    advanceMarks();

    if (! a.voiced)        // empieza la voz: primer pulso, sin mover el retraso
    {
        int64 j = lastMark + (int64) std::ceil ((a.centre + 0.5 * period - delay - markAt (lastMark)) / period);
        while (markAt (j) + delay < a.centre + 0.3 * period) ++j;
        place (b, markAt (j) + delay, markAt (j), true); b.cum = cumAt (j);
        return;
    }

    if (vibVoice != voiceStart) { vibVoice = voiceStart; vibPhase = 0; }
    const double advance = vibRate * period * std::exp2 (-corr / 12.0) / sr, age = (a.centre + period * 0.5 - (double) voiceStart) * 1000.0 / sr - p.vibOnsetMs;
    const double env = age <= 0 ? 0.0 : p.vibRiseMs < 1.0f ? 1.0 : jmin (1.0, age / p.vibRiseMs);
    if (age > 0) vibPhase += advance;                                  // la fase arranca en 0 con cada nota
    if (vibPhase >= 1.0) vibPhase -= std::floor (vibPhase);
    const double cents = jlimit (-750.0, 750.0, corr * 100.0 + vibAmount * env * std::sin (MathConstants<double>::twoPi * (vibPhase - advance * 0.5)));

    const double off = a.source - a.centre;
    if (std::abs (cents) < 0.2 && ! fresh && std::abs (off + delay) <= period * 0.6)   // nada que corregir: no tocar
    {
        const double c = a.centre + period; place (b, c, c + off, true); b.cum = a.cum;
        if (a.whole) { b.base = a.base; b.whole = true; }
        return;
    }
    const double hop = period * std::exp2 (-cents / 1200.0), rough = a.centre + hop;
    int64 best = lastMark; double bestDist = 1.0e12, centre = rough;
    const int64 around = lastMark + (int64) std::llround ((rough - delay - markAt (lastMark)) / period);
    for (int64 j = around - 2; j <= around + 2; ++j)
    {
        const double c = rough + (fresh ? 0.0 : jlimit (-0.4 * period, 0.4 * period, cumAt (j) - a.cum)), o = markAt (j) - c;
        if (o > -(taps / 2 + 1)) continue;
        if (const double d = std::abs (o + delay); d < bestDist) { bestDist = d; best = j; centre = c; }
    }
    if (bestDist > 1.0e11) { place (b, rough, rough - delay, true); b.cum = a.cum; return; }
    place (b, centre, markAt (best), true); b.cum = cumAt (best);
}
