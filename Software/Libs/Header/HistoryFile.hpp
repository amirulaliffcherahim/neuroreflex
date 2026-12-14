/**
 ******************************************************************************
 * @file    HistoryFile.hpp
 * @brief   NRR2 flash image: 8-byte header + 14 x 8-byte entries + checksum.
 *
 * The format is explicit and little-endian, independent of compiler padding.
 * NRR1 files are migrated on read: fields they never stored become
 * kDeltaUnknown / kCountUnknown, so the screen can say "unknown" instead of
 * pretending the run had no lapses.
 ******************************************************************************
 */

#ifndef NR_HISTORY_FILE_HPP
#define NR_HISTORY_FILE_HPP

#include <cstdint>

#include "Readiness.hpp"

namespace Rd
{

/// NRR1: uint32 magic, uint32 count, 14 x 4-byte entries.
constexpr uint32_t kFileV1Bytes = 64;

/// NRR2: 120-byte body + 4-byte FNV-1a checksum.
constexpr uint32_t kFileBodyBytes = sizeof(History);
constexpr uint32_t kFileBytes     = kFileBodyBytes + 4;

/// FNV-1a over the body.
uint32_t checksum(const uint8_t* data, uint32_t n);

/// Serialise a valid history. False (and @p out untouched) if invalid.
bool encodeFile(const History& h, uint8_t out[kFileBytes]);

/// Parse NRR2 or migrate NRR1. Any truncation, bad checksum or bad field
/// leaves @p out as a clean default and returns false.
bool decodeFile(const uint8_t* data, uint32_t n, History& out);

} // namespace Rd

#endif
