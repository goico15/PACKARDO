#include "ReceiveServer.h"
#include <sddl.h>
#include <algorithm>
#pragma comment(lib, "advapi32.lib")

namespace asem
{
constexpr uint64_t kMs = 1000000;

// Descriptor de seguridad: acceso total solo para el SID del usuario actual, sin herencia.
struct UserOnlySecurity
{
    PSECURITY_DESCRIPTOR sd = nullptr;
    SECURITY_ATTRIBUTES sa { sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE };
    UserOnlySecurity()
    {
        Handle token; HANDLE t = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return;
        token.reset(t);
        DWORD len = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &len);
        std::vector<uint8_t> buf(len);
        if (!GetTokenInformation(token, TokenUser, buf.data(), len, &len)) return;
        LPWSTR sid = nullptr;
        if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid, &sid)) return;
        const std::wstring sddl = L"D:P(A;;GA;;;" + std::wstring(sid) + L")";
        LocalFree(sid);
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) sa.lpSecurityDescriptor = sd;
    }
    ~UserOnlySecurity() { if (sd) LocalFree(sd); }
};

std::string ReceiveServer::makeCode()
{
    const auto r = randomSession();
    std::string s;
    for (int i = 0; i < 4; ++i) for (int n : { r[size_t(i)] >> 4, r[size_t(i)] & 15 }) s += "0123456789ABCDEF"[n];
    return s;
}

ReceiveServer::ReceiveServer(std::string c, AudioCallback cb)
    : code(std::move(c)), callback(std::move(cb)), stop(CreateEventW(nullptr, TRUE, FALSE, nullptr))
{
    io = std::thread([this] { serve(); });
    out = std::thread([this] { output(); });
}

ReceiveServer::~ReceiveServer()
{
    SetEvent(stop);
    io.join(); out.join();
}

RemoteStatus ReceiveServer::statusLocked() const
{
    RemoteStatus s;
    s.framesReceived = received; s.framesConsumed = consumed;
    s.underruns = jitter.underruns; s.framesDropped = jitter.dropped;
    s.delayUs = jitter.delaySeconds() > 0 ? uint64_t(jitter.delaySeconds() * 1e6) : 0;
    if (jitter.sampleRate() != 0) s.bufferUs = uint64_t(std::max(0.0, jitter.smoothedFill()) * 1e6 / jitter.sampleRate());
    return s;
}

ReceiveServer::Snapshot ReceiveServer::snapshot() const
{
    std::lock_guard g(mutex);
    return { connected, statusLocked(), jitter.sampleRate(), jitter.currentRatio(), rejected, code, listening };
}

void ReceiveServer::serve()
{
    SetThreadDescription(GetCurrentThread(), L"ASEM recepcion");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    UserOnlySecurity security;
    if (security.sd == nullptr) return; // sin ACL propia no se abre nada

    while (WaitForSingleObject(stop, 0) != WAIT_OBJECT_0)
    {
        const HANDLE h = CreateNamedPipeW(pipePath(code).c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                          PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, &security.sa);
        if (h == INVALID_HANDLE_VALUE) { listening = false; WaitForSingleObject(stop, 500); continue; }
        listening = true;

        Handle ready(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        OVERLAPPED ov {}; ov.hEvent = ready;
        bool client = ConnectNamedPipe(h, &ov) != 0 || GetLastError() == ERROR_PIPE_CONNECTED;
        if (!client && GetLastError() == ERROR_IO_PENDING)
        {
            HANDLE waits[] = { stop, ready };
            client = WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1;
            DWORD n;
            if (!client) CancelIoEx(h, &ov);
            if (!GetOverlappedResult(h, &ov, &n, TRUE)) client = false;
        }
        if (!client) { CloseHandle(h); continue; }

        PipeStream stream;
        stream.attach(h);
        session(stream);
        std::lock_guard g(mutex);
        connected = false;
        jitter.clear();
    }
    listening = false;
}

void ReceiveServer::session(PipeStream& s)
{
    std::vector<uint8_t> reply;
    SessionId id {};
    bool greeted = false;
    uint64_t lastSeq = 0, lastHeard = nowNs(), lastStatus = 0;
    uint32_t targetMs = 25, rate = 0;

    auto reject = [&](WireError e)
    {
        { std::lock_guard g(mutex); ++rejected; }
        Header h; h.kind = Kind::Error; h.session = id;
        uint8_t b[4]; auto* p = b; put(p, uint32_t(e));
        s.finishWrite(100);
        if (!s.canWrite()) return;
        reply.clear();
        appendMessage(reply, h, b, 4);
        if (s.write(reply)) s.finishWrite(100);
    };

    for (;;)
    {
        HANDLE waits[] = { stop, s.readEvent };
        const auto r = WaitForMultipleObjects(2, waits, FALSE, 50);
        if (r == WAIT_OBJECT_0)
        {
            Header h; h.kind = Kind::Stop; h.session = id;
            s.finishWrite(100);
            if (s.canWrite()) { reply.clear(); appendMessage(reply, h, nullptr, 0); if (s.write(reply)) s.finishWrite(100); }
            return;
        }
        if (r == WAIT_OBJECT_0 + 1 && !s.onReadable()) return;
        const auto now = nowNs();

        Header m; const uint8_t* body = nullptr;
        for (;;)
        {
            const auto p = s.next(m, body);
            if (p == Parse::NeedMore) break;
            if (p == Parse::BadVersion) return reject(WireError::BadVersion);
            if (p != Parse::Ok) return reject(WireError::BadMessage);
            lastHeard = now;

            if (!greeted)
            {
                if (m.kind != Kind::Hello) return reject(WireError::BadMessage);
                targetMs = get<uint32_t>(body);
                if (targetMs < kMinTargetMs || targetMs > kMaxTargetMs) return reject(WireError::BadFormat);
                id = m.session; rate = m.sampleRate;
                {
                    std::lock_guard g(mutex);
                    received = consumed = 0; jitter.underruns = jitter.dropped = 0;
                    jitter.configure(rate, targetMs);
                    connected = true;
                }
                Header h; h.kind = Kind::Ack; h.session = id;
                reply.clear();
                appendMessage(reply, h, code.data(), uint32_t(code.size()));
                if (!s.write(reply)) return;
                greeted = true;
                continue;
            }
            if (m.session != id) return reject(WireError::BadMessage);
            if (m.kind == Kind::Stop) return;
            if (m.kind == Kind::Status) continue;
            if (m.kind != Kind::Audio || m.sequence <= lastSeq) return reject(WireError::BadMessage); // incluye repeticiones

            float audio[kMaxPacketFrames * kChannels];
            std::memcpy(audio, body, m.payloadLen);
            for (uint32_t i = 0; i < m.frames * kChannels; ++i)
                if (!std::isfinite(audio[i])) return reject(WireError::BadFormat);

            std::lock_guard g(mutex);
            if (m.sampleRate != rate)
            {
                rate = m.sampleRate;
                jitter.configure(rate, targetMs);
            }
            jitter.push(audio, m.frames, m.timestampNs, (m.flags & kDiscontinuity) != 0 || m.sequence != lastSeq + 1);
            lastSeq = m.sequence; received += m.frames;
        }
        if (now - lastHeard > 2000 * kMs) return reject(WireError::Timeout);
        if (greeted && now - lastStatus > 100 * kMs && s.canWrite())
        {
            if (s.failed()) return;
            lastStatus = now;
            std::array<uint8_t, 48> b;
            { std::lock_guard g(mutex); b = encodeStatus(statusLocked()); }
            Header h; h.kind = Kind::Status; h.session = id;
            reply.clear();
            appendMessage(reply, h, b.data(), 48);
            if (!s.write(reply)) return;
        }
        if (s.writeStuck(1000 * kMs)) return;
    }
}

void ReceiveServer::output()
{
    SetThreadDescription(GetCurrentThread(), L"ASEM salida");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    Ticker tick;
    std::vector<float> left, right;
    uint64_t anchor = nowNs(), done = 0;
    uint32_t rate = 0;
    HANDLE waits[] = { stop, tick.timer };
    for (;;)
    {
        tick.arm(10.0);
        if (WaitForMultipleObjects(2, waits, FALSE, 100) == WAIT_OBJECT_0) return;
        const auto now = nowNs();
        uint32_t n = 0; uint64_t ts = 0; bool valid = false;
        {
            std::lock_guard g(mutex);
            if (!connected || jitter.sampleRate() == 0) { rate = 0; continue; }
            // Ritmo del reloj del sistema: timestamps monotonos y sin deriva acumulada.
            if (rate != jitter.sampleRate() || int64_t(now) - int64_t(anchor + done * 1000000000ull / rate) > int64_t(200 * kMs))
            {
                rate = jitter.sampleRate(); anchor = now; done = 0;
                continue;
            }
            const uint64_t due = uint64_t(double(now - anchor) * 1e-9 * rate);
            if (due <= done) continue;
            n = uint32_t(due - done);
            ts = anchor + uint64_t(double(done) * 1e9 / rate);
            done = due;
            if (left.size() < n) { left.resize(n); right.resize(n); }
            valid = jitter.pull(left.data(), right.data(), n, ts, now);
            if (valid) consumed += n;
        }
        if (valid && callback) { const float* planes[] = { left.data(), right.data() }; callback(planes, n, rate, ts); }
    }
}
} // namespace asem
