#pragma once
// Receptor: un pipe por fuente, ACL solo para el usuario actual, sin clientes remotos, una sesion a la vez.
#include "JitterBuffer.h"
#include "Pipe.h"
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

namespace asem
{
class ReceiveServer
{
public:
    // Audio planar estereo; timestamp QPC en ns de la primera muestra. Se llama desde el hilo de salida.
    using AudioCallback = std::function<void(const float* const* planes, uint32_t frames, uint32_t rate, uint64_t tNs)>;

    ReceiveServer(std::string code, AudioCallback cb);
    ~ReceiveServer();
    static std::string makeCode(); // 8 hex aleatorios: es lo que el usuario compara entre OBS y el VST

    struct Snapshot { bool connected = false; RemoteStatus status; uint32_t sampleRate = 0; double ratio = 1; uint64_t rejected = 0; std::string code; bool listening = false; };
    Snapshot snapshot() const;

private:
    void serve();
    void session(PipeStream&);
    void output();
    RemoteStatus statusLocked() const;

    const std::string code;
    const AudioCallback callback;
    mutable std::mutex mutex;
    JitterBuffer jitter;
    uint64_t received = 0, consumed = 0, rejected = 0;
    bool connected = false;
    std::atomic<bool> listening { false };
    Handle stop;
    std::thread io, out;
};
} // namespace asem
