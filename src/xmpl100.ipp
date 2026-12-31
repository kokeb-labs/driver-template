/**
 * @file xmpl100.ipp
 * @brief XMPL100 driver implementation, included by `xmpl100.hpp`.
 * @copyright Copyright (c) 2026 The driver-template authors. SPDX-License-Identifier: MIT
 *
 * Section numbers refer to the XMPL100 datasheet.
 */
#ifndef XMPL100_IPP
#define XMPL100_IPP

namespace xmpl100 {

// -------------------------------------------------------------------------------------------------
// Lifecycle
// -------------------------------------------------------------------------------------------------

template <SpiPort Port>
Result<void> XMPL100<Port>::EnsureInitialized() noexcept {
  if (initialized_) {
    return Result<void>::Success();
  }
  if (auto r = initialize(); !r) {
    return r;
  }
  initialized_ = true;
  detail::Log(bus_.GetPort(), LogLevel::Info, "xmpl100: initialised");
  return Result<void>::Success();
}

template <SpiPort Port>
Result<void> XMPL100<Port>::initialize() noexcept {
  const Config config = config_;
  if (Validate(config) != Error::Ok) {
    return fail(Error::InvalidArgument, Evidence::None, kNoRegister, 0U, 0U,
                "xmpl100: invalid Config");
  }
  if (!bus_.GetPort().EnsureInitialized()) {
    return fail(Error::Bus, Evidence::PortFailure, kNoRegister, 0U, 0U,
                "xmpl100: the port could not bring the bus up");
  }
  // Hardware reset when the port drives RESET_N, else a soft reset.
  if constexpr (detail::HasGpioSet<Port>) {
    if (auto r = pulseResetPin(); !r) {
      return r;
    }
  }
  return resetAndConfigure(config, !detail::HasGpioSet<Port>);
}

template <SpiPort Port>
Result<void> XMPL100<Port>::Deinitialize() noexcept {
  if (!initialized_) {
    return Result<void>::Success();
  }
  initialized_ = false;
  Config shutdown = config_;
  shutdown.mode = Mode::Shutdown;
  return writeRegister(reg::kCtrl, detail::CtrlValue(shutdown, false));
}

template <SpiPort Port>
Result<void> XMPL100<Port>::SoftReset() noexcept {
  if (!initialized_) {
    return refuse(Error::NotInitialized);
  }
  initialized_ = false;
  if (auto r = resetAndConfigure(config_, true); !r) {
    return r;
  }
  initialized_ = true;
  return Result<void>::Success();
}

template <SpiPort Port>
Result<void> XMPL100<Port>::HardwareReset() noexcept {
  if (!initialized_) {
    return refuse(Error::NotInitialized);
  }
  if constexpr (!detail::HasGpioSet<Port>) {
    return refuse(Error::Unsupported);
  } else {
    initialized_ = false;
    if (auto r = pulseResetPin(); !r) {
      return r;
    }
    if (auto r = resetAndConfigure(config_, false); !r) {
      return r;
    }
    initialized_ = true;
    return Result<void>::Success();
  }
}

// -------------------------------------------------------------------------------------------------
// Configuration
// -------------------------------------------------------------------------------------------------

template <SpiPort Port>
Result<void> XMPL100<Port>::ApplyConfig(const Config& config) noexcept {
  if (Validate(config) != Error::Ok) {
    return refuse(Error::InvalidArgument);
  }
  if (!initialized_) {
    config_ = config; // applied by the first EnsureInitialized()
    return Result<void>::Success();
  }
  return writeConfigRegisters(config);
}

template <SpiPort Port>
Result<void> XMPL100<Port>::SetMode(Mode mode) noexcept {
  Config next = config_;
  next.mode = mode;
  return ApplyConfig(next);
}

template <SpiPort Port>
Result<void> XMPL100<Port>::SetAlertThresholdsC(float low_c, float high_c) noexcept {
  Config next = config_;
  next.alert_low_c = low_c;
  next.alert_high_c = high_c;
  return ApplyConfig(next);
}

// -------------------------------------------------------------------------------------------------
// Measurement
// -------------------------------------------------------------------------------------------------

template <SpiPort Port>
Result<Status> XMPL100<Port>::ReadStatus() noexcept {
  if (!initialized_) {
    return refuse<Status>(Error::NotInitialized);
  }
  const auto raw = readStatusByte();
  if (!raw) {
    return Result<Status>::Failure(raw.error);
  }
  return Result<Status>::Success(detail::DecodeStatus(raw.value));
}

template <SpiPort Port>
Result<int16_t> XMPL100<Port>::ReadRawTemperature() noexcept {
  const auto status = ReadStatus();
  if (!status) {
    return Result<int16_t>::Failure(status.error);
  }
  if (status.value.fault) {
    return fail<int16_t>(Error::DeviceFault, Evidence::ChipStatus, reg::kStatus, last_status_, 0U,
                         nullptr);
  }
  if (status.value.power_on_reset) {
    // The chip lost its configuration (brown-out): the result is from the reset defaults.
    initialized_ = false;
    return fail<int16_t>(Error::UnexpectedReset, Evidence::ChipStatus, reg::kStatus, last_status_,
                         0U, "xmpl100: unexpected reset");
  }
  // TEMP_MSB, TEMP_LSB and TEMP_CRC in one burst: the chip latches the pair on the first byte
  // (section 7.6).
  std::array<uint8_t, 3> bytes{};
  const auto burst = std::span{bytes};
  const Error e = config_.crc_enable ? bus_.Read(reg::kTempMsb, burst)
                                     : bus_.Read(reg::kTempMsb, burst.template first<2>());
  if (e != Error::Ok) {
    return busFailure<int16_t>(e, reg::kTempMsb);
  }
  return decodeTemperature(bytes);
}

template <SpiPort Port>
Result<float> XMPL100<Port>::ReadTemperatureC() noexcept {
  const auto raw = ReadRawTemperature();
  if (!raw) {
    return Result<float>::Failure(raw.error);
  }
  return Result<float>::Success(ToCelsius(raw.value, kTemperatureResolution));
}

template <SpiPort Port>
Result<void> XMPL100<Port>::TriggerOneShot() noexcept {
  if (!initialized_) {
    return refuse(Error::NotInitialized);
  }
  if (config_.mode == Mode::Continuous) {
    return refuse(Error::Busy);
  }
  const auto status = ReadStatus();
  if (!status) {
    return Result<void>::Failure(status.error);
  }
  if (status.value.busy) {
    return fail(Error::Busy, Evidence::ChipStatus, reg::kStatus, last_status_, 0U, nullptr);
  }
  Config one_shot = config_;
  one_shot.mode = Mode::OneShot;
  return writeRegister(reg::kCtrl, detail::CtrlValue(one_shot, true));
}

template <SpiPort Port>
Result<void> XMPL100<Port>::WaitDataReady() noexcept {
  using detail::operator""_u32;
  if (!initialized_) {
    return refuse(Error::NotInitialized);
  }
  // One poll per millisecond, timeout + 1 polls. The bound is the validated timeout, capped by the
  // same maximum, so the loop ends even for a configuration that bypassed Validate()
  // (KB-CPP20-058).
  const uint32_t timeout_ms = (config_.conversion_timeout_ms < kConversionTimeoutMaxMs)
                                  ? config_.conversion_timeout_ms
                                  : kConversionTimeoutMaxMs;
  const uint32_t polls = timeout_ms + 1U;
  // Named, not passed as a literal: the floor clang fails to link a consteval operator called
  // inside the argument list here.
  constexpr uint32_t kPollPeriodUs = 1000_u32;
  for (uint32_t poll = 0U; poll < polls; ++poll) {
    const auto status = ReadStatus();
    if (!status) {
      return Result<void>::Failure(status.error);
    }
    if (status.value.fault) {
      return fail(Error::DeviceFault, Evidence::ChipStatus, reg::kStatus, last_status_, 0U,
                  nullptr);
    }
    if (status.value.data_ready) {
      return Result<void>::Success();
    }
    detail::DelayUs(bus_.GetPort(), kPollPeriodUs);
  }
  // A line stuck low reads STATUS 0x00 for ever, like a conversion that never ends: confirm that
  // the chip answers before calling it a timeout (one CHIP_ID read, only on this path).
  if (auto r = checkIdentity(); !r) {
    return r;
  }
  return fail(Error::Timeout, Evidence::Wait, reg::kStatus, last_status_, reg::kStatusDrdy,
              nullptr);
}

template <SpiPort Port>
Result<uint8_t> XMPL100<Port>::ReadRegister(uint8_t address) noexcept {
  if (!initialized_) {
    return refuse<uint8_t>(Error::NotInitialized);
  }
  if (address > reg::kLastRegister) {
    return refuse<uint8_t>(Error::InvalidArgument);
  }
  return (address == reg::kStatus) ? readStatusByte() : readRegister(address);
}

template <SpiPort Port>
Result<float> XMPL100<Port>::MeasureOnceC() noexcept {
  if (auto r = TriggerOneShot(); !r) {
    return Result<float>::Failure(r.error);
  }
  if (auto r = WaitDataReady(); !r) {
    return Result<float>::Failure(r.error);
  }
  return ReadTemperatureC();
}

// -------------------------------------------------------------------------------------------------
// Private
// -------------------------------------------------------------------------------------------------

template <SpiPort Port>
Result<void> XMPL100<Port>::pulseResetPin() noexcept {
  // RESET_N low for at least t_RST_PW, then released (section 8.3).
  Port& port = bus_.GetPort();
  if constexpr (detail::HasGpioSet<Port>) {
    if (!port.GpioSet(CtrlPin::Reset, GpioSignal::ACTIVE)) {
      return fail(Error::Bus, Evidence::PortFailure, kNoRegister, 0U, 0U,
                  "xmpl100: RESET_N could not be asserted");
    }
    detail::DelayUs(port, kResetPulseMinUs);
    if (!port.GpioSet(CtrlPin::Reset, GpioSignal::INACTIVE)) {
      return fail(Error::Bus, Evidence::PortFailure, kNoRegister, 0U, 0U,
                  "xmpl100: RESET_N could not be released");
    }
    return waitResetDone();
  } else {
    return refuse(Error::Unsupported);
  }
}

template <SpiPort Port>
Result<void> XMPL100<Port>::resetAndConfigure(const Config& config, bool soft_reset) noexcept {
  // Soft reset unless RESET_N was just pulsed: the chip starts from its reset values (section 8.2).
  if (soft_reset) {
    if (auto r = writeRegister(reg::kCtrl, reg::kCtrlSoftReset); !r) {
      return passOn(r.error, "xmpl100: soft reset write failed");
    }
    if (auto r = waitResetDone(); !r) {
      return r;
    }
  }
  if (auto r = checkIdentity(); !r) {
    return passOn(r.error, "xmpl100: no valid CHIP_ID 0xA1");
  }
  const auto rev = readRegister(reg::kRevId);
  if (!rev) {
    return passOn(rev.error, "xmpl100: REV_ID read failed");
  }
  revision_ = rev.value;
  // Clear STATUS.POR, so that a later POR means an unexpected reset; the latch starts empty, since
  // this POR is the reset just made (and anything latched before the start is not news either).
  if (auto st = readStatusByte(); !st) {
    return passOn(st.error, "xmpl100: STATUS read failed");
  }
  latched_status_ = 0;
  if (auto r = writeConfigRegisters(config); !r) {
    return passOn(r.error, (r.error == Error::Unsupported) ? "xmpl100: CRC needs revision B silicon"
                                                           : "xmpl100: configuration write failed");
  }
  return Result<void>::Success();
}

template <SpiPort Port>
Result<void> XMPL100<Port>::waitResetDone() noexcept {
  // BUSY stays set for at most t_RST after a reset (section 8.2): wait it, then confirm.
  detail::DelayUs(bus_.GetPort(), kResetTimeMaxUs);
  for (uint32_t i = 0U; i < kResetPolls; ++i) {
    const auto status = readStatusByte();
    if (!status) {
      return passOn(status.error, "xmpl100: STATUS read failed during reset");
    }
    if ((static_cast<uint32_t>(status.value) & reg::kStatusBusy) == 0U) {
      return Result<void>::Success();
    }
    detail::DelayUs(bus_.GetPort(), kResetTimeMaxUs);
  }
  return fail(Error::Timeout, Evidence::Wait, reg::kStatus, last_status_, reg::kStatusBusy,
              "xmpl100: reset did not finish (STATUS.BUSY stuck)");
}

template <SpiPort Port>
Result<void> XMPL100<Port>::writeConfigRegisters(const Config& config) noexcept {
  if (config.crc_enable && (revision_ < kRevisionB)) {
    return refuse(Error::Unsupported);
  }
  // Shutdown while the thresholds and averaging change, so no result mixes old and new settings.
  Config idle = config;
  idle.mode = Mode::Shutdown;
  if (auto r = writeRegister(reg::kCtrl, detail::CtrlValue(idle, false)); !r) {
    return r;
  }
  // Every caller passes a configuration that passed Validate(), which keeps each value inside its
  // register, so each conversion succeeds.
  const auto high_counts = ToCounts(config.alert_high_c, kTemperatureResolution);
  const auto low_counts = ToCounts(config.alert_low_c, kTemperatureResolution);
  const auto offset_counts = ToCounts(config.offset_c, kOffsetResolution);
  // Two's complement counts as 16-bit words, widened unsigned before the shifts (Rule 7.0.5).
  const uint32_t high = static_cast<uint16_t>(high_counts.value);
  const uint32_t low = static_cast<uint16_t>(low_counts.value);
  const std::array<uint8_t, 4> thresholds = {
      static_cast<uint8_t>(high >> 8U), static_cast<uint8_t>(high & 0xFFU),
      static_cast<uint8_t>(low >> 8U), static_cast<uint8_t>(low & 0xFFU)};
  if (const Error e = bus_.Write(reg::kAlertHighMsb, std::span{thresholds}); e != Error::Ok) {
    return busFailure(e, reg::kAlertHighMsb);
  }
  const auto offset = static_cast<uint8_t>(offset_counts.value);
  if (auto r = writeRegister(reg::kOffset, offset); !r) {
    return r;
  }
  if (auto r = writeRegister(reg::kConfig, detail::ConfigValue(config)); !r) {
    return r;
  }
  if (auto r = writeRegister(reg::kCtrl, detail::CtrlValue(config, false)); !r) {
    return r;
  }
  config_ = config;
  return Result<void>::Success();
}

template <SpiPort Port>
Result<uint8_t> XMPL100<Port>::readRegister(uint8_t reg) noexcept {
  std::array<uint8_t, 1> value{};
  if (const Error e = bus_.Read(reg, std::span{value}); e != Error::Ok) {
    return busFailure<uint8_t>(e, reg);
  }
  return Result<uint8_t>::Success(value[0]);
}

template <SpiPort Port>
Result<uint8_t> XMPL100<Port>::readStatusByte() noexcept {
  // Every STATUS read goes through here: a read clears POR on the chip, so the driver keeps it.
  const auto status = readRegister(reg::kStatus);
  if (!status) {
    return status;
  }
  const auto bits = static_cast<uint32_t>(status.value);
  if ((bits & reg::kStatusReserved) != 0U) {
    // Bits 5..4 read 0 (section 7.3): all ones or the read fill echoed back is a dead or looped
    // line; any other reserved bit set is a corrupted reply. Neither is latched.
    const Evidence line = detail::LinePattern(bits, detail::kReadFill, 8U);
    if ((line == Evidence::LineHigh) || (line == Evidence::Loopback)) {
      const uint32_t anchor = (line == Evidence::Loopback) ? uint32_t{detail::kReadFill} : 0U;
      return fail<uint8_t>(Error::NoDevice, line, reg::kStatus, bits, anchor, nullptr);
    }
    return fail<uint8_t>(Error::InvalidReply, Evidence::Structure, reg::kStatus, bits, 0U, nullptr);
  }
  last_status_ = status.value;
  latched_status_ = static_cast<uint8_t>(static_cast<uint32_t>(latched_status_) |
                                         (bits & reg::kStatusClearOnRead));
  return status;
}

template <SpiPort Port>
Result<void> XMPL100<Port>::writeRegister(uint8_t reg, uint8_t value) noexcept {
  const std::array<uint8_t, 1> data{value};
  if (const Error e = bus_.Write(reg, std::span{data}); e != Error::Ok) {
    return busFailure(e, reg);
  }
  return Result<void>::Success();
}

template <SpiPort Port>
Result<void> XMPL100<Port>::checkIdentity() noexcept {
  // CHIP_ID is the anchor (section 7.2): 0xA1 has bits of both polarities and is not the read
  // fill, so a stuck, floating or looped line never passes it (reg::kAnchorMustBeOne/Zero).
  const auto first = readRegister(reg::kChipId);
  if (!first) {
    return Result<void>::Failure(first.error);
  }
  if (first.value == kChipId) {
    return Result<void>::Success();
  }
  const Evidence line = detail::LinePattern(first.value, detail::kReadFill, 8U);
  if (line != Evidence::None) {
    const uint32_t anchor = (line == Evidence::Loopback) ? detail::kReadFill : kChipId;
    return fail(Error::NoDevice, line, reg::kChipId, first.value, anchor, nullptr);
  }
  // Plain SPI has no integrity check: another part counts only when it answers the same twice; a
  // line with no pull rarely does (one extra read, only on this path).
  attempts_ = 2U;
  const auto second = readRegister(reg::kChipId);
  if (!second) {
    return Result<void>::Failure(second.error);
  }
  if (second.value != first.value) {
    return fail(Error::InvalidReply, Evidence::Unstable, reg::kChipId, second.value, first.value,
                nullptr);
  }
  return fail(Error::DeviceIdMismatch, Evidence::Identity, reg::kChipId, first.value, kChipId,
              nullptr);
}

template <SpiPort Port>
Result<int16_t> XMPL100<Port>::decodeTemperature(const std::array<uint8_t, 3>& bytes) noexcept {
  constexpr uint32_t kFill16 =
      (static_cast<uint32_t>(detail::kReadFill) << 8U) | static_cast<uint32_t>(detail::kReadFill);
  constexpr uint32_t kFill24 = (kFill16 << 8U) | static_cast<uint32_t>(detail::kReadFill);
  const uint32_t word = (static_cast<uint32_t>(bytes[0]) << 8U) | static_cast<uint32_t>(bytes[1]);
  if (config_.crc_enable) {
    // The CRC rules out a constant line, so the line patterns come first: a dead line is no
    // corrupted frame (line pattern before integrity).
    const uint32_t frame = (word << 8U) | static_cast<uint32_t>(bytes[2]);
    const uint32_t crc = reg::Crc8(std::span{bytes}.template first<2>());
    const Evidence line = detail::LinePattern(frame, kFill24, 24U);
    if (line != Evidence::None) {
      const uint32_t anchor = (line == Evidence::Loopback) ? kFill24 : crc;
      return fail<int16_t>(Error::NoDevice, line, reg::kTempMsb, frame, anchor, nullptr);
    }
    if (crc != static_cast<uint32_t>(bytes[2])) {
      return fail<int16_t>(Error::Crc, Evidence::Checksum, reg::kTempCrc, bytes[2], crc, nullptr);
    }
  } else if (detail::LinePattern(word, kFill16, 16U) != Evidence::None) {
    // 0x0000 (0 degC) and 0xFFFF (-1 count) are legal results, but also what a dead line reads:
    // confirm that the chip answers before returning one (one extra read, only on these values).
    if (auto r = checkIdentity(); !r) {
      return Result<int16_t>::Failure(r.error);
    }
  } else {
    // A value no constant line produces.
  }
  const auto counts = static_cast<int16_t>(static_cast<uint16_t>(word));
  const auto value = static_cast<int32_t>(counts);
  if ((value < kResultMinCounts) || (value > kResultMaxCounts)) {
    // Not a measurement: reported, never clamped (handbook KB-CPP-126).
    const int32_t limit = (value < kResultMinCounts) ? kResultMinCounts : kResultMaxCounts;
    return fail<int16_t>(Error::OutOfRange, Evidence::Range, reg::kTempMsb, word,
                         static_cast<uint16_t>(limit), nullptr);
  }
  return Result<int16_t>::Success(counts);
}

template <SpiPort Port>
template <typename T>
Result<T> XMPL100<Port>::fail(Error error, Evidence evidence, uint16_t where, uint32_t observed,
                              uint32_t expected, const char* message) noexcept {
  // The only writer of last_error_: one 16-byte record per failure, nothing on success.
  last_error_.observed = observed;
  last_error_.expected = expected;
  last_error_.where = where;
  last_error_.sequence = detail::NextSequence(last_error_.sequence);
  last_error_.error = detail::ToUnderlying(error);
  last_error_.evidence = detail::ToUnderlying(evidence);
  last_error_.attempts = attempts_;
  attempts_ = 1U;
  if (message != nullptr) {
    detail::Log(bus_.GetPort(), LogLevel::Error, message);
  }
  return Result<T>::Failure(error);
}

template <SpiPort Port>
template <typename T>
Result<T> XMPL100<Port>::refuse(Error error) noexcept {
  return fail<T>(error, Evidence::None, kNoRegister, 0U, 0U, nullptr);
}

template <SpiPort Port>
template <typename T>
Result<T> XMPL100<Port>::busFailure(Error error, uint8_t reg) noexcept {
  const detail::Reason why = bus_.LastFailure();
  return fail<T>(error, why.evidence, reg, why.observed, why.expected, nullptr);
}

template <SpiPort Port>
Result<void> XMPL100<Port>::passOn(Error error, const char* message) noexcept {
  detail::Log(bus_.GetPort(), LogLevel::Error, message);
  return Result<void>::Failure(error);
}

} // namespace xmpl100

#endif // XMPL100_IPP
