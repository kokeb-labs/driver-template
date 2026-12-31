// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The driver-template authors
/**
 * @file log_wrong_parameters.cpp
 * @brief Must NOT compile: a `Log` hook with the wrong parameters is a mistake, not "no hook".
 *
 * EXPECT: Log hook must be
 */
#include "mock_xmpl100.hpp"
#include "xmpl100.hpp"

class WrongHookPort : public xmpl100_test::MockPortBase<WrongHookPort> {
public:
  void DelayUs(uint32_t us) noexcept {
    (void)us;
  }
  void Log(const char* message) noexcept {
    (void)message;
  }
};

int main() {
  WrongHookPort port;
  xmpl100::XMPL100<WrongHookPort> sensor(port);
  return static_cast<int>(sensor.EnsureInitialized().error);
}
