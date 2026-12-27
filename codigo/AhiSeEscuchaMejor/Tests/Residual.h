#pragma once
#include <algorithm>
#include <cmath>
#include <utility>
constexpr double kTau = 6.283185307179586;

// Ajuste por minimos cuadrados con frecuencia libre (la compensacion de deriva la mueve apenas).
// Refina hasta 0.01 ppm: con pasos gruesos el propio ajuste deja un piso de -34 dB. Devuelve residuo en dB y amplitud.
inline std::pair<double, double> residual(const float* x, int n, double f0, double sr)
{
    double best = 1e9, amp = 0, centre = 0;
    for (double step = 5e-5; step > 1e-8; step /= 8)
    {
        const double from = centre; const int reach = step == 5e-5 ? 40 : 8;
        for (int k = -reach; k <= reach; ++k)
        {
            const double w = kTau * f0 * (1 + from + k * step) / sr, cw = std::cos(w), sw = std::sin(w);
            double ss = 0, cc = 0, sc = 0, xs = 0, xc = 0, xx = 0, s = 0, c = 1;
            for (int i = 0; i < n; ++i)
            {
                ss += s * s; cc += c * c; sc += s * c; xs += x[i] * s; xc += x[i] * c; xx += double(x[i]) * x[i];
                const double t = s * cw + c * sw; c = c * cw - s * sw; s = t;
            }
            const double d = ss * cc - sc * sc, a = (xs * cc - xc * sc) / d, b = (xc * ss - xs * sc) / d, e = (xx - a * xs - b * xc) / xx;
            if (e < best) { best = e; amp = std::sqrt(a * a + b * b); centre = from + k * step; }
        }
    }
    return { 10 * std::log10(std::max(1e-15, best)), amp };
}
