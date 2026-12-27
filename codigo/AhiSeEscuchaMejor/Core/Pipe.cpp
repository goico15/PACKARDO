#include "Pipe.h"
#include <bcrypt.h>
#include <algorithm>
#pragma comment(lib, "bcrypt.lib")

namespace asem
{
static const std::wstring kPrefix = L"AhiSeEscuchaMejor.v1.";

uint64_t nowNs() noexcept
{
    static const uint64_t freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return uint64_t(f.QuadPart); }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    const auto t = uint64_t(c.QuadPart);
    return t / freq * 1000000000ull + t % freq * 1000000000ull / freq;
}

SessionId randomSession()
{
    SessionId id {};
    BCryptGenRandom(nullptr, id.data(), ULONG(id.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    return id;
}

std::wstring pipePath(const std::string& code)
{
    return L"\\\\.\\pipe\\" + kPrefix + std::wstring(code.begin(), code.end());
}

std::vector<std::string> listReceivers()
{
    std::vector<std::string> out;
    WIN32_FIND_DATAW fd;
    const HANDLE f = FindFirstFileW(L"\\\\.\\pipe\\*", &fd);
    if (f == INVALID_HANDLE_VALUE) return out;
    do
    {
        const std::wstring name = fd.cFileName;
        if (name.rfind(kPrefix, 0) != 0) continue;
        const auto code = name.substr(kPrefix.size());
        const bool ok = code.size() == 8 && std::all_of(code.begin(), code.end(), [](wchar_t c) { return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'F'); });
        if (ok) { std::string s; for (auto c : code) s += char(c); out.push_back(s); }
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    std::sort(out.begin(), out.end());
    return out;
}

Ticker::Ticker()
{
    timer.reset(CreateWaitableTimerExW(nullptr, nullptr, 0x2 /*CREATE_WAITABLE_TIMER_HIGH_RESOLUTION*/, TIMER_ALL_ACCESS));
    if (timer == nullptr) timer.reset(CreateWaitableTimerW(nullptr, FALSE, nullptr));
}
void Ticker::arm(double ms)
{
    LARGE_INTEGER due; due.QuadPart = -std::max<LONGLONG>(1, LONGLONG(ms * 10000.0));
    SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
}

PipeStream::PipeStream() : readEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr)), writeEvent(CreateEventW(nullptr, TRUE, TRUE, nullptr)), chunk(65536) {}

void PipeStream::attach(HANDLE h)
{
    close();
    pipe = h; pending.clear(); consumed = 0; broken = false;
    startRead();
}

void PipeStream::close()
{
    if (pipe == INVALID_HANDLE_VALUE) return;
    CancelIoEx(pipe, nullptr);
    DWORD n;
    if (reading) GetOverlappedResult(pipe, &rd, &n, TRUE);
    if (writing) GetOverlappedResult(pipe, &wr, &n, TRUE);
    reading = writing = false;
    CloseHandle(pipe);
    pipe = INVALID_HANDLE_VALUE;
    ResetEvent(readEvent); SetEvent(writeEvent);
}

bool PipeStream::startRead()
{
    rd = {}; rd.hEvent = readEvent;
    ResetEvent(readEvent);
    if (!ReadFile(pipe, chunk.data(), DWORD(chunk.size()), nullptr, &rd) && GetLastError() != ERROR_IO_PENDING)
    {
        broken = true; SetEvent(readEvent);
        return false;
    }
    return reading = true;
}

bool PipeStream::onReadable()
{
    if (!reading) return false;
    DWORD n = 0;
    if (!GetOverlappedResult(pipe, &rd, &n, FALSE))
    {
        if (GetLastError() == ERROR_IO_INCOMPLETE) return true;
        reading = false; broken = true;
        return false;
    }
    reading = false;
    pending.erase(pending.begin(), pending.begin() + ptrdiff_t(consumed));
    consumed = 0;
    pending.insert(pending.end(), chunk.begin(), chunk.begin() + n);
    startRead(); // si falla, lo ya recibido se procesa igual y el error sale en la proxima vuelta
    return true;
}

Parse PipeStream::next(Header& h, const uint8_t*& payload)
{
    const auto r = parseMessage(pending.data() + consumed, pending.size() - consumed, h);
    if (r == Parse::Ok)
    {
        payload = pending.data() + consumed + kHeaderLen;
        consumed += size_t(kHeaderLen) + h.payloadLen;
    }
    return r;
}

bool PipeStream::canWrite()
{
    if (!writing) return true;
    DWORD n = 0;
    if (!GetOverlappedResult(pipe, &wr, &n, FALSE))
    {
        if (GetLastError() == ERROR_IO_INCOMPLETE) return false;
        broken = true;
    }
    writing = false;
    return true;
}

bool PipeStream::write(std::vector<uint8_t>& message)
{
    if (broken || !isOpen()) return false;
    std::swap(outgoing, message);
    message.clear();
    wr = {}; wr.hEvent = writeEvent;
    ResetEvent(writeEvent);
    if (!WriteFile(pipe, outgoing.data(), DWORD(outgoing.size()), nullptr, &wr) && GetLastError() != ERROR_IO_PENDING)
    {
        SetEvent(writeEvent); broken = true;
        return false;
    }
    writing = true; writeStart = nowNs();
    return true;
}

void PipeStream::finishWrite(DWORD ms)
{
    if (writing && WaitForSingleObject(writeEvent, ms) == WAIT_OBJECT_0) canWrite();
}
} // namespace asem
