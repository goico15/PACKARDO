#include "JitterBuffer.h"
#include <algorithm>
#include <bit>

namespace asem
{
const float* JitterBuffer::table()
{
    static const std::vector<float> t = []
    {
        const double pi = 3.14159265358979323846, beta = 9.0;
        auto bessel = [](double x) { double s = 1, k = 1; for (int i = 1; i < 40; ++i) { k *= (x / (2 * i)) * (x / (2 * i)); s += k; } return s; };
        std::vector<float> v(size_t(kPhases + 1) * kTaps);
        for (int ph = 0; ph <= kPhases; ++ph)
        {
            double sum = 0, row[kTaps];
            for (int k = 0; k < kTaps; ++k)
            {
                const double x = double(k - (kTaps / 2 - 1)) - double(ph) / kPhases;
                const double w = x / (kTaps / 2);
                const double win = std::abs(w) >= 1 ? 0 : bessel(beta * std::sqrt(1 - w * w)) / bessel(beta);
                row[k] = (std::abs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x)) * win;
                sum += row[k];
            }
            for (int k = 0; k < kTaps; ++k) v[size_t(ph) * kTaps + k] = float(row[k] / sum);
        }
        return v;
    }();
    return t.data();
}

void JitterBuffer::configure(uint32_t r, uint32_t targetMs)
{
    rate = r;
    // El hilo de salida entrega cada 10 ms: eso ya es parte de la demora pedida.
    base = std::max(double(std::clamp(targetMs, kMinTargetMs, kMaxTargetMs)) - 10.0, 3.0) / 1000.0;
    extra = 0;
    const auto need = std::bit_ceil(uint64_t(rate));
    if (data.size() != need * 2) data.assign(need * 2, 0.0f);
    mask = int64_t(need) - 1;
    table();
    clear();
}

void JitterBuffer::clear()
{
    writePos = kTaps; readPos = kTaps; // historia en cero para el filtro
    std::fill(data.begin(), data.end(), 0.0f);
    marks.clear();
    primed = overflow = false; ratio = 1; integral = 0; delay = -1; fillSmooth = e1 = e2 = 0; lastCut = 0;
}

double JitterBuffer::captureTime(double pos)
{
    while (marks.size() > 1 && double(marks[1].pos) <= pos) marks.pop_front();
    return double(marks.front().tNs) * 1e-9 + (pos - double(marks.front().pos)) / rate;
}

// Ubica la lectura en la muestra capturada hace exactamente latency() segundos.
bool JitterBuffer::prime(double t)
{
    const double want = t - latency();
    if (marks.empty() || double(marks.front().tNs) * 1e-9 > want) return false;
    size_t i = 0;
    while (i + 1 < marks.size() && double(marks[i + 1].tNs) * 1e-9 <= want) ++i;
    const double end = double(i + 1 < marks.size() ? marks[i + 1].pos : writePos);
    const double at = std::max(readPos, std::min(end, double(marks[i].pos) + (want - double(marks[i].tNs) * 1e-9) * rate));
    if (at + kTaps >= double(writePos)) return false;
    if (overflow) dropped += uint64_t(at - readPos);
    readPos = std::floor(at);
    overflow = false; primed = true; fadeIn = kFade; e1 = e2 = 0; delay = -1; fillSmooth = fillFrames();
    return true;
}

void JitterBuffer::push(const float* in, uint32_t frames, uint64_t tNs, bool discontinuity)
{
    if (rate == 0 || frames == 0) return;
    // Exceso (receptor detenido, rafaga anormal): saltar a la demora pedida para no acumular retardo.
    if (fillFrames() + frames > (latency() + 0.25) * rate)
    {
        const double keep = std::min(fillFrames(), latency() * rate);
        if (!primed) readPos = std::floor(double(writePos) - keep); // datos viejos que nadie pidio
        else { overflow = true; primed = false; }
        if (fillFrames() + frames > double(mask) - kTaps * 2)
        {
            dropped += uint64_t(fillFrames() - keep);
            readPos = std::floor(double(writePos) - keep);
        }
    }
    // Un corte con el emisor vivo significa que el host entrega a rafagas mas largas que el margen: ampliarlo.
    if (lastCut != 0 && !primed)
    {
        if (clock - lastCut < 200000000ull) extra = std::min(extra + 0.010, 0.150);
        lastCut = 0;
    }
    if (discontinuity && primed) fadeIn = std::max(fadeIn, kFade / 2);
    marks.push_back({ writePos, tNs });
    if (marks.size() > 8192) marks.pop_front();
    for (uint32_t i = 0; i < frames; ++i, ++writePos)
    {
        data[size_t(writePos & mask) * 2] = in[i * 2];
        data[size_t(writePos & mask) * 2 + 1] = in[i * 2 + 1];
    }
}

bool JitterBuffer::pull(float* L, float* R, uint32_t n, uint64_t tNs, uint64_t nowNs)
{
    clock = nowNs;
    if (rate == 0 || n == 0) return false;
    const double t = double(tNs) * 1e-9, dt = double(n) / rate;
    if (!primed && !prime(t)) return false;

    const double captured = captureTime(readPos);
    const double d = double(nowNs) * 1e-9 - captured;
    delay = delay < 0 ? d : delay + (d - delay) * std::min(1.0, dt / 0.5);
    fillSmooth += (fillFrames() - fillSmooth) * std::min(1.0, dt / 0.5);
    // Lazo PI lento con dos polos de 1 s: corrige deriva sin perseguir el jitter del host.
    const double pole = std::min(1.0, dt);
    e1 += (t - captured - latency() - e1) * pole;
    e2 += (e1 - e2) * pole;
    integral = std::clamp(integral + e2 * 0.0025 * dt, -0.0015, 0.0015);
    ratio = 1.0 + std::clamp(e2 * 0.1 + integral, -0.002, 0.002);

    const float* tab = table();
    uint32_t i = 0;
    for (; i < n; ++i)
    {
        const auto whole = int64_t(std::floor(readPos));
        if (whole + kTaps / 2 >= writePos) break;
        const double frac = (readPos - double(whole)) * kPhases;
        const int ph = int(frac);
        const float mix = float(frac - ph);
        const float *a = tab + ph * kTaps, *b = a + kTaps;
        float l = 0, r = 0;
        for (int k = 0; k < kTaps; ++k)
        {
            const float c = a[k] + (b[k] - a[k]) * mix;
            const auto at = size_t((whole - (kTaps / 2 - 1) + k) & mask) * 2;
            l += c * data[at]; r += c * data[at + 1];
        }
        if (fadeIn > 0) { const float g = 1.0f - float(fadeIn--) / kFade; l *= g; r *= g; }
        L[i] = l; R[i] = r;
        readPos += ratio;
    }
    if (i < n)
    {
        const uint32_t f = std::min<uint32_t>(i, kFade);
        for (uint32_t k = 0; k < f; ++k) { const float g = float(k) / f; L[i - 1 - k] *= g; R[i - 1 - k] *= g; }
        std::fill(L + i, L + n, 0.0f); std::fill(R + i, R + n, 0.0f);
        ++underruns; primed = false; delay = -1; lastCut = nowNs;
        return i > 0;
    }
    return true;
}
} // namespace asem
