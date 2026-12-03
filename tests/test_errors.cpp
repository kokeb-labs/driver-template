// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The driver-template authors
/**
 * @file test_errors.cpp
 * @brief The `Error` enum follows the standard, and its values are returned by real calls.
 *
 * - The base set (0 to 12) has the names and values every driver shares; 13 to 15 are reserved for
 *   it. The `Evidence` values are fixed the same way.
 * - Every chip-specific value (16 and up) MUST be returned by some call: the enumerators are found
 *   through `ToString()` (-Wswitch keeps it complete), so a new value fails this test until a
 *   scenario below produces it.
 * - Base values MAY go unreturned; `kRequireEveryBaseValue` says whether this driver returns them
 *   all (the XMPL100 does). Set it to false, and list the unreturned ones on the API guide, for a
 *   chip without, say, a CRC.
 */
#include <array>
#include <cstring>

#include "mock_xmpl100.hpp"
#include "test_harness.hpp"
#include "xmpl100.hpp"

using xmpl100::Error;
using xmpl100_test::FullPort;
using xmpl100_test::MinimalPort;

static_assert(static_cast<int>(Error::Ok) == 0 && static_cast<int>(Error::NotInitialized) == 1 &&
                  static_cast<int>(Error::InvalidArgument) == 2 &&
                  static_cast<int>(Error::Bus) == 3 && static_cast<int>(Error::Timeout) == 4 &&
                  static_cast<int>(Error::DeviceIdMismatch) == 5 &&
                  static_cast<int>(Error::Crc) == 6 && static_cast<int>(Error::Busy) == 7 &&
                  static_cast<int>(Error::DeviceFault) == 8 &&
                  static_cast<int>(Error::Unsupported) == 9 &&
                  static_cast<int>(Error::NoDevice) == 10 &&
                  static_cast<int>(Error::InvalidReply) == 11 &&
                  static_cast<int>(Error::OutOfRange) == 12,
              "the base Error set has fixed values (handbook, Standards > Driver)");

using xmpl100::Evidence;
static_assert(
    static_cast<int>(Evidence::None) == 0 && static_cast<int>(Evidence::PortFailure) == 1 &&
        static_cast<int>(Evidence::NoAck) == 2 && static_cast<int>(Evidence::Silence) == 3 &&
        static_cast<int>(Evidence::LineLow) == 4 && static_cast<int>(Evidence::LineHigh) == 5 &&
        static_cast<int>(Evidence::Loopback) == 6 && static_cast<int>(Evidence::Repeat) == 7 &&
        static_cast<int>(Evidence::Checksum) == 8 && static_cast<int>(Evidence::Structure) == 9 &&
        static_cast<int>(Evidence::Identity) == 10 && static_cast<int>(Evidence::ReadBack) == 11 &&
        static_cast<int>(Evidence::Range) == 12 && static_cast<int>(Evidence::Unstable) == 13 &&
        static_cast<int>(Evidence::ChipStatus) == 14 && static_cast<int>(Evidence::Wait) == 15,
    "the Evidence values are fixed and the same in every driver");
static_assert(sizeof(xmpl100::ErrorContext) == 16U && xmpl100::kNoRegister == 0xFFFFU,
              "the error context is the shared 16-byte record");

namespace {

constexpr bool kRequireEveryBaseValue = true;
constexpr int kFirstChipSpecific = 16;

// Which Error values some scenario returned; written by Record() while the scenarios run.
std::array<bool, 256> g_seen{}; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

void Record(Error e) {
  g_seen[static_cast<uint8_t>(e)] = true;
}

void RunScenarios() {
  { // Ok and NotInitialized
    MinimalPort port;
    xmpl100::XMPL100<MinimalPort> s(port);
    Record(s.ReadTemperatureC().error);
    Record(s.EnsureInitialized().error);
  }
  { // InvalidArgument
    MinimalPort port;
    xmpl100::Config c{};
    c.conversion_timeout_ms = 0;
    xmpl100::XMPL100<MinimalPort> s(port, c);
    Record(s.EnsureInitialized().error);
  }
  { // Bus
    MinimalPort port;
    port.state.bus_up_ok = false;
    xmpl100::XMPL100<MinimalPort> s(port);
    Record(s.EnsureInitialized().error);
  }
  { // Timeout
    MinimalPort port;
    port.state.chip.reset_stuck = true;
    xmpl100::XMPL100<MinimalPort> s(port);
    Record(s.EnsureInitialized().error);
  }
  { // DeviceIdMismatch: the same other ID on both reads
    MinimalPort port;
    port.state.chip.chip_id = 0x5A;
    xmpl100::XMPL100<MinimalPort> s(port);
    Record(s.EnsureInitialized().error);
  }
  { // NoDevice: CHIP_ID reads a stuck-low line
    MinimalPort port;
    port.state.chip.chip_id = 0x00;
    xmpl100::XMPL100<MinimalPort> s(port);
    Record(s.EnsureInitialized().error);
  }
  { // InvalidReply: CHIP_ID differs between the two reads
    MinimalPort port;
    port.state.chip.chip_id = 0x5A;
    port.state.chip.chip_id_noise = 0x0F;
    xmpl100::XMPL100<MinimalPort> s(port);
    Record(s.EnsureInitialized().error);
  }
  { // OutOfRange: a result below what the chip can produce
    MinimalPort port;
    port.state.chip.temperature_counts = static_cast<int16_t>(-128 * 100); // -100 degC
    xmpl100::XMPL100<MinimalPort> s(port);
    if (s.EnsureInitialized().ok()) {
      Record(s.ReadTemperatureC().error);
    }
  }
  { // Crc
    MinimalPort port;
    port.state.chip.corrupt_crc = true;
    xmpl100::XMPL100<MinimalPort> s(port, xmpl100::HighAccuracyPreset());
    if (s.EnsureInitialized().ok()) {
      Record(s.ReadTemperatureC().error);
    }
  }
  { // Busy
    MinimalPort port;
    xmpl100::XMPL100<MinimalPort> s(port);
    if (s.EnsureInitialized().ok()) {
      Record(s.TriggerOneShot().error);
    }
  }
  { // DeviceFault
    MinimalPort port;
    port.state.chip.fault = true;
    xmpl100::XMPL100<MinimalPort> s(port);
    if (s.EnsureInitialized().ok()) {
      Record(s.ReadTemperatureC().error);
    }
  }
  { // Unsupported
    MinimalPort port;
    port.state.chip.rev_id = xmpl100::kRevisionA;
    xmpl100::XMPL100<MinimalPort> s(port, xmpl100::HighAccuracyPreset());
    Record(s.EnsureInitialized().error);
  }
  { // Unsupported, through the missing GpioSet hook
    MinimalPort port;
    xmpl100::XMPL100<MinimalPort> s(port);
    if (s.EnsureInitialized().ok()) {
      Record(s.HardwareReset().error);
    }
  }
  { // UnexpectedReset (chip-specific)
    MinimalPort port;
    xmpl100::XMPL100<MinimalPort> s(port);
    if (s.EnsureInitialized().ok()) {
      port.state.chip.PowerOn();
      Record(s.ReadTemperatureC().error);
    }
  }
}

} // namespace

TEST_CASE("Every chip-specific Error value is returned by some call") {
  RunScenarios();
  int enumerators = 0;
  for (int v = 0; v < 256; ++v) {
    const auto e = static_cast<Error>(v);
    if (std::strcmp(xmpl100::ToString(e), "Unknown") == 0) {
      continue;
    }
    ++enumerators;
    const bool required = v >= kFirstChipSpecific || kRequireEveryBaseValue;
    const bool seen = g_seen[static_cast<std::size_t>(v)];
    if (!seen) {
      std::printf("    %s: Error::%s is never returned\n", required ? "FAIL" : "note",
                  xmpl100::ToString(e));
    }
    CHECK(seen || !required);
    CHECK(v < 13 || v >= kFirstChipSpecific); // 13 to 15 are reserved for the base set
  }
  CHECK(enumerators >= 2);
}
