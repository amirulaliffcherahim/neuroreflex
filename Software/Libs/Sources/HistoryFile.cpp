#include "HistoryFile.hpp"

#include <cstring>

namespace Rd
{

namespace
{
constexpr uint32_t kFnvOffset = 2166136261u;
constexpr uint32_t kFnvPrime  = 16777619u;

void put16(uint8_t*& p, uint16_t v)
{
    *p++ = static_cast<uint8_t>(v & 0xFF);
    *p++ = static_cast<uint8_t>(v >> 8);
}

void put32(uint8_t*& p, uint32_t v)
{
    *p++ = static_cast<uint8_t>(v & 0xFF);
    *p++ = static_cast<uint8_t>((v >> 8) & 0xFF);
    *p++ = static_cast<uint8_t>((v >> 16) & 0xFF);
    *p++ = static_cast<uint8_t>((v >> 24) & 0xFF);
}

uint16_t get16(const uint8_t*& p)
{
    const uint16_t v = static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
    p += 2;
    return v;
}

uint32_t get32(const uint8_t*& p)
{
    const uint32_t v = static_cast<uint32_t>(p[0]) |
                       (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) |
                       (static_cast<uint32_t>(p[3]) << 24);
    p += 4;
    return v;
}

bool migrateV1(const uint8_t* data, History& h)
{
    h = History{};
    const uint8_t* p = data + 4;
    const uint32_t count = get32(p);
    if (count > kMaxHistory) {
        return false;
    }
    h.count = static_cast<uint8_t>(count);
    for (uint32_t i = 0; i < count; ++i) {
        Entry e;
        e.medianMs = get16(p);
        e.lapsePct = *p++;
        e.state    = *p++;
        h.e[i]     = e;                         // delta/trials/lapses/early stay unknown
    }
    return validHistory(h);
}
} // namespace

uint32_t checksum(const uint8_t* data, uint32_t n)
{
    uint32_t h = kFnvOffset;
    for (uint32_t i = 0; i < n; ++i) {
        h ^= data[i];
        h *= kFnvPrime;
    }
    return h;
}

bool encodeFile(const History& h, uint8_t out[kFileBytes])
{
    if (!validHistory(h)) {
        return false;
    }
    uint8_t* p = out;
    *p++ = static_cast<uint8_t>(h.magic[0]);
    *p++ = static_cast<uint8_t>(h.magic[1]);
    *p++ = static_cast<uint8_t>(h.magic[2]);
    *p++ = static_cast<uint8_t>(h.magic[3]);
    *p++ = h.count;
    *p++ = h.drainedSlowerPct;
    *p++ = h.baselineStartIdx;
    *p++ = h.flags;
    for (uint32_t i = 0; i < kMaxHistory; ++i) {
        const Entry& e = h.e[i];
        put16(p, e.medianMs);
        *p++ = static_cast<uint8_t>(e.deltaPct);
        *p++ = e.lapsePct;
        *p++ = e.trials;
        *p++ = e.lapses;
        *p++ = e.falseStarts;
        *p++ = e.state;
    }
    put32(p, checksum(out, kFileBodyBytes));
    return true;
}

bool decodeFile(const uint8_t* data, uint32_t n, History& out)
{
    out = History{};
    if (data == nullptr) {
        return false;
    }

    if (n == kFileBytes && std::memcmp(data, "NRR2", 4) == 0) {
        const uint32_t want = checksum(data, kFileBodyBytes);
        const uint8_t* tail = data + kFileBodyBytes;
        const uint32_t got  = get32(tail);
        if (want != got) {
            return false;
        }
        History h;
        const uint8_t* p = data;
        h.magic[0] = static_cast<char>(*p++);
        h.magic[1] = static_cast<char>(*p++);
        h.magic[2] = static_cast<char>(*p++);
        h.magic[3] = static_cast<char>(*p++);
        h.count            = *p++;
        h.drainedSlowerPct = *p++;
        h.baselineStartIdx = *p++;
        h.flags            = *p++;
        for (uint32_t i = 0; i < kMaxHistory; ++i) {
            Entry e;
            e.medianMs    = get16(p);
            e.deltaPct    = static_cast<int8_t>(*p++);
            e.lapsePct    = *p++;
            e.trials      = *p++;
            e.lapses      = *p++;
            e.falseStarts = *p++;
            e.state       = *p++;
            h.e[i]        = e;
        }
        if (!validHistory(h)) {
            return false;
        }
        out = h;
        return true;
    }

    if (n == kFileV1Bytes && std::memcmp(data, "NRR1", 4) == 0) {
        History h;
        if (!migrateV1(data, h)) {
            return false;
        }
        out = h;
        return true;
    }

    return false;
}

} // namespace Rd
