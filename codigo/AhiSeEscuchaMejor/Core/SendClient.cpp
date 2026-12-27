#include "SendClient.h"
#include <algorithm>

namespace asem
{
constexpr uint64_t kMs = 1000000;

SendClient::SendClient() : wake(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {}

SendClient::~SendClient()
{
    quit = true; wanted = false;
    SetEvent(wake);
    if (worker.joinable()) worker.join();
}

void SendClient::push(const float* in, uint32_t frames, uint32_t rate, uint32_t block, uint64_t tNs, float peak) noexcept
{
    if (!wantsAudio()) { gap = true; return; }
    if (peak > 0.001f) lastSignalNs.store(tNs, std::memory_order_relaxed); // -60 dBFS
    for (uint32_t at = 0; at < frames;)
    {
        const auto n = std::min(frames - at, kMaxPacketFrames);
        auto* p = ring.beginWrite();
        if (p == nullptr)
        {
            // Cola llena: se pierde solo la copia enviada. La salida del DAW ni se entera.
            drops.fetch_add(frames - at, std::memory_order_relaxed);
            gap = true;
            return;
        }
        p->timestampNs = tNs + uint64_t(at) * 1000000000ull / rate;
        p->frames = n; p->sampleRate = rate; p->hostBlock = block;
        p->flags = gap ? kDiscontinuity : 0;
        gap = false;
        std::memcpy(p->audio, in + size_t(at) * 2, size_t(n) * 2 * sizeof(float));
        ring.endWrite();
        at += n;
    }
}

void SendClient::connect(const std::string& code, uint32_t targetMs, bool reconnect)
{
    {
        std::lock_guard g(mutex);
        wantedCode = code; wantedTarget = targetMs; ++generation; remote = {};
    }
    autoReconnect = reconnect; userStopped = false; error = SendError::None;
    sent = 0; drops = 0;
    state = SendState::Connecting;
    wanted = true;
    if (!worker.joinable()) worker = std::thread([this] { run(); });
    SetEvent(wake);
}

void SendClient::disconnect()
{
    userStopped = true; wanted = false; capturing = false;
    error = SendError::None; state = SendState::Disconnected;
    SetEvent(wake);
}

SendClient::Snapshot SendClient::snapshot() const
{
    std::lock_guard g(mutex);
    return { state, error, remote, sent, drops, capturing };
}

void SendClient::run()
{
    SetThreadDescription(GetCurrentThread(), L"ASEM envio");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    uint32_t backoff = 250, seen = 0;
    while (!quit)
    {
        if (!wanted) { WaitForSingleObject(wake, INFINITE); continue; }
        std::string code; uint32_t target, gen;
        { std::lock_guard g(mutex); code = wantedCode; target = wantedTarget; gen = generation; }
        if (gen != seen) { seen = gen; backoff = 250; }

        established = false;
        session(code, target);
        capturing = false;
        if (established) backoff = 250;

        { std::lock_guard g(mutex); if (generation != gen) continue; } // hubo un connect nuevo
        if (cancelled()) { if (userStopped) state = SendState::Disconnected; continue; }

        const auto e = error.load();
        const bool retryable = e == SendError::Missing || e == SendError::Lost || e == SendError::Busy || e == SendError::Handshake || e == SendError::Io;
        if (autoReconnect && retryable)
        {
            state = SendState::Reconnecting;
            WaitForSingleObject(wake, backoff);
            backoff = std::min(backoff * 2, 5000u);
            if (!wanted) state = SendState::Disconnected;
        }
        else
        {
            std::lock_guard g(mutex);
            if (generation == gen)
            {
                wanted = false;
                state = userStopped ? SendState::Disconnected : e == SendError::Missing ? SendState::ReceiverMissing : SendState::Error;
            }
        }
    }
}

void SendClient::session(const std::string& code, uint32_t targetMs)
{
    uint32_t gen;
    { std::lock_guard g(mutex); gen = generation; }
    auto superseded = [&] { std::lock_guard g(mutex); return generation != gen; };

    // IDENTIFICATION: el servidor del pipe no puede actuar en nombre del usuario.
    // El receptor recrea su pipe al cerrar una sesion: se tolera ese hueco breve.
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 15 && !cancelled(); ++tries)
    {
        h = CreateFileW(pipePath(code).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                        FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (h != INVALID_HANDLE_VALUE || (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PIPE_BUSY)) break;
        const auto e = GetLastError();
        Sleep(20);
        SetLastError(e);
    }
    if (h == INVALID_HANDLE_VALUE)
    {
        const auto e = GetLastError();
        return fail(e == ERROR_FILE_NOT_FOUND ? SendError::Missing : e == ERROR_PIPE_BUSY ? SendError::Busy : e == ERROR_ACCESS_DENIED ? SendError::Denied : SendError::Io);
    }
    PipeStream io;
    io.attach(h);

    Header base; base.session = randomSession();
    base.sampleRate = hostRate; base.hostBlock = hostBlock; base.kind = Kind::Hello;
    std::vector<uint8_t> out;
    uint8_t payload[4]; auto* w = payload; put(w, targetMs);
    appendMessage(out, base, payload, 4);
    if (!io.write(out)) return fail(SendError::Lost);

    Ticker tick;
    const uint64_t started = nowNs();
    uint64_t sequence = 0, lastWrite = started, lastStatus = started, lastConsumed = 0, consumedAt = 0;
    bool acked = false;

    while (!cancelled() && !superseded())
    {
        tick.arm(2.0);
        HANDLE waits[] = { io.readEvent, wake, tick.timer };
        WaitForMultipleObjects(3, waits, FALSE, 50);
        const auto now = nowNs();

        if (WaitForSingleObject(io.readEvent, 0) == WAIT_OBJECT_0 && !io.onReadable())
            return fail(acked ? SendError::Lost : SendError::Handshake);

        Header m; const uint8_t* body = nullptr;
        for (;;)
        {
            const auto r = io.next(m, body);
            if (r == Parse::NeedMore) break;
            if (r != Parse::Ok) return fail(SendError::Handshake);
            if (m.kind == Kind::Error) return fail(SendError::Rejected);
            if (m.kind == Kind::Stop) return fail(SendError::Lost);
            if (m.session != base.session) return fail(SendError::Handshake);
            if (m.kind == Kind::Ack && !acked)
            {
                acked = established = true; lastStatus = now;
                ring.drain();
                error = SendError::None;
                state = SendState::Connected;
                capturing.store(true, std::memory_order_release);
            }
            else if (m.kind == Kind::Status && m.payloadLen == 48)
            {
                lastStatus = now;
                std::lock_guard g(mutex);
                remote = decodeStatus(body);
                if (remote.framesConsumed > lastConsumed) { lastConsumed = remote.framesConsumed; consumedAt = now; }
            }
        }

        if (!acked) { if (now - started > 2000 * kMs) return fail(SendError::Handshake); continue; }
        if (now - lastStatus > 2000 * kMs || io.writeStuck(1000 * kMs)) return fail(SendError::Lost);

        // "Sending" exige consumo confirmado por el receptor; un pipe abierto no alcanza.
        const auto signal = lastSignalNs.load(std::memory_order_relaxed);
        const bool consuming = consumedAt != 0 && now - consumedAt < 500 * kMs;
        const bool audible = signal != 0 && (signal > now || now - signal < 2000 * kMs);
        const auto next = consuming && audible ? SendState::Sending : now - started > 1000 * kMs ? SendState::NoSignal : SendState::Connected;
        if (!cancelled()) state = next;

        if (!io.canWrite()) continue;
        if (io.failed()) return fail(SendError::Lost);
        uint64_t batch = 0;
        while (const auto* p = ring.beginRead())
        {
            Header a = base;
            a.kind = Kind::Audio; a.sequence = ++sequence; a.timestampNs = p->timestampNs;
            a.sampleRate = p->sampleRate; a.frames = p->frames; a.hostBlock = p->hostBlock; a.flags = p->flags;
            appendMessage(out, a, p->audio, p->frames * kChannels * 4);
            batch += p->frames;
            ring.endRead();
            if (out.size() > 48000) break;
        }
        if (out.empty() && now - lastWrite > 250 * kMs)
        {
            Header a = base; a.kind = Kind::Status;
            appendMessage(out, a, nullptr, 0); // keepalive
        }
        if (!out.empty())
        {
            if (!io.write(out)) return fail(SendError::Lost);
            sent += batch; lastWrite = now;
        }
    }

    // Cierre pedido por el usuario: avisar, con espera acotada.
    io.finishWrite(100);
    if (io.canWrite())
    {
        out.clear(); base.kind = Kind::Stop;
        appendMessage(out, base, nullptr, 0);
        if (io.write(out)) io.finishWrite(100);
    }
}
} // namespace asem
