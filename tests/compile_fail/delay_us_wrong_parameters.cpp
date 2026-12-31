// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The driver-template authors
/**
 * @file delay_us_wrong_parameters.cpp
 * @brief Must NOT compile: a `DelayUs` hook with the wrong parameters is a mistake, not "no hook".
 *
 * EXPECT: DelayUs hook must be
 */
#include "mock_xmpl100.hpp"
#include "xmpl100.hpp"

class WrongHookPort : public xmpl100_test::MockPortBase<WrongHookPort> {
public:
  void DelayUs() noexcept {}
};

int main() {
  WrongHookPort port;
  xmpl100::XMPL100<WrongHookPort> sensor(port);
  return static_cast<int>(sensor.EnsureInitialized().error);
}
