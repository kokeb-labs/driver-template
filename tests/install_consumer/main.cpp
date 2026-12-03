// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The driver-template authors
/**
 * @file main.cpp
 * @brief Builds the driver from the installed package only: headers, version header and .ipp.
 */
#include <cstddef>
#include <cstdint>

#include "xmpl100.hpp"

namespace {

// A port that answers every read with 0: enough to instantiate the whole driver template.
class NullPort : public xmpl100::SpiInterface<NullPort> {
public:
  bool EnsureInitialized() noexcept {
    return true;
  }
  bool Transfer(const uint8_t* tx, uint8_t* rx, std::size_t len) noexcept {
    (void)tx;
    for (std::size_t i = 0; rx != nullptr && i < len; ++i) {
      rx[i] = 0;
    }
    return true;
  }
  void DelayUs(uint32_t us) noexcept {
    (void)us;
  }
};

} // namespace

int main() {
  NullPort port;
  xmpl100::XMPL100<NullPort> sensor(port);
  // CHIP_ID reads 0, a stuck-low line, so EnsureInitialized() must fail with NoDevice and say so in
  // the error context: proof the template compiled and ran.
  const auto r = sensor.EnsureInitialized();
  const bool line_low =
      sensor.LastErrorContext().evidence == static_cast<uint8_t>(xmpl100::Evidence::LineLow);
  return (r.error == xmpl100::Error::NoDevice && line_low && xmpl100::GetDriverVersion()[0] != '\0')
             ? 0
             : 1;
}
