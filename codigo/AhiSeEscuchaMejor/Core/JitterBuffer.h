#pragma once
// Buffer del receptor: absorbe rafagas del host y compensa la deriva entre el reloj de la placa
// y el del sistema con un SRC sinc de razon variable (max +-0.2 %, unos 3.5 cents).
// El control sigue las marcas de tiempo de captura, no la ocupacion: asi el tamano de bloque del host no modula el tono.
// No usa relojes propios: el tiempo entra por parametro, asi se prueba en tiempo simulado.
#include "Protocol.h"
#include <deque>

namespace asem
{
class JitterBuffer
{
public:
    void configure(uint32_t rate, uint32_t targetMs);
    void clear();
    void push(const float* interleaved, uint32_t frames, uint64_t tNs, bool discontinuity);
    // tNs = instante nominal de la primera muestra de salida; nowNs = instante real de entrega.
    // Devuelve true si hay audio valido en L/R.
    bool pull(float* left, float* right, uint32_t frames, uint64_t tNs, uint64_t nowNs);

    uint32_t sampleRate() const { return rate; }
    double fillFrames() const { return double(writePos) - readPos; }
    double currentRatio() const { return ratio; }
    double delaySeconds() const { return delay; } // captura -> entrega; < 0: sin medicion
    double smoothedFill() const { return fillSmooth; }
    double extraSeconds() const { return extra; } // margen agregado tras cortes
    uint64_t underruns = 0, dropped = 0;

private:
    static constexpr int kTaps = 32, kPhases = 512, kFade = 64;
    static const float* table();
    struct Mark { int64_t pos; uint64_t tNs; };
    double captureTime(double pos); // segundos
    bool prime(double t);
    double latency() const { return base + extra; }

    std::vector<float> data; // estereo intercalado, circular
    int64_t mask = 0, writePos = 0;
    double readPos = 0, base = 0, extra = 0, ratio = 1, integral = 0, fillSmooth = 0, delay = -1, e1 = 0, e2 = 0;
    uint64_t lastCut = 0, clock = 0;
    uint32_t rate = 0;
    int fadeIn = 0;
    bool primed = false, overflow = false;
    std::deque<Mark> marks;
};
} // namespace asem
