// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The driver-template authors
/**
 * @file test_line_faults.cpp
 * @brief Replies a dead, floating or looped line produces are told from real ones, and every
 * failure leaves an error context that says why.
 *
 * - A constant reply is evidence only against an anchor: CHIP_ID 0xA1 (bits of both polarities),
 *   the CRC of a temperature burst, the reserved STATUS bits (must be 0).
 * - Floating high, stuck low and a looped line give `NoDevice` with `LineHigh`, `LineLow` or
 *   `Loopback`, at start-up and in the middle of a run, and the line patterns are checked before
 *   the CRC.
 * - A legal 0x0000 or 0xFFFF result is returned after one confirming CHIP_ID read, never refused.
 * - Another part is `DeviceIdMismatch` only when it answers the same twice; an unstable answer is
 *   `InvalidReply`.
 * - Every failure writes the context (error, evidence, register, observed, expected, attempts, a
 *   new sequence); a success leaves it untouched.
 */
#include <cstdint>

#include "mock_xmpl100.hpp"
#include "test_harness.hpp"
#include "xmpl100.hpp"

using xmpl100::Error;
using xmpl100::ErrorContext;
using xmpl100::Evidence;
using xmpl100_test::FullPort;
using xmpl100_test::Line;
using xmpl100_test::MinimalPort;
namespace reg = xmpl100::reg;

namespace {

/// The context names `error` and `evidence` at `where`.
void CheckContext(const ErrorContext& c, Error error, Evidence evidence, uint16_t where) {
  CHECK_EQ(c.error, static_cast<uint8_t>(error));
  CHECK_EQ(c.evidence, static_cast<uint8_t>(evidence));
  CHECK_EQ(c.where, where);
  CHECK_EQ(c.reserved, 0U);
}

xmpl100::Config WithCrc() {
  xmpl100::Config c{};
  c.crc_enable = true;
  return c;
}

/// The port's bus can loop MISO back to MOSI (the SPI mock); the other buses have no such fault.
template <typename State>
concept CanLoopBack = requires(State& state) { state.loopback_from = 0; };

} // namespace

TEST_CASE("No failure yet: the context is empty, sequence 0") {
  MinimalPort port;
  xmpl100::XMPL100<MinimalPort> sensor(port);
  const ErrorContext& c = sensor.LastErrorContext();
  CHECK_EQ(c.sequence, 0U);
  CHECK_EQ(c.where, xmpl100::kNoRegister);
  CHECK_EQ(c.error, 0U);
}

TEST_CASE("A floating-high line at start-up is NoDevice with LineHigh, never a wrong chip") {
  FullPort port;
  port.state.chip.line = Line::High;
  xmpl100::XMPL100<FullPort> sensor(port);
  const auto r = sensor.EnsureInitialized();
  CHECK_EQ(r.error, Error::NoDevice);
  // The first read after the reset is STATUS, whose reserved bits must read 0.
  const ErrorContext& c = sensor.LastErrorContext();
  CheckContext(c, Error::NoDevice, Evidence::LineHigh, reg::kStatus);
  CHECK_EQ(c.observed, 0xFFU);
  CHECK_EQ(c.expected, 0U);
  CHECK_EQ(c.sequence, 1U);
  CHECK_EQ(c.attempts, 1U);
}

TEST_CASE("A stuck-low line at start-up is NoDevice with LineLow at CHIP_ID") {
  MinimalPort port;
  port.state.chip.line = Line::Low;
  xmpl100::XMPL100<MinimalPort> sensor(port);
  const auto r = sensor.EnsureInitialized();
  CHECK_EQ(r.error, Error::NoDevice);
  const ErrorContext& c = sensor.LastErrorContext();
  CheckContext(c, Error::NoDevice, Evidence::LineLow, reg::kChipId);
  CHECK_EQ(c.observed, 0U);
  CHECK_EQ(c.expected, xmpl100::kChipId);
}

TEST_CASE("Another part answering the same ID twice is DeviceIdMismatch with both IDs") {
  MinimalPort port;
  port.state.chip.chip_id = 0x5A;
  xmpl100::XMPL100<MinimalPort> sensor(port);
  const auto r = sensor.EnsureInitialized();
  CHECK_EQ(r.error, Error::DeviceIdMismatch);
  const ErrorContext& c = sensor.LastErrorContext();
  CheckContext(c, Error::DeviceIdMismatch, Evidence::Identity, reg::kChipId);
  CHECK_EQ(c.observed, 0x5AU);
  CHECK_EQ(c.expected, xmpl100::kChipId);
  CHECK_EQ(c.attempts, 2U);
  CHECK_EQ(port.state.chip.chip_id_reads, 2);
}

TEST_CASE("A CHIP_ID that changes between two reads is InvalidReply, never a wrong part") {
  MinimalPort port;
  port.state.chip.chip_id = 0x5A;
  port.state.chip.chip_id_noise = 0x0F;
  xmpl100::XMPL100<MinimalPort> sensor(port);
  const auto r = sensor.EnsureInitialized();
  CHECK_EQ(r.error, Error::InvalidReply);
  const ErrorContext& c = sensor.LastErrorContext();
  CheckContext(c, Error::InvalidReply, Evidence::Unstable, reg::kChipId);
  CHECK_EQ(c.observed, 0x55U); // second read
  CHECK_EQ(c.expected, 0x5AU); // first read
  CHECK_EQ(c.attempts, 2U);
}

TEST_CASE("A failed second CHIP_ID read is Bus, counted as the second attempt") {
  int transfers = 0;
  {
    MinimalPort clean;
    clean.state.chip.chip_id = 0x5A;
    xmpl100::XMPL100<MinimalPort> sensor(clean);
    const auto r = sensor.EnsureInitialized();
    CHECK_EQ(r.error, Error::DeviceIdMismatch);
    transfers = clean.state.transfers;
  }
  MinimalPort port;
  port.state.chip.chip_id = 0x5A;
  port.state.fail_transfer = transfers - 1; // the repeated CHIP_ID read is the last transfer
  xmpl100::XMPL100<MinimalPort> sensor(port);
  const auto r = sensor.EnsureInitialized();
  CHECK_EQ(r.error, Error::Bus);
  const ErrorContext& c = sensor.LastErrorContext();
  CheckContext(c, Error::Bus, Evidence::PortFailure, reg::kChipId);
  CHECK_EQ(c.attempts, 2U);
}

TEST_CASE("A chip that goes silent mid-run is NoDevice with the line's evidence") {
  { // stuck low: STATUS 0x00 is legal, the result 0x0000 triggers the CHIP_ID confirmation
    MinimalPort port;
    xmpl100::XMPL100<MinimalPort> sensor(port);
    REQUIRE(sensor.EnsureInitialized().ok());
    port.state.chip.line = Line::Low;
    const auto r = sensor.ReadTemperatureC();
    CHECK_EQ(r.error, Error::NoDevice);
    CheckContext(sensor.LastErrorContext(), Error::NoDevice, Evidence::LineLow, reg::kChipId);
  }
  { // floating high: STATUS has its reserved bits set
    MinimalPort port;
    xmpl100::XMPL100<MinimalPort> sensor(port);
    REQUIRE(sensor.EnsureInitialized().ok());
    port.state.chip.line = Line::High;
    const auto r = sensor.ReadStatus();
    CHECK_EQ(r.error, Error::NoDevice);
    CheckContext(sensor.LastErrorContext(), Error::NoDevice, Evidence::LineHigh, reg::kStatus);
    CHECK(!sensor.GetLatchedStatus().power_on_reset); // a dead line is not latched
  }
  { // stuck low while waiting for a result: a dead line, not a timeout
    MinimalPort port;
    xmpl100::XMPL100<MinimalPort> sensor(port);
    REQUIRE(sensor.EnsureInitialized().ok());
    port.state.chip.line = Line::Low;
    const auto r = sensor.WaitDataReady();
    CHECK_EQ(r.error, Error::NoDevice);
    CheckContext(sensor.LastErrorContext(), Error::NoDevice, Evidence::LineLow, reg::kChipId);
  }
}

TEST_CASE("With CRC, a constant burst is NoDevice before the CRC is checked") {
  MinimalPort port;
  xmpl100::XMPL100<MinimalPort> sensor(port, WithCrc());
  REQUIRE(sensor.EnsureInitialized().ok());
  // Every read from now on is all zeros: STATUS 0x00 passes, the burst 00 00 00 fails the CRC
  // (0x81 for two zero bytes), but it is a dead line, not a corrupted frame.
  port.state.chip.line = Line::Low;
  const auto r = sensor.ReadRawTemperature();
  CHECK_EQ(r.error, Error::NoDevice);
  const ErrorContext& c = sensor.LastErrorContext();
  CheckContext(c, Error::NoDevice, Evidence::LineLow, reg::kTempMsb);
  CHECK_EQ(c.observed, 0U);
  CHECK_EQ(c.expected, 0x81U);
}

TEST_CASE("A corrupted CRC is Crc with the received and the computed CRC") {
  MinimalPort port;
  port.state.chip.temperature_counts = 0x3E80; // +125 degC: CRC 0x24
  port.state.chip.corrupt_crc = true;
  xmpl100::XMPL100<MinimalPort> sensor(port, WithCrc());
  REQUIRE(sensor.EnsureInitialized().ok());
  const auto r = sensor.ReadRawTemperature();
  CHECK_EQ(r.error, Error::Crc);
  const ErrorContext& c = sensor.LastErrorContext();
  CheckContext(c, Error::Crc, Evidence::Checksum, reg::kTempCrc);
  CHECK_EQ(c.observed, 0x24U ^ 0xFFU);
  CHECK_EQ(c.expected, 0x24U);
}

TEST_CASE("Legal results 0x0000 and 0xFFFF are returned after one confirming CHIP_ID read") {
  for (const int16_t counts : {int16_t{0}, int16_t{-1}}) {
    MinimalPort port;
    port.state.chip.temperature_counts = counts;
    xmpl100::XMPL100<MinimalPort> sensor(port);
    REQUIRE(sensor.EnsureInitialized().ok());
    const int id_reads = port.state.chip.chip_id_reads;
    const int transfers = port.state.transfers;
    const auto r = sensor.ReadRawTemperature();
    CHECK(r.ok());
    CHECK_EQ(r.value, counts);
    CHECK_EQ(port.state.chip.chip_id_reads, id_reads + 1);
    CHECK_EQ(port.state.transfers, transfers + 3); // STATUS, burst, CHIP_ID
  }
  // Any other value costs nothing extra.
  MinimalPort port;
  xmpl100::XMPL100<MinimalPort> sensor(port);
  REQUIRE(sensor.EnsureInitialized().ok());
  const int transfers = port.state.transfers;
  const auto r = sensor.ReadRawTemperature();
  CHECK(r.ok());
  CHECK_EQ(port.state.transfers, transfers + 2);
}

TEST_CASE("A result outside what the chip produces is OutOfRange, never clamped") {
  for (const int16_t counts : {int16_t{-128 * 100}, int16_t{128 * 200}}) {
    MinimalPort port;
    port.state.chip.temperature_counts = counts;
    xmpl100::XMPL100<MinimalPort> sensor(port);
    REQUIRE(sensor.EnsureInitialized().ok());
    const auto r = sensor.ReadRawTemperature();
    CHECK_EQ(r.error, Error::OutOfRange);
    CHECK_EQ(r.value, 0);
    const ErrorContext& c = sensor.LastErrorContext();
    CheckContext(c, Error::OutOfRange, Evidence::Range, reg::kTempMsb);
    CHECK_EQ(c.observed, static_cast<uint16_t>(counts));
    const int32_t limit = counts < 0 ? xmpl100::kResultMinCounts : xmpl100::kResultMaxCounts;
    CHECK_EQ(c.expected, static_cast<uint16_t>(limit));
  }
  // The limits themselves are results.
  MinimalPort port;
  port.state.chip.temperature_counts = static_cast<int16_t>(xmpl100::kResultMaxCounts);
  xmpl100::XMPL100<MinimalPort> sensor(port);
  REQUIRE(sensor.EnsureInitialized().ok());
  CHECK(sensor.ReadRawTemperature().ok());
  port.state.chip.temperature_counts = static_cast<int16_t>(xmpl100::kResultMinCounts);
  CHECK(sensor.ReadRawTemperature().ok());
}

TEST_CASE("A STATUS with a reserved bit set, but not all ones, is InvalidReply") {
  MinimalPort port;
  xmpl100::XMPL100<MinimalPort> sensor(port);
  REQUIRE(sensor.EnsureInitialized().ok());
  port.state.chip.status_noise = 0x10;
  const auto r = sensor.ReadStatus();
  CHECK_EQ(r.error, Error::InvalidReply);
  const ErrorContext& c = sensor.LastErrorContext();
  CheckContext(c, Error::InvalidReply, Evidence::Structure, reg::kStatus);
  CHECK_EQ(c.observed & reg::kStatusReserved, 0x10U);
}

TEST_CASE("Chip-reported states carry the STATUS byte; a timeout the awaited bit") {
  { // DeviceFault
    MinimalPort port;
    port.state.chip.fault = true;
    xmpl100::XMPL100<MinimalPort> sensor(port);
    REQUIRE(sensor.EnsureInitialized().ok());
    const auto r = sensor.ReadRawTemperature();
    CHECK_EQ(r.error, Error::DeviceFault);
    CheckContext(sensor.LastErrorContext(), Error::DeviceFault, Evidence::ChipStatus, reg::kStatus);
    CHECK((sensor.LastErrorContext().observed & reg::kStatusFault) != 0U);
  }
  { // Timeout of a conversion that never finishes, with the chip still answering
    MinimalPort port;
    xmpl100::Config c{};
    c.mode = xmpl100::Mode::OneShot;
    c.conversion_timeout_ms = 2;
    port.state.chip.conversion_stuck = true;
    xmpl100::XMPL100<MinimalPort> sensor(port, c);
    REQUIRE(sensor.EnsureInitialized().ok());
    REQUIRE(sensor.TriggerOneShot().ok());
    const auto r = sensor.WaitDataReady();
    CHECK_EQ(r.error, Error::Timeout);
    CheckContext(sensor.LastErrorContext(), Error::Timeout, Evidence::Wait, reg::kStatus);
    CHECK_EQ(sensor.LastErrorContext().expected, reg::kStatusDrdy);
  }
  { // A caller mistake carries no reply
    MinimalPort port;
    xmpl100::XMPL100<MinimalPort> sensor(port);
    const auto r = sensor.ReadStatus();
    CHECK_EQ(r.error, Error::NotInitialized);
    CheckContext(sensor.LastErrorContext(), Error::NotInitialized, Evidence::None,
                 xmpl100::kNoRegister);
  }
}

TEST_CASE("A success leaves the context untouched; the next failure moves the sequence") {
  MinimalPort port;
  xmpl100::XMPL100<MinimalPort> sensor(port);
  const auto refused = sensor.ReadStatus();
  CHECK_EQ(refused.error, Error::NotInitialized);
  const ErrorContext before = sensor.LastErrorContext();
  REQUIRE(sensor.EnsureInitialized().ok());
  REQUIRE(sensor.ReadTemperatureC().ok());
  REQUIRE(sensor.ReadStatus().ok());
  const ErrorContext& after = sensor.LastErrorContext();
  CHECK_EQ(after.sequence, before.sequence);
  CHECK_EQ(after.error, before.error);
  CHECK_EQ(after.evidence, before.evidence);
  CHECK_EQ(after.where, before.where);
  CHECK_EQ(after.observed, before.observed);
  CHECK_EQ(after.expected, before.expected);
  CHECK_EQ(after.attempts, before.attempts);
  port.state.chip.fault = true;
  const auto r = sensor.ReadRawTemperature();
  CHECK_EQ(r.error, Error::DeviceFault);
  CHECK_EQ(sensor.LastErrorContext().sequence, static_cast<uint16_t>(before.sequence + 1U));
}

namespace {

/// The looped-line cases, on a bus whose mock can loop MISO back (SPI).
template <typename Port>
void CheckLoopback() {
  if constexpr (CanLoopBack<xmpl100_test::MockBusState>) {
    { // looped from the start: the read fill comes back in STATUS, whose reserved bits it sets
      Port port;
      port.state.loopback_from = 0;
      xmpl100::XMPL100<Port> sensor(port);
      const auto r = sensor.EnsureInitialized();
      CHECK_EQ(r.error, Error::NoDevice);
      const ErrorContext& c = sensor.LastErrorContext();
      CheckContext(c, Error::NoDevice, Evidence::Loopback, reg::kStatus);
      CHECK_EQ(c.observed, xmpl100::detail::kReadFill);
      CHECK_EQ(c.expected, xmpl100::detail::kReadFill);
    }
    { // looped after STATUS, no CRC: the burst reads the fill, the confirming CHIP_ID read too
      Port port;
      xmpl100::XMPL100<Port> sensor(port);
      REQUIRE(sensor.EnsureInitialized().ok());
      port.state.loopback_from = port.state.transfers + 1;
      const auto r = sensor.ReadRawTemperature();
      CHECK_EQ(r.error, Error::NoDevice);
      CheckContext(sensor.LastErrorContext(), Error::NoDevice, Evidence::Loopback, reg::kChipId);
    }
    { // looped after STATUS, with CRC: the burst is the fill three times, refused before the CRC
      Port port;
      xmpl100::XMPL100<Port> sensor(port, WithCrc());
      REQUIRE(sensor.EnsureInitialized().ok());
      port.state.loopback_from = port.state.transfers + 1;
      const auto r = sensor.ReadRawTemperature();
      CHECK_EQ(r.error, Error::NoDevice);
      const ErrorContext& c = sensor.LastErrorContext();
      CheckContext(c, Error::NoDevice, Evidence::Loopback, reg::kTempMsb);
      CHECK_EQ(c.observed, 0x3C3C3CU);
      CHECK_EQ(c.expected, 0x3C3C3CU);
    }
  }
}

} // namespace

TEST_CASE("A looped-back line is NoDevice with Loopback, wherever it is first seen") {
  CheckLoopback<MinimalPort>();
}
