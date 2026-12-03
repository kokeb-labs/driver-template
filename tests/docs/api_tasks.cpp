// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The driver-template authors
/**
 * @file api_tasks.cpp
 * @brief The API guide's examples, compiled by the host build (never run).
 */
#include <cstdio>

#include "my_port.hpp"
#include "xmpl100.hpp"

using Sensor = xmpl100::XMPL100<MyPort>;

// --8<-- [start:lifecycle]
xmpl100::Error BringUp(Sensor& sensor) {
  // The one entry point: starts the chip on the first call, then returns Ok with no I/O. After a
  // failure the next call starts again from the beginning.
  const auto r = sensor.EnsureInitialized();
  if (!r) {
    std::printf("XMPL100 init: %s\n", xmpl100::ToString(r.error));
  }
  return r.error;
}
// --8<-- [end:lifecycle]

// --8<-- [start:one-shot]
xmpl100::Result<float> SampleOnDemand(Sensor& sensor) {
  if (auto r = sensor.SetMode(xmpl100::Mode::OneShot); !r) {
    return xmpl100::Result<float>::Failure(r.error);
  }
  return sensor.MeasureOnceC(); // trigger, wait for DRDY, read
}
// --8<-- [end:one-shot]

// --8<-- [start:alerts]
xmpl100::Error ArmOverTemperature(Sensor& sensor) {
  xmpl100::Config c = sensor.GetConfig();
  c.alert_enable = true;
  c.alert_polarity = xmpl100::AlertPolarity::ActiveLow; // open-drain to an MCU interrupt
  c.alert_low_c = -20.0F;
  c.alert_high_c = 85.0F;
  return sensor.ApplyConfig(c).error; // InvalidArgument if low >= high
}
// --8<-- [end:alerts]

// --8<-- [start:errors]
const char* Describe(xmpl100::Error e) {
  switch (e) {
  case xmpl100::Error::Bus:
  case xmpl100::Error::NoDevice:
    return "no chip answers: check the supply, the bus wiring and the chip select";
  case xmpl100::Error::DeviceIdMismatch:
    return "another part answers: check the part fitted";
  case xmpl100::Error::DeviceFault:
    return "sensing element open or shorted: replace the part";
  case xmpl100::Error::Crc:
    return "signal integrity: lower the bus clock";
  default:
    return xmpl100::ToString(e);
  }
}
// --8<-- [end:errors]

// --8<-- [start:context]
void LogWhy(const Sensor& sensor, uint16_t& seen) {
  // No I/O: a copy of what the driver knew at its last failure. Log it only when it is new.
  const xmpl100::ErrorContext& c = sensor.LastErrorContext();
  if (c.sequence != seen) {
    seen = c.sequence;
    std::printf("error %u evidence %u at 0x%04X: read 0x%08lX, expected 0x%08lX (%u tries)\n",
                static_cast<unsigned>(c.error), static_cast<unsigned>(c.evidence),
                static_cast<unsigned>(c.where), static_cast<unsigned long>(c.observed),
                static_cast<unsigned long>(c.expected), static_cast<unsigned>(c.attempts));
  }
}
// --8<-- [end:context]

// --8<-- [start:deinit]
void PowerDown(Sensor& sensor) {
  if (auto r = sensor.Deinitialize(); !r) {
    std::printf("XMPL100 shutdown write failed: %s\n", xmpl100::ToString(r.error));
  }
}
// --8<-- [end:deinit]
