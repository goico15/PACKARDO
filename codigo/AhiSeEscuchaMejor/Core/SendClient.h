#pragma once
// Emisor: push() desde el hilo de audio; todo lo demas pasa en un worker propio.
#include "PacketRing.h"
#include "Pipe.h"
#include <mutex>
#include <thread>

namespace asem
{
enum class SendState { Idle, Connecting, Connected, Sending, NoSignal, Reconnecting, ReceiverMissing, Error, Disconnected };
enum class SendError { None, Missing, Busy, Denied, Handshake, Lost, Rejected, Io };

class SendClient
{
public:
    SendClient();
    ~SendClient();

    // Hilo de audio. Audio ya con ganancia aplicada, intercalado estereo.
    bool wantsAudio() const noexcept { return capturing.load(std::memory_order_acquire); }
    void push(const float* interleaved, uint32_t frames, uint32_t rate, uint32_t hostBlock, uint64_t tNs, float peak) noexcept;

    // Hilo de mensajes.
    void connect(const std::string& code, uint32_t targetMs, bool autoReconnect);
    void disconnect();
    void setAutoReconnect(bool b) { autoReconnect = b; }
    void setHostFormat(uint32_t rate, uint32_t block) { hostRate = rate; hostBlock = block; }

    struct Snapshot { SendState state; SendError error; RemoteStatus remote; uint64_t framesSent, localDrops; bool linked; };
    Snapshot snapshot() const;

private:
    void run();
    void session(const std::string& code, uint32_t targetMs); // vuelve cuando la conexion termina
    bool cancelled() const { return quit || !wanted; }
    void fail(SendError e) { error = e; }

    PacketRing ring { 512 };
    std::atomic<bool> capturing { false }, quit { false }, wanted { false }, autoReconnect { false }, userStopped { false };
    std::atomic<uint32_t> hostRate { 48000 }, hostBlock { 512 };
    std::atomic<uint64_t> sent { 0 }, drops { 0 }, lastSignalNs { 0 };
    std::atomic<SendState> state { SendState::Idle };
    std::atomic<SendError> error { SendError::None };
    bool gap = false; // solo hilo de audio

    mutable std::mutex mutex; // nunca lo toca el hilo de audio
    RemoteStatus remote;
    std::string wantedCode;
    uint32_t wantedTarget = 25, generation = 0;
    bool established = false; // solo worker
    Handle wake;
    std::thread worker;
};
} // namespace asem
