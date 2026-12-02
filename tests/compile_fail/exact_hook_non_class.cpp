// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The driver-template authors
/**
 * @file exact_hook_non_class.cpp
 * @brief Must NOT compile: `detail::ExactHook` matches hooks of a port class only, so a non-class
 * "port" is rejected by its constraint (handbook KB-CPP20-005).
 *
 * EXPECT: ExactHook
 */
#include "xmpl100_detail.hpp"

int main() {
  return sizeof(xmpl100::detail::ExactHook<int, bool() noexcept>*) > 0U ? 0 : 1;
}
