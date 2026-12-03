/**
 * @file xmpl100_error_types.hpp
 * @brief The failure vocabulary every driver shares: `Evidence`, the 16-byte `ErrorContext` and the
 * pure helpers that classify a reply.
 * @copyright Copyright (c) 2026 The driver-template authors. SPDX-License-Identifier: MIT
 *
 * @details
 * A failed call returns an `Error` in its `Result`, as always. The driver also records, in the one
 * place a failure is built, *why* it concluded that error (`Evidence`), where (the datasheet's
 * register or command number) and the field it read against the field it expected. The record is
 * written only on failure, so a successful call costs nothing; it is read through the driver's
 * `LastErrorContext()`.
 *
 * The names and values here are the same in every driver, so one decoder reads them all. Nothing
 * here depends on the chip.
 */
#ifndef XMPL100_ERROR_TYPES_HPP
#define XMPL100_ERROR_TYPES_HPP

#include <cstdint>
#include <type_traits>

namespace xmpl100 {

/**
 * @addtogroup xmpl100_types
 * @{
 */

/**
 * @brief How the driver concluded a failure: the evidence behind the `Error`.
 *
 * The values are fixed and the same in every driver; new ones are only ever appended. Each comment
 * says what `ErrorContext::observed` and `ErrorContext::expected` hold for it.
 */
enum class Evidence : uint8_t {
  None = 0,        ///< No reply was involved: a caller mistake or a state error. 0 / 0.
  PortFailure = 1, ///< A port hook returned failure. The port's code, or 0 / 0.
  NoAck = 2,       ///< An address was not acknowledged (I2C NACK, CAN no ACK). Port code / 0.
  Silence = 3,     ///< No byte or frame arrived in the window. Bytes received / bytes wanted.
  LineLow = 4,     ///< An all-zero reply the anchor rules out. Raw reply / anchor.
  LineHigh = 5,    ///< An all-ones reply the anchor rules out. Raw reply / anchor.
  Loopback = 6,    ///< The reply equals what the host just sent. Raw reply / sent frame.
  Repeat = 7,      ///< Reads that must differ were equal. Value / value it had to leave.
  Checksum = 8,    ///< A CRC, sum or parity mismatch. Received / computed.
  Structure = 9,   ///< Sync, echo, length or reserved bits wrong. Field read / field required.
  Identity = 10,   ///< A valid, stable reply with another identity. ID read / ID expected.
  ReadBack = 11,   ///< A written value or commanded change was not read back. Read / written.
  Range = 12,      ///< A value outside the datasheet window, or a reserved code. Raw / limit.
  Unstable = 13,   ///< Reads that must agree did not. Last read / first read (or spread / limit).
  ChipStatus = 14, ///< The chip itself reported an error (fault or status bits). Status / 0.
  Wait = 15,       ///< A chip-side event never came (with `Error::Timeout`). Last status / mask.
};

/// `ErrorContext::where` when the failure concerns no register or command.
inline constexpr uint16_t kNoRegister = 0xFFFFU;

/**
 * @brief What the driver knew when it returned its last failure: 16 bytes, trivially copyable, no
 * padding, no unions, no bit-fields.
 *
 * Written only by the driver's failure helper, so it is untouched by a successful call; compare
 * `sequence` with the value you saw before to tell a new failure from an old one. kb-core keeps a
 * twin with the same layout, copied field by field.
 */
struct ErrorContext {
  uint32_t observed{0U}; ///< The field that decided it: ID, raw reply, CRC received, raw value.
  uint32_t expected{0U}; ///< What was due: ID, anchor, CRC computed, value written, limit.
  uint16_t where{kNoRegister}; ///< Datasheet register or command number; `kNoRegister` for none.
  uint16_t sequence{0U}; ///< +1 on every recorded failure; wraps and skips 0; 0 = never failed.
  uint8_t error{0U};     ///< The driver's `Error` value.
  uint8_t evidence{0U};  ///< The `Evidence` value.
  uint8_t attempts{0U};  ///< Transfers tried for this failure (1 = no repeat).
  uint8_t reserved{0U};  ///< Always 0.
};
static_assert(sizeof(ErrorContext) == 16U, "ErrorContext is 16 bytes, with no padding");
static_assert(std::is_trivially_copyable_v<ErrorContext> && std::is_standard_layout_v<ErrorContext>,
              "ErrorContext is plain data, copied field by field");

/** @} */

namespace detail {

/// Why a register-bus access failed, kept by the bus on its failure paths only and copied into
/// the driver's `ErrorContext`.
struct Reason {
  Evidence evidence{Evidence::None}; ///< How the bus concluded the failure.
  uint32_t observed{0U};             ///< The field read, or 0.
  uint32_t expected{0U};             ///< The field required, or 0.
};

/**
 * @brief The next failure sequence number: +1, wrapping from 0xFFFF to 1, so that 0 keeps meaning
 * "never failed".
 * @param sequence The current number.
 * @return The next one; never 0.
 */
[[nodiscard]] constexpr uint16_t NextSequence(uint16_t sequence) noexcept {
  const uint32_t next = (static_cast<uint32_t>(sequence) + 1U) & 0xFFFFU;
  return static_cast<uint16_t>((next == 0U) ? 1U : next);
}

/**
 * @brief The constant-line pattern a reply shows, if any: all zeros (a line stuck or pulled low),
 * all ones (floating with a pull-up, or stuck high), or exactly what the host sent (MISO looped to
 * MOSI, a deaf input).
 *
 * The result is evidence only where an anchor (a fixed ID, a CRC a constant line fails, fixed bits
 * of both polarities) rules the pattern out: 0x00 and 0xFF are legal values of many registers. Call
 * it after a check against the anchor failed, or to decide whether a legal but suspicious value
 * needs a confirming read.
 *
 * @param raw The reply.
 * @param sent What the host clocked out while the reply came in.
 * @param bits The width of the reply, 1 to 32.
 * @return `LineLow`, `LineHigh`, `Loopback`, or `None` for a reply no constant line produces.
 */
[[nodiscard]] constexpr Evidence LinePattern(uint32_t raw, uint32_t sent, uint32_t bits) noexcept {
  const uint32_t mask = (bits >= 32U) ? 0xFFFF'FFFFU : ((uint32_t{1} << (bits & 31U)) - 1U);
  const uint32_t reply = raw & mask;
  Evidence pattern = Evidence::None;
  if (reply == 0U) {
    pattern = Evidence::LineLow;
  } else if (reply == mask) {
    pattern = Evidence::LineHigh;
  } else if (reply == (sent & mask)) {
    pattern = Evidence::Loopback;
  } else {
    // A reply no constant line produces.
  }
  return pattern;
}

/**
 * @brief Whether an anchor read rejects both stuck lines in one read: it has a bit that must be 1
 * (a line stuck low fails it), a bit that must be 0 (a line stuck high fails it), and no bit is
 * both.
 *
 * Use it in `static_assert` next to the anchor's definition. An anchor with only must-be-0 bits
 * rejects stuck-high but passes stuck-low; the driver then documents its second proof.
 *
 * @param must_be_one The anchor's bits that read 1.
 * @param must_be_zero The anchor's bits that read 0.
 * @return true when the anchor has fixed bits of both polarities.
 */
[[nodiscard]] constexpr bool AnchorHasBothPolarities(uint32_t must_be_one,
                                                     uint32_t must_be_zero) noexcept {
  return (must_be_one != 0U) && (must_be_zero != 0U) && ((must_be_one & must_be_zero) == 0U);
}

// The helpers, proved at build time (KB-CPP20-012).
static_assert(NextSequence(0U) == 1U);
static_assert(NextSequence(1U) == 2U);
static_assert(NextSequence(0xFFFFU) == 1U);
static_assert(LinePattern(0x00U, 0x3CU, 8U) == Evidence::LineLow);
static_assert(LinePattern(0xFFU, 0x3CU, 8U) == Evidence::LineHigh);
static_assert(LinePattern(0x3CU, 0x3CU, 8U) == Evidence::Loopback);
static_assert(LinePattern(0xA1U, 0x3CU, 8U) == Evidence::None);
static_assert(LinePattern(0xFF00U, 0x3CU, 8U) == Evidence::LineLow); // bits above the width ignored
static_assert(LinePattern(0xFFFF'FFFFU, 0U, 32U) == Evidence::LineHigh);
static_assert(AnchorHasBothPolarities(0x30U, 0xCFU));
static_assert(!AnchorHasBothPolarities(0U, 0x03U));
static_assert(!AnchorHasBothPolarities(0x01U, 0U));
static_assert(!AnchorHasBothPolarities(0x03U, 0x01U));

} // namespace detail

} // namespace xmpl100

#endif // XMPL100_ERROR_TYPES_HPP
