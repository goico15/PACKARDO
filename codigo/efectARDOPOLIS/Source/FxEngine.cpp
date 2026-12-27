#include "FxEngine.h"
using namespace juce;

static float onePole (float hz, double sr) { return 1.0f - std::exp (-MathConstants<float>::twoPi * jmin (hz, (float) sr * 0.49f) / (float) sr); }

//============================================================================== VoiceShifter
void VoiceShifter::prepare (double sampleRate)
{
    sr = sampleRate;
    reach = std::ceil (sr / 70.0 / 0.5) + 4.0;       // medio grano mas largo posible
    ola.setSize (3, ring); ola.clear(); expected = -1;
}

void VoiceShifter::begin (int64 pos)
{
    ola.clear(); done = pos; voiced = false;
    nextOut = source = (double) pos - reach;
}

float VoiceShifter::detect (const Capture& cap, double ratio, double centre)
{
    const int d = jmax (1, roundToInt (sr / 12000.0));
    const double low = sr / d;
    const int lagMin = (int) (low / 500.0), lagMax = jmin (200, (int) (low / 70.0)), win = lagMax * 2, total = win + lagMax + 1;
    const double start = std::floor (centre) - total * d * 0.5;
    for (int i = 0; i < total; ++i)
    {
        float x = 0;
        for (int k = 0; k < d; ++k) { const double at = (start + i * d + k) * ratio; x += cap.read (0, at) + cap.read (1, at); }
        dec[(size_t) i] = x;
    }
    float e0 = 0, el = 0;
    for (int i = 0; i < win; ++i) { e0 += dec[(size_t) i] * dec[(size_t) i]; el += dec[(size_t) (i + lagMin)] * dec[(size_t) (i + lagMin)]; }
    if (e0 < 1.0e-4f) return 0;
    std::array<float, 202> score {};
    float best = 0;
    for (int l = lagMin; l <= lagMax; ++l)
    {
        float c = 0;
        const float* a = dec.data(); const float* b = a + l;
        for (int i = 0; i < win; ++i) c += a[i] * b[i];
        score[(size_t) l] = c / std::sqrt (e0 * el + 1.0e-9f);
        best = jmax (best, score[(size_t) l]);
        el += b[win] * b[win] * (l < lagMax ? 1.0f : 0.0f) - b[0] * b[0];
    }
    if (best < 0.55f) return 0;
    for (int l = lagMin + 1; l < lagMax; ++l)          // el primer pico casi maximo evita saltos de octava
    {
        const float a = score[(size_t) l - 1], b = score[(size_t) l], c = score[(size_t) l + 1];
        if (b >= best * 0.9f && b >= a && b >= c)
        {
            const float den = a - 2 * b + c, off = std::abs (den) > 1.0e-9f ? jlimit (-0.5f, 0.5f, 0.5f * (a - c) / den) : 0.0f;
            return ((float) l + off) * (float) d;
        }
    }
    return 0;
}

double VoiceShifter::align (const Capture& cap, double ratio, double from, double to, double range) const
{
    constexpr int n = 80;
    std::array<float, n> ref;
    const double step = jmax (2.0, std::round (sr / 16000.0));
    for (int i = 0; i < n; ++i) ref[(size_t) i] = cap.read (0, (from + (i - n / 2) * step) * ratio);
    double best = to; float bestScore = -1.0e9f;
    for (double o = -std::floor (range); o <= range; o += 1.0)
    {
        float c = 0, e = 1.0e-6f;
        for (int i = 0; i < n; ++i) { const float x = cap.read (0, (to + o + (i - n / 2) * step) * ratio); c += ref[(size_t) i] * x; e += x * x; }
        c /= std::sqrt (e);
        if (c > bestScore) { bestScore = c; best = to + o; }
    }
    return best;
}

void VoiceShifter::spawn (const Capture& cap, double ratio, float pitch, float formant)
{
    const float found = detect (cap, ratio, nextOut);
    const bool now = found > 0;
    const double period = now ? found : sr * 0.008;
    if (now && voiced)
    {
        const double m = std::round ((nextOut - source) / period);
        source = std::abs (m) < 0.5 ? source : align (cap, ratio, source, source + m * period, period * 0.12);
    }
    else source = std::round (nextOut);
    voiced = now;

    const double half = jmin (reach, period / formant);
    const double hop = now ? period / pitch : period;
    // Los granos separados o alargados pierden energia: se compensa.
    const float level = (float) (jlimit (1.0, 1.5, std::sqrt (hop / period)) * jlimit (1.0, 1.7, std::pow (jmin (1.0 / (double) formant, half / hop), 1.4)));
    for (int64 i = jmax (done, (int64) std::ceil (nextOut - half)); (double) i <= nextOut + half; ++i)
    {
        const double x = (double) i - nextOut;
        const float w = 0.5f + 0.5f * (float) std::cos (MathConstants<double>::pi * x / half);
        const int at = (int) (i & (ring - 1));
        const double src = (source + x * formant) * ratio;
        ola.addSample (0, at, w * level * cap.read (0, src));
        ola.addSample (1, at, w * level * cap.read (1, src));
        ola.addSample (2, at, w);
    }
    nextOut += hop;
}

void VoiceShifter::render (int64 pos, const Capture& cap, double ratio, float pitch, float formant, float* out2)
{
    while (nextOut - reach <= (double) pos) spawn (cap, ratio, pitch, formant);
    const int at = (int) (pos & (ring - 1));
    const float norm = 1.0f / jmax (1.0f, ola.getSample (2, at));
    for (int c = 0; c < 2; ++c) out2[c] = ola.getSample (c, at) * norm;
    for (int c = 0; c < 3; ++c) ola.setSample (c, at, 0.0f);
    done = expected = pos + 1;
}

// Azar repetible: el mismo SEED suena siempre igual.
static float hash01 (int a, int b)
{
    uint32 h = (uint32) a * 374761393u + (uint32) b * 668265263u + 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffffffu) / 16777216.0f;
}

//============================================================================== FxEngine
void FxEngine::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate;
    shifter.prepare (sr);
    modLine.setSize (2, (int) (sr * 0.06) + 8); modLine.clear(); modPos = 0;
    delaySend.setSize (2, maxBlock); reverbSend.setSize (2, maxBlock);
    delayLine.setSize (2, (int) (sr * 4.0) + 8); delayLine.clear();
    writePos = delayQuiet = reverbQuiet = 0;
    delayOn = reverbOn = false;
    delayTime = 0; delayTone = {};
    current = 0; lastFx = -1;
    reverb.setSampleRate (sr); reverb.reset();
    reverbParams = {}; reverbParams.wetLevel = 1.0f / 3.0f; reverbParams.dryLevel = 0.0f;
    reverb.setParameters (reverbParams);
}

void FxEngine::enter (const Region& r)
{
    current = r.id;
    mix = r.p[3] * 0.01f;
    gateEnv = 0; holdPhase = 1; held = {}; ic1 = {}; ic2 = {}; ic3 = {}; ic4 = {}; tone = {};
    if (r.fx == fxChorus || r.fx == fxFlanger || r.fx == fxVibrato) { modLine.clear(); modPos = 0; }
    shifter.expected = -1;
    cutoff = r.p[1];
}

void FxEngine::process (float* const* ch, int numCh, int n, int64 pos, bool running, double bpm,
                        const RegionSet& set, const Capture* cap)
{
    delaySend.clear (0, n); reverbSend.clear (0, n);
    lastFx = -1;
    if (! running) current = 0;

    for (int i = 0; running && i < n;)
    {
        const Region* hit = nullptr;
        int64 s = 0, e = 0, next = pos + n;
        for (int k = 0; k < set.count; ++k)
        {
            const auto& r = set.items[(size_t) k];
            const int64 a = (int64) std::llround (r.start * sr), b = (int64) std::llround (r.end * sr);
            if (b <= pos + i) continue;
            if (a <= pos + i) { hit = &r; s = a; e = b; }
            else next = jmin (next, a);
            break;
        }
        const int end = (int) (jmin (next, hit != nullptr ? e : next) - pos);
        if (hit != nullptr)
        {
            if (hit->id != current) enter (*hit);
            render (ch, numCh, i, end, pos, s, e, *hit, bpm, cap);
            lastFx = hit->fx;
        }
        else current = 0;
        i = end;
    }
    runDelay (ch, numCh, n);
    runReverb (ch, numCh, n);
}

void FxEngine::render (float* const* ch, int numCh, int from, int to, int64 pos, int64 s, int64 e,
                       const Region& r, double bpm, const Capture* cap)
{
    const double beat = 60.0 / (bpm > 1.0 ? bpm : 120.0);
    const double len = (double) (e - s);
    const float fade = (float) jlimit (1.0, jmax (1.0, len * 0.5), r.fadeMs * 0.001 * sr);
    const float mixTarget = r.p[3] * 0.01f, mixCoef = onePole (30.0f, sr);
    const double ratio = cap != nullptr && cap->sampleRate > 0 ? cap->sampleRate / sr : 1.0;

    // Estos efectos leen lo grabado; si no esta, queda el audio original.
    const bool needsCapture = r.fx == fxReverse || r.fx == fxStutter || r.fx == fxTapeStop
                           || r.fx == fxPitch || r.fx == fxFormant || r.fx == fxFreeze || r.fx == fxGlitch;
    if (needsCapture && (cap == nullptr || (double) s * ratio < (double) cap->origin - 2.0
                         || (double) e * ratio > (double) (cap->origin + cap->length.load()) + 2.0))
        return;

    const double slice = jmax (32.0, divisionBeats (roundToInt (r.p[0])) * beat * sr);
    const float smoothCoef = 1.0f - std::exp (-1.0f / (jmax (0.5f, r.p[2]) * 0.001f * (float) sr / 3.0f));
    const float drive = Decibels::decibelsToGain (r.p[0]);
    const float driveOut = Decibels::decibelsToGain (r.p[2]) / std::sqrt (drive);
    const float toneCoef = onePole (r.p[1], sr);
    const float levels = std::pow (2.0f, r.p[0] - 1.0f);
    const float holdStep = jmin (1.0f, r.p[1] / (float) sr);
    const float k = 2.0f - 1.96f * r.p[2] * 0.01f;
    const double pitchRate = std::pow (2.0, (double) r.p[2] / 12.0);
    const double stopLen = jmax (32.0, len * r.p[0] * 0.01), curve = r.p[1];
    float g = 0, a1 = 0, a2 = 0;

    const bool isMod = r.fx == fxChorus || r.fx == fxFlanger || r.fx == fxVibrato;
    const int modSize = modLine.getNumSamples();
    const double lfoStep = MathConstants<double>::twoPi * r.p[0] / sr;
    const float depth = r.p[1] * 0.01f, third = r.p[2] * 0.01f, msToSamples = (float) sr * 0.001f;
    const float pitchRatio = r.fx == fxPitch ? std::pow (2.0f, r.p[0] / 12.0f) : 1.0f;
    const float formantRatio = std::pow (2.0f, (r.fx == fxPitch ? r.p[1] : r.p[0]) / 12.0f);
    if (r.fx == fxPitch || r.fx == fxFormant)
    {
        if (shifter.expected != pos + from) shifter.begin (pos + from);
        pitchUp = r.p[0] > 0;
    }
    const float phoneLow = onePole (r.p[0] * 0.45f, sr), phoneHigh = onePole (r.p[0] * 2.2f, sr);
    const float phoneDrive = Decibels::decibelsToGain (r.p[1]), phoneOut = 1.6f / std::sqrt (phoneDrive);
    const double grain = jmax (64.0, r.p[0] * 0.001 * sr);

    if (r.fx == fxDelay)
    {
        delayTarget = (float) jlimit (16.0, (double) delayLine.getNumSamples() - 8.0, slice);
        feedback = r.p[1] * 0.01f;
        delayToneCoef = onePole (r.p[2], sr);
        if (! delayOn) delayTime = delayTarget;
        delayOn = true;
    }
    if (r.fx == fxReverb)
    {
        const float size = r.p[0] * 0.01f, damp = r.p[1] * 0.01f, width = r.p[2] * 0.01f;
        if (! approximatelyEqual (size, reverbParams.roomSize) || ! approximatelyEqual (damp, reverbParams.damping)
            || ! approximatelyEqual (width, reverbParams.width))
        {
            reverbParams.roomSize = size; reverbParams.damping = damp; reverbParams.width = width;
            reverb.setParameters (reverbParams);
        }
        // Al arrancar en frio, sin rampa interna: el resultado no depende del tamano de bloque.
        if (! reverbOn) reverb.setSampleRate (sr);
        reverbOn = true;
    }

    for (int i = from; i < to; ++i)
    {
        const double off = (double) (pos + i - s);
        const float env = jmin (1.0f, ((float) off + 1.0f) / fade, (float) (len - off) / fade);
        mix += (mixTarget - mix) * mixCoef;
        if (std::abs (mixTarget - mix) < 1.0e-5f) mix = mixTarget;

        if (r.fx == fxDelay || r.fx == fxReverb)
        {
            // Envio: hasta 50 % la voz original queda entera; por encima se va retirando.
            const float send = env * jmin (1.0f, mix * 2.0f), dry = 1.0f - env * jmax (0.0f, mix * 2.0f - 1.0f);
            auto& bus = r.fx == fxDelay ? delaySend : reverbSend;
            for (int c = 0; c < 2; ++c) bus.setSample (c, i, ch[jmin (c, numCh - 1)][i] * send);
            for (int c = 0; c < numCh; ++c) ch[c][i] *= dry;
            continue;
        }

        double src = 0; float amp = 1; bool sample = false;
        std::array<float, 2> ready {}, tap {}, tap2 {}, pan { 1.0f, 1.0f };
        switch (r.fx)
        {
            case fxGate:
                gateEnv += ((std::fmod (off, slice) < slice * r.p[1] * 0.01 ? 1.0f : 0.0f) - gateEnv) * smoothCoef;
                break;
            case fxFilter:
                if ((i - from) % 16 == 0)
                {
                    cutoff *= std::pow (r.p[1] / cutoff, 0.05f);
                    g = std::tan (MathConstants<float>::pi * jmin (cutoff, (float) sr * 0.45f) / (float) sr);
                    a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1;
                }
                break;
            case fxBitcrusher:
                holdPhase += holdStep;
                if (holdPhase >= 1.0f) { holdPhase -= 1.0f; sample = true; }
                break;
            case fxReverse: src = (double) e - 1.0 - off; break;
            case fxStutter:
            {
                const double rep = std::floor (off / slice), in = off - rep * slice;
                src = (double) s + in * pitchRate;
                amp = std::pow (1.0f - r.p[1] * 0.01f, (float) rep);
                const double edge = jmin (slice * 0.25, sr * 0.002);   // evita clics al repetir
                if (rep > 0) amp *= (float) jmin (1.0, (in + 1.0) / edge);
                amp *= (float) jmin (1.0, (slice - in) / edge);
                break;
            }
            case fxTapeStop:
            {
                const double left = jmax (0.0, 1.0 - off / stopLen);
                src = (double) s + stopLen * (1.0 - std::pow (left, curve + 1.0)) / (curve + 1.0);
                amp = (float) jmin (1.0, left * 8.0);
                break;
            }
            case fxPitch: case fxFormant:
                shifter.render (pos + i, *cap, ratio, pitchRatio, formantRatio, ready.data());
                break;
            case fxFreeze:
            {
                // Dos granos cruzados sobre el arranque de la zona, con posicion apenas distinta cada vez.
                const double hopF = off / grain; const int n0 = (int) hopF; const float f = (float) (hopF - n0);
                for (int q = 0; q < 2; ++q)
                {
                    const int id = n0 - q; const double in = (f + q) * grain;
                    const float w = 0.5f - 0.5f * std::cos (MathConstants<float>::pi * (f + (float) q));
                    const double base = (double) s + hash01 (id + 1, r.fx) * depth * grain * 2.0;
                    for (int c = 0; c < 2; ++c) ready[(size_t) c] += w * cap->read (c, (base + in) * ratio);
                }
                break;
            }
            case fxGlitch:
            {
                const int slot = (int) (off / slice); const double in = off - slot * slice;
                const int seed = roundToInt (r.p[2]);
                const float what = hash01 (slot, seed);
                src = (double) s + off;
                auto treated = [&] (int k) { return hash01 (k + 1000, seed) < depth; };
                if (treated (slot))
                {
                    const double from0 = (double) s + slot * slice;
                    if      (what < 0.30f) src = from0 + std::fmod (in, slice * 0.25);                 // repeticion corta
                    else if (what < 0.50f) src = jmin ((double) e - 1.0, from0 + slice - 1.0) - in;    // al reves
                    else if (what < 0.68f) src = from0 + in * 0.5;                                     // una octava abajo
                    else if (what < 0.84f) src = from0 + std::fmod (in * 2.0, slice);                  // una octava arriba
                    else amp = in < slice * 0.4 ? 1.0f : 0.0f;                                         // corte
                    const double edge = jmin (slice * 0.2, sr * 0.002);
                    const double loop = what < 0.30f ? slice * 0.25 : what >= 0.68f && what < 0.84f ? slice * 0.5 : slice, at = std::fmod (in, loop);
                    amp *= (float) jmin (1.0, (at + 1.0) / edge, (loop - at) / edge);
                    if (what >= 0.84f) amp = (float) jlimit (0.0, 1.0, (slice * 0.4 - in) / edge) * (float) jmin (1.0, (in + 1.0) / edge);
                }
                else   // los tramos intactos se cruzan solo donde tocan a uno tratado
                {
                    const double edge = jmin (slice * 0.2, sr * 0.002);
                    if (slot > 0 && treated (slot - 1)) amp *= (float) jmin (1.0, (in + 1.0) / edge);
                    if (treated (slot + 1)) amp *= (float) jmin (1.0, (slice - in) / edge);
                }
                break;
            }
            case fxPan:
            {
                const float p = depth * (float) std::sin (MathConstants<double>::twoPi * off / (slice * 2.0));
                pan = { std::cos ((p + 1.0f) * MathConstants<float>::pi * 0.25f) * MathConstants<float>::sqrt2,
                        std::sin ((p + 1.0f) * MathConstants<float>::pi * 0.25f) * MathConstants<float>::sqrt2 };
                break;
            }
            default: break;
        }

        if (isMod)
        {
            auto readMod = [&] (int c, float delay)
            {
                float rp = (float) modPos - jlimit (1.0f, (float) modSize - 4.0f, delay);
                if (rp < 0) rp += (float) modSize;
                const int i0 = jmin ((int) rp, modSize - 1), i1 = (i0 + 1) % modSize;
                const float* d = modLine.getReadPointer (c);
                return d[i0] + (rp - (float) i0) * (d[i1] - d[i0]);
            };
            for (int c = 0; c < 2; ++c)
            {
                const size_t z = (size_t) c;
                const double phase = off * lfoStep;
                if (r.fx == fxChorus)
                {
                    const double side = c * third * MathConstants<double>::halfPi;
                    tap[z]  = readMod (c, msToSamples * (14.0f + third * 5.0f * (float) c + 5.0f * depth * (float) std::sin (phase + side)));
                    tap2[z] = readMod (c, msToSamples * (23.0f - third * 6.0f * (float) c + 5.0f * depth * (float) std::sin (phase * 0.83 + 2.1 + side)));
                }
                else if (r.fx == fxFlanger)
                    tap[z] = readMod (c, msToSamples * (0.4f + 5.0f * depth * (float) (0.5 - 0.5 * std::cos (phase + c * 0.6))));
                else
                    tap[z] = readMod (c, msToSamples * (4.0f - 2.5f * depth * (float) std::cos (phase)));
                modLine.setSample (c, modPos, ch[jmin (c, numCh - 1)][i] + (r.fx == fxFlanger ? tap[z] * third : 0.0f));
            }
            modPos = (modPos + 1) % modSize;
        }

        for (int c = 0; c < numCh; ++c)
        {
            const size_t z = (size_t) jmin (c, 1);
            const float in = ch[c][i];
            float wet = in;
            switch (r.fx)
            {
                case fxGate: wet = in * gateEnv; break;
                case fxPitch: case fxFormant: case fxFreeze: wet = ready[z]; break;
                case fxChorus:  wet = 0.6f * (in + tap[z] + tap2[z]); break;
                case fxFlanger: wet = 0.65f * (in + tap[z]); break;
                case fxVibrato: wet = tap[z]; break;
                case fxPan:     wet = numCh > 1 ? in * pan[z] : in; break;
                case fxPhone:
                {
                    // Banda angosta de 12 dB por lado y saturacion de parlante chico
                    ic1[z] += (in - ic1[z]) * phoneLow;            float x = in - ic1[z];
                    ic2[z] += (x - ic2[z]) * phoneLow;             x -= ic2[z];
                    x = std::tanh (x * phoneDrive * 2.0f) * phoneOut * 0.5f;
                    ic3[z] += (x - ic3[z]) * phoneHigh; ic4[z] += (ic3[z] - ic4[z]) * phoneHigh;
                    wet = ic4[z];
                    break;
                }
                case fxReverse: case fxStutter: case fxTapeStop: case fxGlitch: wet = amp * cap->read ((int) z, src * ratio); break;
                case fxFilter:
                {
                    const float v3 = in - ic2[z], v1 = a1 * ic1[z] + a2 * v3, v2 = ic2[z] + g * v1;
                    ic1[z] = 2 * v1 - ic1[z]; ic2[z] = 2 * v2 - ic2[z];
                    const int mode = roundToInt (r.p[0]);
                    wet = mode == 0 ? v2 : mode == 1 ? in - k * v1 - v2 : k * v1;
                    break;
                }
                case fxBitcrusher:
                    if (sample) held[z] = std::round (in * levels) / levels;
                    wet = held[z];
                    break;
                case fxDistortion:
                    tone[z] += (std::tanh (in * drive) - tone[z]) * toneCoef;
                    wet = tone[z] * driveOut;
                    break;
                default: break;
            }
            ch[c][i] = in + env * mix * (wet - in);
        }
    }
}

void FxEngine::runDelay (float* const* ch, int numCh, int n)
{
    if (! delayOn) return;
    const int size = delayLine.getNumSamples();
    const float glide = onePole (3.0f, sr);
    for (int i = 0; i < n; ++i)
    {
        delayTime += (delayTarget - delayTime) * glide;
        if (std::abs (delayTarget - delayTime) < 0.01f) delayTime = delayTarget;
        double rp = (double) writePos - (double) delayTime;
        if (rp < 0) rp += size;
        const int i0 = (int) rp % size, i1 = (i0 + 1) % size;
        const float f = (float) (rp - std::floor (rp));
        float loudest = 0;
        for (int c = 0; c < 2; ++c)
        {
            float* d = delayLine.getWritePointer (c);
            const float echo = d[i0] + f * (d[i1] - d[i0]);
            auto& lp = delayTone[(size_t) c];
            lp += (echo - lp) * delayToneCoef;
            const float in = delaySend.getSample (c, i);
            d[writePos] = in + lp * feedback;
            if (c < numCh) ch[c][i] += lp;
            loudest = jmax (loudest, std::abs (in), std::abs (lp));
        }
        writePos = (writePos + 1) % size;
        delayQuiet = loudest > 1.0e-5f ? 0 : delayQuiet + 1;
    }
    // Se apaga cuando ya dio una vuelta entera en silencio: afuera el audio vuelve a ser identico.
    if (delayQuiet > size) { delayOn = false; delayTone = {}; delayQuiet = 0; }
}

void FxEngine::runReverb (float* const* ch, int numCh, int n)
{
    if (! reverbOn) return;
    float* l = reverbSend.getWritePointer (0); float* r = reverbSend.getWritePointer (1);
    reverb.processStereo (l, r, n);
    const float loudest = reverbSend.getMagnitude (0, n);
    if (numCh == 1) FloatVectorOperations::addWithMultiply (ch[0], l, 0.5f, n), FloatVectorOperations::addWithMultiply (ch[0], r, 0.5f, n);
    else { FloatVectorOperations::add (ch[0], l, n); FloatVectorOperations::add (ch[1], r, n); }
    reverbQuiet = loudest > 1.0e-5f ? 0 : reverbQuiet + n;
    if (reverbQuiet > (int) (sr * 0.5)) { reverbOn = false; reverbQuiet = 0; }
}
