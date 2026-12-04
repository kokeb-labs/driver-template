// clang-format off: the table below must keep one row per line.
/**
 * @file xmpl100_spi_interface.hpp
 * @brief The SPI port of the XMPL100 driver: the CRTP base, its pin enums, the `SpiPort` concept
 * and the register framing.
 * @copyright Copyright (c) 2026 The driver-template authors. SPDX-License-Identifier: MIT
 *
 * @details
 * The driver never calls an SDK. It calls hooks on a class you derive from
 * `xmpl100::SpiInterface<Self>`:
 *
 * | Hook | Contract |
 * | --- | --- |
 * | `bool EnsureInitialized() noexcept` | Bring the bus up on the first call; `true` at once afterwards |
 * | `bool Transfer(const uint8_t* tx, uint8_t* rx, std::size_t len) noexcept` | One full-duplex transfer, CS low for all `len` bytes; `rx` may be `nullptr` |
 *
 * The port moves raw bytes: it never retries, never interprets the frame and never configures the
 * chip. What the chip needs from the bus is below as `constexpr` values (`kSpiMode` to
 * `kContinuousWord`, datasheet section 6.2); a port checks its settings against them with
 * `static_assert`. The optional hooks (`DelayUs`, `GpioSet`, `Log`) are described in `xmpl100.hpp`.
 */
// clang-format on
#ifndef XMPL100_SPI_INTERFACE_HPP
#define XMPL100_SPI_INTERFACE_HPP

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>

#include "xmpl100_detail.hpp"
#include "xmpl100_registers.hpp"
#include "xmpl100_types.hpp"

namespace xmpl100 {

/**
 * @name Bus requirements
 * What the XMPL100 needs from the SPI bus (datasheet section 6.2, Table 6-1). A port and a board
 * configuration check their settings against these with `static_assert` (handbook KB-CPP-123).
 * @{
 */
/// SPI mode the driver is tested with: CPOL 0, CPHA 0. The chip also accepts mode 3.
inline constexpr uint8_t kSpiMode = 0;
/// Each byte is clocked most significant bit first.
inline constexpr bool kMsbFirst = true;
/// Highest SCK frequency, f_SCK max.
inline constexpr uint32_t kMaxClockHz = 10'000'000;
/// Shortest time CS stays high between two transfers, t_CSH.
inline constexpr uint32_t kMinCsHighNs = 50;
/// CS low to the first SCK edge, t_CSS.
inline constexpr uint32_t kCsSetupNs = 20;
/// Last SCK edge to CS high, t_CSHD.
inline constexpr uint32_t kCsHoldNs = 20;
/// `false`: the chip accepts idle SCK time between the bytes of one transfer.
inline constexpr bool kContinuousWord = false;
/** @} */

/**
 * @brief Control pins the port may drive through the optional `GpioSet()` hook.
 *
 * The port drives each pin to INACTIVE before it enables the pin's output and before the first
 * transfer (handbook KB-HW-018), so the chip never sees a reset pulse it did not ask for.
 */
enum class CtrlPin : uint8_t {
  Reset = 0, ///< RESET_N, active low on the package pin; idles high (INACTIVE). ACTIVE holds the
             ///< chip in reset.
};

/** @brief Logical level of a control pin; the port maps it to the physical polarity. */
enum class GpioSignal : uint8_t {
  INACTIVE = 0, ///< The pin function is deasserted.
  ACTIVE = 1,   ///< The pin function is asserted.
};

/**
 * @brief CRTP base of the platform SPI port.
 *
 * Derive `class MyPort : public xmpl100::SpiInterface<MyPort>` and implement the hooks in this
 * file's description. The base declares no hook itself (a forwarding hook would turn a missing
 * override into infinite recursion) and no data; the driver checks your class with the `SpiPort`
 * concept, so a missing or misdeclared hook is a compile error that names it.
 *
 * @tparam Derived Your port class.
 */
template <typename Derived>
class SpiInterface {
public:
  /** @brief Ports are not copied: the driver holds a reference. */
  SpiInterface(const SpiInterface&) = delete;
  /** @brief Ports are not copied: the driver holds a reference. */
  SpiInterface& operator=(const SpiInterface&) = delete;

protected:
  /** @brief Only the derived port is constructed. */
  SpiInterface() noexcept = default;
  /** @brief Destroyed through the derived port only. */
  ~SpiInterface() noexcept = default;
};

/**
 * @brief Satisfied by a class that derives from `SpiInterface<Port>` and implements the required
 * hooks with exactly the types above, `noexcept` and returning `bool`.
 *
 * Each hook's address is matched with `detail::ExactHook`, which takes a member function of exactly
 * the signature and converts no value: a hook declared with a narrower length (`uint16_t len`) or
 * without `noexcept` does not satisfy the concept, instead of truncating every transfer silently
 * (KB-CPP20-006).
 *
 * @tparam Port The port class.
 */
template <typename Port>
concept SpiPort = std::derived_from<Port, SpiInterface<Port>> && requires {
  detail::ExactHook<Port, bool() noexcept>::Take(&Port::EnsureInitialized);
  detail::ExactHook<Port, bool(const uint8_t*, uint8_t*, std::size_t) noexcept>::Take(
      &Port::Transfer);
};

namespace detail {

/// First-byte flag of a read frame (datasheet 6.2.1: bit 7 = 1 read, 0 write; bits 6..0 address).
inline constexpr uint8_t kReadFlag = 0x80;
/// Address bits of the first byte.
inline constexpr uint8_t kAddressMask = 0x7F;
/// Longest register burst the driver issues, in data bytes.
inline constexpr std::size_t kMaxBurst = 4;
/// What the host clocks out on SDI during the data bytes of a read; the chip ignores it
/// (section 6.2.1). Neither 0x00 nor 0xFF, so a looped line (MISO tied to MOSI, a deaf SDI) reads
/// back as this byte and `detail::LinePattern` tells it from a stuck line.
inline constexpr uint8_t kReadFill = 0x3C;
// What the fill buys: it is not the chip ID, it sets reserved STATUS bits (a looped STATUS read is
// refused) and a looped temperature burst fails the CRC.
static_assert(kReadFill != kChipId);
static_assert((static_cast<uint32_t>(kReadFill) & reg::kStatusReserved) != 0U);
static_assert(reg::Crc8(std::array<uint8_t, 2>{kReadFill, kReadFill}) != kReadFill);

/// A burst size the register helpers accept: 1 to `kMaxBurst` bytes, checked at compile time.
template <std::size_t N>
concept BurstSize = (N >= 1U) && (N <= kMaxBurst);

/**
 * Register access over SPI: the framing of datasheet section 6.2, one transfer per access. Buffers
 * are spans (KB-CPP20-042): a fixed extent is checked at compile time, a dynamic one before the
 * first access (KB-CPP20-043). The port hook is the only pointer-and-length interface.
 */
template <SpiPort Port>
class RegisterBus {
public:
  explicit RegisterBus(Port& port) noexcept : port_(port) {}

  Port& GetPort() & noexcept {
    return port_;
  }

  /// Read `out.size()` consecutive registers from `reg`; the size is checked at compile time.
  template <std::size_t N>
    requires BurstSize<N>
  Error Read(uint8_t reg, std::span<uint8_t, N> out) noexcept {
    return Read(reg, std::span<uint8_t>{out});
  }

  /// Read `out.size()` consecutive registers from `reg`. `InvalidArgument` (nothing sent) for 0 or
  /// more than `kMaxBurst` bytes, `Bus` on a failed transfer. The data bytes clock out
  /// `kReadFill`.
  Error Read(uint8_t reg, std::span<uint8_t> out) noexcept {
    if (out.empty() || (out.size() > kMaxBurst)) {
      return failed(Error::InvalidArgument, Evidence::None);
    }
    std::array<uint8_t, 1U + kMaxBurst> tx{};
    std::array<uint8_t, 1U + kMaxBurst> rx{};
    tx.fill(kReadFill);
    tx[0] = static_cast<uint8_t>(static_cast<uint32_t>(kReadFlag) |
                                 (static_cast<uint32_t>(reg) & kAddressMask));
    const std::size_t count = out.size();
    if (!port_.Transfer(tx.data(), rx.data(), count + 1U)) {
      return failed(Error::Bus, Evidence::PortFailure);
    }
    for (std::size_t i = 0U; i < count; ++i) {
      out[i] = rx[1U + i];
    }
    return Error::Ok;
  }

  /// Write `data.size()` consecutive registers from `reg`; the size is checked at compile time.
  template <std::size_t N>
    requires BurstSize<N>
  Error Write(uint8_t reg, std::span<const uint8_t, N> data) noexcept {
    return Write(reg, std::span<const uint8_t>{data});
  }

  /// Write `data.size()` consecutive registers from `reg`. `InvalidArgument` (nothing sent) for 0
  /// or more than `kMaxBurst` bytes, `Bus` on a failed transfer.
  Error Write(uint8_t reg, std::span<const uint8_t> data) noexcept {
    if (data.empty() || (data.size() > kMaxBurst)) {
      return failed(Error::InvalidArgument, Evidence::None);
    }
    std::array<uint8_t, 1U + kMaxBurst> tx{};
    tx[0] = static_cast<uint8_t>(static_cast<uint32_t>(reg) & kAddressMask);
    const std::size_t count = data.size();
    for (std::size_t i = 0U; i < count; ++i) {
      tx[1U + i] = data[i];
    }
    if (!port_.Transfer(tx.data(), nullptr, count + 1U)) {
      return failed(Error::Bus, Evidence::PortFailure);
    }
    return Error::Ok;
  }

  /// Why the last failed access failed; written only on failure, so read it right after one.
  [[nodiscard]] const Reason& LastFailure() const noexcept {
    return failure_;
  }

private:
  /// Keep the reason of a failure and return its error. SPI reports no field: the port's `bool`
  /// is all it knows.
  Error failed(Error error, Evidence evidence) noexcept {
    failure_ = Reason{.evidence = evidence, .observed = 0U, .expected = 0U};
    return error;
  }

  Port& port_;
  Reason failure_{};
};

} // namespace detail

} // namespace xmpl100

#endif // XMPL100_SPI_INTERFACE_HPP
