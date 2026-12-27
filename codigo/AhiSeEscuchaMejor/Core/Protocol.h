#pragma once
// Protocolo local AHI SE ESCUCHA MEJOR? v1. Little-endian, campo por campo (nunca se copia un struct nativo).
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace asem
{
constexpr uint32_t kMagic = 0x4D455341; // "ASEM"
constexpr uint16_t kVersion = 1, kHeaderLen = 64, kFormatFloat32 = 1, kChannels = 2;
constexpr uint32_t kMaxPacketFrames = 256;
constexpr uint32_t kMaxPayload = kMaxPacketFrames * kChannels * 4;
constexpr uint32_t kMinRate = 8000, kMaxRate = 384000;
constexpr uint32_t kMinTargetMs = 10, kMaxTargetMs = 100;

enum class Kind : uint16_t { Hello = 1, Ack, Audio, Status, Stop, Error };
enum Flags : uint16_t { kDiscontinuity = 1 };
enum class WireError : uint32_t { None = 0, BadMessage = 1, BadVersion = 2, BadFormat = 3, Timeout = 4 };

using SessionId = std::array<uint8_t, 16>;

struct Header
{
    Kind kind = Kind::Status;
    uint16_t version = kVersion, flags = 0;
    uint32_t payloadLen = 0;
    SessionId session {};
    uint64_t sequence = 0, timestampNs = 0;
    uint32_t sampleRate = 0;
    uint16_t channels = kChannels, format = kFormatFloat32;
    uint32_t frames = 0, hostBlock = 0;
};

// Lo que el receptor confirma. Sin esto el emisor nunca muestra "enviando".
struct RemoteStatus
{
    uint64_t framesReceived = 0, framesConsumed = 0, underruns = 0, framesDropped = 0;
    uint64_t delayUs = 0;  // captura en el VST -> entrega al destino; 0 = sin medicion
    uint64_t bufferUs = 0; // ocupacion filtrada
};

template <typename T> void put(uint8_t*& p, T v)
{
    for (size_t i = 0; i < sizeof(T); ++i) *p++ = uint8_t(uint64_t(v) >> (8 * i));
}
template <typename T> T get(const uint8_t*& p)
{
    uint64_t v = 0;
    for (size_t i = 0; i < sizeof(T); ++i) v |= uint64_t(*p++) << (8 * i);
    return T(v);
}

inline void appendMessage(std::vector<uint8_t>& out, Header h, const void* payload, uint32_t len)
{
    const auto at = out.size();
    out.resize(at + kHeaderLen + len);
    auto* p = out.data() + at;
    put(p, kMagic); put(p, h.version); put(p, uint16_t(h.kind)); put(p, kHeaderLen); put(p, h.flags); put(p, len);
    std::memcpy(p, h.session.data(), 16); p += 16;
    put(p, h.sequence); put(p, h.timestampNs); put(p, h.sampleRate); put(p, h.channels); put(p, h.format);
    put(p, h.frames); put(p, h.hostBlock);
    if (len != 0) std::memcpy(p, payload, len); // float32 LE: x64 es little-endian
}

enum class Parse { NeedMore, Ok, Bad, BadVersion };

// Valida todo antes de que alguien use el contenido.
inline Parse parseMessage(const uint8_t* data, size_t size, Header& h)
{
    if (size < 4) return Parse::NeedMore;
    auto* p = data;
    if (get<uint32_t>(p) != kMagic) return Parse::Bad;
    if (size < kHeaderLen) return Parse::NeedMore;
    h.version = get<uint16_t>(p);
    if (h.version != kVersion) return Parse::BadVersion;
    const auto kind = get<uint16_t>(p);
    const auto headerLen = get<uint16_t>(p);
    h.flags = get<uint16_t>(p);
    h.payloadLen = get<uint32_t>(p);
    std::memcpy(h.session.data(), p, 16); p += 16;
    h.sequence = get<uint64_t>(p); h.timestampNs = get<uint64_t>(p);
    h.sampleRate = get<uint32_t>(p); h.channels = get<uint16_t>(p); h.format = get<uint16_t>(p);
    h.frames = get<uint32_t>(p); h.hostBlock = get<uint32_t>(p);

    if (kind < 1 || kind > uint16_t(Kind::Error) || headerLen != kHeaderLen || h.payloadLen > kMaxPayload) return Parse::Bad;
    h.kind = Kind(kind);
    const bool carriesFormat = h.kind == Kind::Hello || h.kind == Kind::Audio;
    if (carriesFormat && (h.sampleRate < kMinRate || h.sampleRate > kMaxRate || h.channels != kChannels || h.format != kFormatFloat32))
        return Parse::Bad;
    switch (h.kind)
    {
        case Kind::Hello:  if (h.payloadLen != 4) return Parse::Bad; break;
        case Kind::Ack:    if (h.payloadLen > 64) return Parse::Bad; break;
        case Kind::Audio:
            if (h.frames == 0 || h.frames > kMaxPacketFrames || h.payloadLen != h.frames * kChannels * 4) return Parse::Bad;
            break;
        case Kind::Status: if (h.payloadLen != 0 && h.payloadLen != 48) return Parse::Bad; break;
        case Kind::Stop:   if (h.payloadLen != 0) return Parse::Bad; break;
        case Kind::Error:  if (h.payloadLen != 4) return Parse::Bad; break;
    }
    return size < size_t(kHeaderLen) + h.payloadLen ? Parse::NeedMore : Parse::Ok;
}

inline std::array<uint8_t, 48> encodeStatus(const RemoteStatus& s)
{
    std::array<uint8_t, 48> b; auto* p = b.data();
    for (auto v : { s.framesReceived, s.framesConsumed, s.underruns, s.framesDropped, s.delayUs, s.bufferUs }) put(p, v);
    return b;
}
inline RemoteStatus decodeStatus(const uint8_t* p)
{
    RemoteStatus s;
    for (auto* v : { &s.framesReceived, &s.framesConsumed, &s.underruns, &s.framesDropped, &s.delayUs, &s.bufferUs }) *v = get<uint64_t>(p);
    return s;
}
} // namespace asem
