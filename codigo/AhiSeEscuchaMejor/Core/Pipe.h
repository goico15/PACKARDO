#pragma once
// Named pipe local con E/S solapada: ninguna operacion bloquea sin limite.
#include "Protocol.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOGDI
#define NOGDI // GDI define Rectangle y ERROR, que chocan con JUCE y con nuestros enums
#endif
#include <windows.h>

namespace asem
{
uint64_t nowNs() noexcept; // QPC en ns, la misma base que usa OBS (os_gettime_ns)
SessionId randomSession();
std::wstring pipePath(const std::string& code);
std::vector<std::string> listReceivers(); // solo pipes con nuestro prefijo

struct Handle
{
    HANDLE h = nullptr;
    Handle() = default;
    explicit Handle(HANDLE x) : h(x) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    void reset(HANDLE x = nullptr) { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); h = x; }
    operator HANDLE() const { return h; }
};

// Temporizador de alta resolucion: el timeout normal de Windows tiene pasos de ~15 ms.
class Ticker
{
public:
    Ticker();
    void arm(double ms);
    Handle timer;
};

class PipeStream
{
public:
    PipeStream();
    ~PipeStream() { close(); }
    void attach(HANDLE pipe);
    void close();
    bool isOpen() const { return pipe != INVALID_HANDLE_VALUE; }

    bool onReadable();                 // llamar cuando readEvent esta senalado; false = conexion perdida
    Parse next(Header&, const uint8_t*& payload); // el payload vale hasta la proxima llamada
    bool canWrite();                   // true si no hay escritura en curso
    bool write(std::vector<uint8_t>& message); // intercambia el buffer; false = conexion perdida
    bool writeStuck(uint64_t limitNs) const { return writing && nowNs() - writeStart > limitNs; }
    void finishWrite(DWORD ms);
    bool failed() const { return broken; }

    Handle readEvent, writeEvent;

private:
    bool startRead();
    HANDLE pipe = INVALID_HANDLE_VALUE;
    OVERLAPPED rd {}, wr {};
    std::vector<uint8_t> chunk, pending, outgoing;
    size_t consumed = 0;
    uint64_t writeStart = 0;
    bool reading = false, writing = false, broken = false;
};
} // namespace asem
