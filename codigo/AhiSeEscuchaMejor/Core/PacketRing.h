#pragma once
// SPSC preasignado: el hilo de audio escribe, un worker lee. Sin locks, sin memoria dinamica en push/pop.
#include "Protocol.h"
#include <atomic>
#include <memory>

namespace asem
{
struct Packet
{
    uint64_t timestampNs;
    uint32_t frames, sampleRate, hostBlock;
    uint16_t flags;
    float audio[kMaxPacketFrames * kChannels];
};

class PacketRing
{
public:
    explicit PacketRing(uint32_t slotsPow2) : mask(slotsPow2 - 1), slots(new Packet[slotsPow2]()) {}

    Packet* beginWrite() noexcept
    {
        const auto w = head.load(std::memory_order_relaxed);
        return w - tail.load(std::memory_order_acquire) > mask ? nullptr : &slots[w & mask];
    }
    void endWrite() noexcept { head.store(head.load(std::memory_order_relaxed) + 1, std::memory_order_release); }

    const Packet* beginRead() noexcept
    {
        const auto r = tail.load(std::memory_order_relaxed);
        return r == head.load(std::memory_order_acquire) ? nullptr : &slots[r & mask];
    }
    void endRead() noexcept { tail.store(tail.load(std::memory_order_relaxed) + 1, std::memory_order_release); }
    void drain() noexcept { tail.store(head.load(std::memory_order_acquire), std::memory_order_release); }

private:
    const uint32_t mask;
    std::unique_ptr<Packet[]> slots;
    alignas(64) std::atomic<uint32_t> head { 0 };
    alignas(64) std::atomic<uint32_t> tail { 0 };
};
} // namespace asem
