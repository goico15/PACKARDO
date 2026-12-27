// Receptor de consola para probar el VST sin OBS. Muestra lo recibido; no reproduce ni guarda audio.
#include "../Core/ReceiveServer.h"
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv)
{
    const int seconds = argc > 1 ? std::atoi(argv[1]) : 0; // 0 = hasta Ctrl+C
    std::atomic<float> peak { 0 };
    asem::ReceiveServer rx(asem::ReceiveServer::makeCode(), [&](const float* const* p, uint32_t n, uint32_t, uint64_t)
    {
        float m = 0;
        for (uint32_t i = 0; i < n; ++i) m = std::max({ m, std::abs(p[0][i]), std::abs(p[1][i]) });
        if (m > peak) peak = m;
    });
    const auto code = rx.snapshot().code;
    std::printf("Receptor de prueba OBS %s-%s. Elegilo en DESTINATION y toca CONNECT.\n", code.substr(0, 4).c_str(), code.substr(4).c_str());
    std::fflush(stdout);
    for (int i = 0; seconds == 0 || i < seconds * 2; ++i)
    {
        Sleep(500);
        const auto s = rx.snapshot();
        const float p = peak.exchange(0);
        std::printf("%s | %6u Hz | pico %6.1f dBFS | demora %5.1f ms | buffer %5.1f ms | cortes %llu | descartes %llu\n",
                    s.connected ? "CONECTADO" : "esperando", s.sampleRate, p > 0 ? 20 * std::log10(p) : -120.0, s.status.delayUs / 1000.0,
                    s.status.bufferUs / 1000.0, (unsigned long long) s.status.underruns, (unsigned long long) s.status.framesDropped);
        std::fflush(stdout);
    }
}
