# Changelog

All notable changes to this repository are listed here. Versions follow [Semantic Versioning](https://semver.org/).
Entries under **Breaking** need source changes in code that used the affected API; any of them calls for a major
version bump (a minor bump before 1.0).

## [Unreleased]

### Fixed

- A port hook with the wrong parameters is now a compile error instead of being treated as absent.
- The host tests link again with the floor clang: `WaitDataReady()` names the poll period instead of passing a
  `consteval` literal in the argument list.

### Added

- **Error context and reply validity.** Three base `Error` values, the same in every driver: `NoDevice` (10, a
  stuck, floating or looped line the anchor rules out), `InvalidReply` (11) and `OutOfRange` (12); 13 to 15 are
  reserved. `inc/xmpl100_error_types.hpp` holds the shared vocabulary: `Evidence` (16 fixed values), the 16-byte
  trivially copyable `ErrorContext`, and the constexpr helpers `detail::LinePattern()` (all zeros, all ones, the
  reply equal to what was sent) and `detail::AnchorHasBothPolarities()`. `XMPL100::LastErrorContext()` returns what
  the driver knew at its last failure (evidence, register, observed and expected field, attempts, a sequence
  number); only the failure helper writes it, so a success costs nothing. The SPI read clocks out `kReadFill` (0x3C)
  so a looped line is told apart. The driver checks the line pattern before the CRC, confirms a legal 0x0000/0xFFFF
  result with one CHIP_ID read, and returns `DeviceIdMismatch` only for the same wrong ID twice. Tests in
  `tests/test_line_faults.cpp`; the scaffold gives every bus overlay the same vocabulary and accessor.
- **`tools/gen_decode.py`** writes `docs/decode.json` (the `Error` and `Evidence` names, the `ErrorContext` layout,
  the registers, the version) from the headers; the preflight and CI check it is current, and the `release` skill
  regenerates it and attaches it to the release.

- **CI path filter.** A `changes` job in `.github/workflows/ci.yml` lists the files a pull request changes. A pull
  request that touches only documentation (`docs/`, figure models, Markdown, `_config/mkdocs.yml`, `_config/Doxyfile`)
  runs only the docs and the repository checks; the host tests, quality, cross-compile, MISRA, C++ lint and ESP32 jobs
  are skipped. Workflows, tools, sources and everything else still run every job, and pushes to main, release
  branches and tags always run everything. The gate (`CI gate / gate`) allows those jobs to be skipped only when
  `changes` found a documentation-only pull request (its `skippable` output); any job that ran must pass.
- **Bus figures.** `docs/bus.md` ("On the bus") with a `timing` figure of the bus (`docs/model/bus-timing.timing.yml`,
  SPI here; the I2C and UART overlays ship their own, and the I2C overlay a `topology` figure of several devices by
  address). Every time and rate is a param citing the datasheet section and page; a number without a reference fails
  `kokeb-docs figures`. The skills and `docs/agent-context.md` say how to fill them. Needs ci-tools 1.27.0.

### Changed

- The ESP32 examples build with espidf-tools v1.1.0, which takes ESP-IDF v5.5.7 (Mbed TLS 3.6.8 security fixes) instead
  of the moving `release/v5.5`; the CI container has the same commit.
- **plan-driver skill: the driver stands on its own.** The plan no longer surveys kb-core or proposes
  concepts to it; section 5 lists what the driver asks of its own port and board instead.
- Links to the engineering standard point at the handbook (`https://kokeb-labs.github.io/handbook/`) instead of the
  `kokeb-labs/.github` repository. RD-03 in `docs/recurring-defects.md` states the reply-validity rules R1 to R7.

### Breaking

- A dead or floating bus at start-up is `NoDevice`, not `DeviceIdMismatch`; a STATUS byte with reserved bits set is
  `NoDevice` or `InvalidReply`; a result outside the chip's range is `OutOfRange`. The SPI read sends 0x3C instead of
  0x00 while it clocks the reply in.

### Fixed

- **Floor compilers.** The rate-helper test built its out-of-range enum values with `std::bit_cast`, which GCC 10
  and Clang 13 (the floors `driver.yml` promises) do not have, so the weekly floor-compiler run failed. It now uses
  a small `std::memcpy` helper, which every supported compiler has.
- The docs publish runs only on main and on `v*` tags: a scaffolded repository's `deploy` was `true` on every push,
  so a push to a `release/*` branch failed the docs job ("publishes only from main or a tag"). Pull requests never
  publish, as before.
- The `publish-driver` skill tags the fetched public `main` instead of `git pull --ff-only`, which fails in a clone
  whose local `main` has no upstream.

### Added

- **Weekly floor compilers.** `.github/workflows/weekly-floor-compilers.yml` (managed) builds and tests every Monday
  with the oldest compilers `language.compilers` promises, GCC 10 and Clang 13, in digest-pinned containers, by calling
  ci-tools `ru-floor-compilers.yml@v1`. It is the one scheduled workflow the trigger policy allows and must stay a bare
  call with `contents: read`. A failure means the driver uses something its declared floor does not have: fix the code
  or raise the declared floor. Needs ci-tools 1.23.0.
- **The header-only rule is lenient, and says so.** A public header that holds only templates, constants or inline
  types may be listed under `header_only` in `tools/layout.yml` with a one-line reason; a header with real logic
  still gets its own `src/<stem>.cpp`. The checker already worked this way; `check_layout.py`, `docs/agent-context.md`
  and the `new-driver-from-template` skill now state it.
- **Safety class in `driver.yml`.** A `safety: {class: passive | sensing | actuating}` block says what the chip path
  can do to the physical world. `tools/check_hardware.py` rejects any other value and notes a missing block (a driver
  not yet updated still passes). The block ships as `actuating`, the cautious start. The organisation page shows the
  class beside the hardware level. See the `hardware-validation` skill, section 4.
- **Language standard declared once.** `driver.yml` gains a `language:` block (`standard`, `profile`,
  `profile_version`, `misra`, `compilers`, `tested`, `effective_from`). `tools/check_language.py` (managed, with a
  `--selftest`, in the preflight and the repository checks) checks the block and every place that repeats the standard:
  `cxx_std_N` and `CMAKE_CXX_STANDARD`, clang-format `Standard`, `__cplusplus` assertions, `-std` flags and workflow
  `std` inputs (any standard in `tested`), the README badge and prose, the compiler floors; `--fix` rewrites them when
  the standard is raised. `scaffold.py --check-drift` reports a `driver.yml` without the block and `--fix` adds it. A
  driver without the block passes with a note. Needs no ci-tools release; the organisation registry
  (ci-tools `tools/standards/`) decides which profiles are accepted. See `docs/language-standard.md`.
- **Agent-ready template.** `docs/agent-context.md` is the page agents read first (`CLAUDE.md` loads it with
  `AGENTS.md`): the flow with the skill for each step, the exact local checks and what passes, the file layout, naming,
  docs and diagram requirements, standing rules, known pitfalls with their fixes, and when to stop and report. It is a
  managed file kept out of the site navigation.
- **Three skills.** `plan-driver` (run before the scaffold: new driver, extension or duplicate, the survey of the
  organisation's and comparable open-source drivers, the API shape, what to share through the shared layer, and the
  `placement.md` verdict `NEW`, `EXTEND:<driver>`, `DUPLICATE:<driver>` or `BLOCKED`), `publish-driver` (iterate
  privately, keep a local copy, publish one fresh clean commit into the public repository, scans, CI, Pages, then the
  release candidate; what only the owner may do) and `hardware-validation` (levels H0, H1 and H2, the evidence for each,
  the bench-rig document, the labels and the wording of candidates that are not hardware-verified).
- `driver.yml` gains `hardware: {level, rig, evidence, reviewed}` and the README a hardware badge (`H0` for a new
  driver); the labels `needs-hardware` and `hardware-verified`; `docs/testing.md` "On hardware" explains the levels.
- `tools/check_skills.py` (skills linked from the agent context, front matter, every `tools/...` file a skill names
  exists, relative links resolve), `tools/check_layout.py` (one source per header with the same stem, SDK includes only
  in `src/boundary/`, exceptions in `tools/layout.yml` with reasons) and `tools/check_hardware.py` (level, badge and
  rig document agree), each with a `--selftest`, in the preflight, the repository checks and the template self-test.
  A repository that has no `hardware` block is told so and treated as H0; the layout check reports every header of an
  existing driver that has no source of its own stem, so each lists it in `tools/layout.yml` with a reason or adds the
  source.
- The preflight fails when its clang-tidy step takes over 400 s (CI stops the lint job at 20 minutes).

- A chip-first README: the title, then what the chip is (`chip-summary`), the hero figure (`chip-hero`), What it
  does (`chip-capabilities`), Where it is used (`chip-uses`), Inside the chip (`chip-blocks`), Pins and wiring
  (pinout, `chip-wiring-typical`, the wiring table, `chip-frame-spi`, outline, chip card), Quick start, Driver coverage
  (`chip-coverage`, then the driver notes) and Documentation. The layering figure moves to the architecture page
  only. `docs/hardware.yml` gains the XMPL100's `overview`, `driver`, `capabilities` and `frames`; the adc and none
  scaffolds get their own capabilities and README in the same layout. Needs the ci-tools release with the chip-first
  README (ci-tools docs/readme-chip-first.md).
- `docs/recurring-defects.md` (the catalogue of defects that recurred across drivers), `docs/mechanization-policy.md`
  (where each class is caught and when it moves up), `docs/knowledge-index.md`, and the `review-round` skill. The
  review skills and the `safety-reviewer` agent are rewritten as checklists that cite the catalogue ids. The three pages
  are managed files (drift sync ships them to every driver) and sit outside the site navigation (`not_in_nav`).
- The `first-push` skill: the rehearsal, the independent review rounds and the evidence a new driver needs before its
  first push.
- `tools/preflight.sh --container` runs the whole preflight and the Linux-only gates (coverage with MC/DC, ASan and
  UBSan tests, libFuzzer) in `tools/ci-container`, an Ubuntu 24.04 image with the CI toolchain (GCC 14, clang 18,
  cppcheck 2.13, lizard, gcovr, Arm GCC, the docs theme). Only the MISRA scan and the ESP32 builds stay with CI.

- `tools/eval_order_check.py` and the `eval-order` preflight step (RD-34, a managed file): a test or fuzz call must not
  take a driver operation and a read of the state it changes as separate arguments; GCC on x86-64 evaluates them
  right to left, so the defect showed on one CI runner only.

### Changed

- The order for a new driver: private iteration, a fresh single commit pushed to the public repository, `main` green,
  Pages, and only then `v0.1.0-rc.N`; the final tag is the owner's. `first-push`, `release`, `new-driver-from-template`
  and `docs/repo-setup.md` section 6 say the same.
- `docs/repo-setup.md` uses a neutral placeholder for the repository topics.
- `scaffold.py --check-drift` reads a long `.kokeb/template.yml` value written as a folded block (`description: >-`)
  or as a quoted value continued with a trailing backslash (both used to stop it with a parse error).

### Fixed

- `tests/fuzz/fuzz_xmpl100.cpp` computes each result into a local before reading `sent()` (five cases).

### Breaking

- The exact port concepts match each hook's address with `detail::ExactHook<Port, Sig>` instead of probing it
  with `detail::Exactly<T>`, which needed an implicit conversion operator (MISRA C++:2023 Rule 15.1.3). A hook
  must be a member function, `const` or not, of exactly the documented signature; `detail::Exactly` is gone.
- `detail::kAlwaysFalse` takes a class type (`ClassType`) and `detail::EnumLast`, `ToUnderlying` and
  `IsEnumerator` an enumeration (`Enumeration`) (KB-CPP20-005), each pinned by a compile-fail test.
- The copyright holder is the repository's authors: `The <repo> authors` (`The driver-template authors` here)
  in `LICENSE`, every source header, `driver.yml` (new `authors` field) and the docs footer (`_config/mkdocs.yml`
  `copyright`). The scaffold's `--author` default is now `The <repo> authors`; `--author` still overrides it.
- I2C overlay: `kDefaultI2cAddress` is now `kI2cAddress` (handbook KB-CPP-123).
- Port concepts check each hook's exact signature and `noexcept` (handbook KB-CPP20-006): a hook with a narrower
  or different parameter type, or without `noexcept`, no longer satisfies `SpiPort` (and the I2C, UART, ADC and
  GPIO concepts). A misdeclared `DelayUs` or `Log` hook is now a compile error, as `GpioSet` already was.
- `Validate()` rejects `conversion_timeout_ms` above `kConversionTimeoutMaxMs` (10000, the Kconfig range), and
  `WaitDataReady()` is bounded by it: an unvalidated `UINT32_MAX` timeout used to make the poll loop endless.
- `reg::Crc8()` and the register bus helpers take `std::span` instead of a pointer and a length; the bus helpers
  also have fixed-extent overloads that check the burst size at compile time. `GetConfig()` is `&`-qualified
  (deleted on a temporary driver).

### Added

- `release` skill, section 5, and `docs/repo-setup.md`, sections 5 and 6 (with the `--org` flag the org tool
  needs): the order from a green `main` to the first release candidate and a public repository, how to tell an
  infrastructure failure (failed install or upload, a job that never got a runner, a full artifact quota, an API
  502) from a real one, that a re-run replays the reusable workflows' version it started with, and that tags are not
  moved to retry.
- `tools/preflight.sh`: every check CI runs that a workstation can run, in one command, with a list of what it
  skipped; the `verify` skill and AGENTS.md ask for it before every push. Scaffolded repositories keep it as a
  template-managed file.
- `hardware-lessons-review` rules 12a to 12d, 22 and 23: a device reset is detected and cached state is never
  written over it (a pending reset check holds back every value), a fault the chip clears itself still reaches
  the latch, a write the chip may have dropped is not Ok, no uncertainty refuses a switch-off, a frame with no
  integrity check never decides a state change alone, the model changes state on its own and offers both
  readings of an ambiguous datasheet, fuzz invariants are weakened rather than deleted, and an independent review
  comes before the first release. The `verify` skill notes the macOS libFuzzer link and coverage differences.
- CI job `MISRA` (`.github/workflows/ci-misra.yml`): the shared `ru-misra` workflow at level `high`, MISRA
  C++:2023 and the C++20 profile on traced host and Cortex-M builds, with `open_source_prerelease` until the
  repository is public. The clang-tidy `cppcoreguidelines-macro-usage` check allows `CONFIG_` macros, so the
  Kconfig headers carry no suppression.
- `detail::operator""_u8`, `_u16` and `_u32`: `consteval` literals of exactly `uint8_t`, `uint16_t` and
  `uint32_t`, for constant arguments (Rule 7.0.6); a value that does not fit does not compile.
- `tools/check_standalone.py`, run in the repository checks and kept in every scaffolded repository by the drift
  check: a repository names no other project, carries no dated history and gives its copyright to its authors.
  It also reports a private repository, a personal account outside `.github/CODEOWNERS` and a local path.
  `scaffold.py --selftest` runs it with `--strict` on the template and on every scaffolded case.
- The `misra-review` skill names no private repository: it uses a licensed copy of the standard and the
  maintainers' private notes only when the reviewer holds them, and the handbook's matrix otherwise.
- `AGENTS.md`: sections on reading and citing the datasheet, the standards, branches and pull requests (squash
  merge once green), the definition of done and the safety rules.
- Issue and PR templates ask for the board, MCU and port in one free-text field.
- The handbook's C++20 profile in the template (KB-CPP20-001 to 058):
  - a strict-dialect build: `CMAKE_CXX_EXTENSIONS OFF` in the root, `tests/`, `examples/host/` and the install
    consumer, `-pedantic-errors` and the C++20 deprecation warnings as errors, and `xmpl100_header_checks`, one
    generated translation unit per public header asserting `__cplusplus == 202002L`, built by the host tests (GCC,
    Clang) and, through `xmpl100_optimised_build`, the Cortex-M cross-build. The ESP-IDF example compiles
    `main/xmpl100_cxx20_check.cpp` at `-std=c++20 -pedantic-errors` inside the ESP-IDF build, whose own dialect is
    newer;
  - `inc/xmpl100_detail.hpp`: `detail::Exactly<T>`, `kAlwaysFalse`, `ToUnderlying`, `IsEnumerator`/`EnumLast`
    and typed register fields `detail::Field`; named `Declares*`/`Has*` concepts for every optional hook;
  - `enum class [[nodiscard]] Error` in every overlay; masked shift counts in `SamplesPerResult()` and
    `PeriodUs()`; the register encoders and the STATUS decoder as free `constexpr` functions;
  - `Resolution` with `ToCounts()` (rejects NaN and out-of-range values) and `ToCelsius()`; `CheckedConfig`, a
    configuration checked at build time;
  - `static_assert`s: every preset valid, the reset `Config` encodes to the CTRL and CONFIG reset values, fields
    round-trip, the CRC-8 matches its check value, the threshold reset values convert both ways;
  - compile-fail tests for a narrowed hook parameter, a hook without `noexcept`, a `DelayUs(uint16_t)` and an
    invalid `CheckedConfig`; unit tests for the bounded timeout, the masked helpers, the conversions, the fields;
  - the standard library's assertions (`_GLIBCXX_ASSERTIONS`, libc++ hardening) in the tests and fuzzers.
- Review skills and an agent, shipped with every scaffolded repository: `cpp20-profile` (the KB-CPP20 guidelines
  with the check for each), `misra-review` (the pinned handbook's MISRA C++:2023 matrix, numbers only, deviations
  the handbook's way), `hardware-lessons-review` (drivers: the rules learnt on hardware), and
  `.claude/agents/safety-reviewer.md`, a read-only reviewer that runs them with `datasheet-conformance` and ranks
  findings by severity. `verify`, `add-driver-feature` and `new-driver-from-template` call them and run the
  strict-dialect build and the source checks. `.claude/agents/` is part of the template drift check.
- The source checks job runs the handbook at its C++20-profile commit; `_config/.clang-tidy` follows the
  handbook (`bugprone-dangling-handle` watches `std::span`; `modernize-use-std-format`/`-print` off).
- `docs/template.md`: the C++20 patterns the template uses and the ones a driver adopts when its chip needs them.

- Bus requirements as `constexpr` in the bus interface header (handbook KB-CPP-123): `kSpiMode`, `kMsbFirst`,
  `kMaxClockHz`, `kMinCsHighNs`, `kCsSetupNs`, `kCsHoldNs` and `kContinuousWord` for SPI; `kI2cAddress`,
  `kMaxClockHz` and `kRepeatedStart` for I2C; `kMaxBaudRate` and `kTurnaroundUs` for UART. Both example ports
  `static_assert` their settings against them, the ESP32 SPI port also checks its run-time clock and mode, and the
  Porting page lists them.
- Diagnostics (handbook KB-CPP-119, KB-CPP-129): `ReadRegister()` (one transfer, no retry), `GetLastStatusByte()`,
  and a latch for STATUS.POR fed by every STATUS read the driver makes, internal ones included
  (`GetLatchedStatus()`, `ClearLatchedStatus()`); the start-up empties it. The ADC and GPIO overlays get
  `ReadRawVoltageMv()` / `GetLastVoltageMv()` and `ReadRawOutput()` / `GetLastOutput()`.
- `tests/test_model.cpp`: the chip model's register map, reset values, timing and CRC-8 against the driver's, with
  `static_assert` (handbook KB-TST-030). The Testing page explains the pattern.
- A `Handbook source checks` job in `ci-repo-checks.yml`: the handbook's `checks/source_checks.py` (include guards,
  bus requirements, raw access) from a pinned handbook commit.
- The Porting page lists each control pin with its idle level; the port drives it there before it enables the
  output (handbook KB-HW-018). `docs/template.md` lists which handbook rules the example chip shows and which are
  the driver author's.

- Template drift check: the scaffold records the template commit and its arguments in `.kokeb/template.yml`, and
  `tools/scaffold.py --check-drift DIR [--fix]` scaffolds the template again with them and compares the files the
  template manages (workflows, `_config/` except `Kconfig`, skills, CMake helpers). A file that differs on purpose
  is listed under `local` with its reason. CI runs it as the `Template drift` job (ci-tools `ru-template-drift`,
  warning only), and the self-test checks that a fresh scaffold has no drift.
- `release.yml`: the `attest` job signs build provenance for every release file (ci-tools `ru-attest-release`); a
  private repository skips it.

### Changed

- The scaffold's default `--org` follows the kind: `kokeb-labs-drivers` for a driver, `kokeb-labs` for a library
  (the remote's owner still comes first). Every repository, docs-site and discussion link a driver gets is built
  from it; links to the standard, ci-tools, the handbook and the template stay in `kokeb-labs`.

- `hardware-lessons-review` rule 22: the model gives every open timing its own knob (each status flag its own
  delay), models a low-power mode the datasheet does not say accepts writes as dropping them, and a check is polled
  to its deadline before it counts as a refusal.
- `hardware-lessons-review` rule 12c: doubt a settling write clears stays "unverified" until the chip vouches
  for that write; with a sticky error flag already set, configuration changes are read back or stay in doubt, and
  a configuration write stops when its own reply first shows the error (a switch-off never does).
- `tools/preflight.sh`: clang-tidy lints every header on its own too, as CI does, and reads its file list into an
  array, so a repository path with a space no longer leaves the step linting nothing while reporting a pass; a
  clang-tidy run that cannot open or parse a file fails the step.
- `hardware-lessons-review` rule 12c: a switch-off goes first as a write that is stored whole or not at all, and
  switch-offs, releases and `Deinitialize()` are never refused because a reset report left the driver uninitialised.
- `hardware-lessons-review` rule 12c: a channel in doubt counts as on, for a "nothing changed" shortcut too; a
  refused switch-on in a group of unknown mode leaves the group off; a failed read-back keeps the channels in
  doubt. Rule 22: a fuzz invariant is skipped only for the call whose own fault the driver cannot see, and is
  checked again after a successful `EnsureInitialized()`.
- The code follows the first MISRA C++:2023 scan, in the driver and in every scaffold overlay: every switch over
  an enumeration ends with `default: break;` (Rule 9.4.2) and the tests build with `-Wswitch-enum`, so a new
  enumerator still warns; every `else if` chain ends with `else` (Rule 9.4.1); operands of a different precedence
  are parenthesised (Rule 8.0.1); narrow operands meet `U` constants or are widened to `uint32_t` first
  (Rule 7.0.5); constant arguments have their parameter's type (Rule 7.0.6); loop bounds are `const` locals
  (Rule 9.5.1); and the `.ipp` include of the umbrella header names deviation MD-CPP-009 (Rule 19.0.3).
  Behaviour is unchanged.
- Every header, generated ones and the scaffold's overlays included, has an `#ifndef` include guard named
  `<NAME>_<FILE_STEM>_<EXT>` instead of `#pragma once` (handbook KB-CPP-019, MISRA C++:2023 Rule 19.2.1). The
  scaffold renames the guards with the chip and the bus, and its self-test checks every guard of the template and
  of each scaffolded repository.
- `_config/.clang-tidy` follows the handbook's: `hicpp-signed-bitwise`, `readability-uppercase-literal-suffix`
  (L, LL, UL, ULL), `misc-no-recursion`, `misc-static-assert`, `misc-definitions-in-headers`,
  `misc-unconventional-assign-operator`, `hicpp-no-assembler`, `hicpp-multiway-paths-covered` and
  `fuchsia-virtual-inheritance` are on; the exemptions for union access (there are no unions), varargs (the `Log`
  hook takes a plain string) and `#pragma once` are gone. The host tests and the host example turn
  `cppcoreguidelines-pro-type-vararg` off in their own folders, for their `std::printf` output.
- Narrow unsigned operands are cast to `uint32_t` before `<<`, `~`, `|` and `^` (MISRA C++:2023 Rules 7.0.4,
  7.0.5), in the driver, the model, the tests and the overlays.
- `tests/mock_xmpl100.hpp` no longer includes `xmpl100_registers.hpp` or `xmpl100_types.hpp`: it carries its own
  register map, reset values, timing and CRC-8 (namespace `xmpl100_test::chip`) with datasheet sections. The UART
  overlay's bus mock uses the model's CRC.
- The ESP32 ports set RESET_N high, or SHDN_N low, before they enable the pin's output.

- No workflow has a `workflow_dispatch` trigger any more (ci-tools trigger policy): a manual run is a re-run. A
  dispatched run executes in the default branch's context and can write the cache that `main` restores. The ESP32
  build's `clean_build` input went with it; `gh cache delete --all` empties the caches when a clean build is wanted.

- CI runs fewer jobs, because a private repository is billed every job rounded up to a whole minute: host tests
  build GCC and Clang in one job; DCO, the org standard, Markdown and YAML lint, the handbook rules, template drift
  and cppcheck are steps of one `Repository checks` job (`ci-repo-checks.yml`, ci-tools `ru-repo-checks`), which
  replaces `ci-handbook.yml`, `ci-cpp-analysis.yml`, `ci-markdown-lint.yml` and `ci-yaml-lint.yml`; the
  cross-compile and host-quality checks use ci-tools 1.11's one-job layouts. No check is dropped, and the gate no
  longer needs `allow_skipped` (DCO passes with nothing to check outside a pull request).
- `AGENTS.md` states that extra read-back and verification are chosen per call with a `Verify` argument that
  defaults to `Verify::None` (handbook KB-ARCH-041).

### Fixed

- Scaffold, first run of a new driver: Markdown lines that a long description or datasheet URL pushed past
  markdownlint's 120 columns (`AGENTS.md`, `docs/hardware.md`, the `datasheet-conformance` skill, a library's
  `docs/index.md`) are wrapped at a space, whatever their length. `.kokeb/template.yml` records the template commit
  the repository was made from (the template commit whose tree equals the repository's first commit, from a template
  checkout or GitHub; marked as approximate or `unknown` when it cannot be matched), no longer the new repository's
  own first commit. Every scaffolded header passes clang-tidy alone: the I2C and UART mock bus headers include
  `mock_<name>.hpp`, the ADC model rounds with `std::lround`, the Kconfig headers use `#ifdef __has_include`, and
  the library's `MovingAverage` keeps its samples in a `std::array`. `--selftest` checks all three (markdownlint
  and clang-tidy when installed; CI installs clang-tidy 20).
- The scaffold ends the description with a full stop in `AGENTS.md`, where the next sentence follows it
  (driver-at25040b read "EEPROMs It follows").

### Added

- A fuzz scaffold in `tests/fuzz/`: `fuzz_<chip>.cpp` runs the driver over its host-test model while the fuzzer
  passes, fails, corrupts or replaces every transfer, and checks the driver's promises after each call (known
  `Error` values, `T{}` on failure, no transfer before `EnsureInitialized()`, nothing sent on `InvalidArgument`,
  value ranges). Its corpus replays as a CTest on every compiler; `-D<CHIP>_BUILD_FUZZERS=ON` builds the libFuzzer
  target, and `Host quality` fuzzes it on every pull request (ci-tools 1.6.0 `fuzz_cmake_args`). The i2c and uart
  overlays swap in their bus hooks, adc and none fuzz the ADC reading and the OUT pin; a library has no untrusted
  input and gets no fuzz target.
- clang-tidy runs the CERT C++ checks (`cert-*`) as well; neither the template nor any scaffolded bus had a finding.
- `docs/testing.md`: a Fuzz tests section, a Quality gates section with every gate at level `high`, its limit, how
  it is measured and how to run it locally, and the Host quality, Cross-compile and Handbook check jobs in the CI
  table.
- `.kokeb/handbook.yml` declares the handbook release, kind and assurance level (high), and `driver.yml` the
  driver's metadata (name, version, bus, MCUs, peripheral, minimum kb-core). The scaffold writes the generated
  repository's kind and bus into them; a library has no `driver.yml`.
- CI checks the handbook rules a script can decide (ci-tools `ru-handbook-check`) and compiles every test source,
  and so every operation of the driver, for Cortex-M0+, M4F and M7F (`ru-cross-build`); both are in the CI gate.
- `docs/datasheets.yml` (handbook ADR-0019) records the datasheet the driver follows and every topic it takes from
  it; `tools/docs/generators/datasheet.py` builds from it the README and home-page card, a Datasheet map page and a
  box after the intro of each page that relies on the datasheet. The XMPL100's record is a fictional placeholder;
  `--datasheet` writes its `url`, and the checklist and the `new-driver-from-template` and `datasheet-conformance`
  skills say to fill in the rest. Every bus gets it; a library gets none of it.

### Changed

- The `Log()` hook is `void Log(LogLevel, const char* message) noexcept`: the message is plain text, and the
  examples print it with `puts` or `"%s"` instead of using it as a format string (no C variadic function, CERT
  DCL50-CPP; no format string from data). A port with the old variadic signature still compiles.
- README: "Try it on your PC" is numbered steps with the expected output; "Install" is "Add it to your project",
  with a picker table and the CMake, ESP-IDF (left out without the esp32 platform) and installed-package steps. The
  documentation link points to `docs/index.md`, and the API reference row to `docs/api-reference.md`.
- The README is a complete front door for every bus and the library: what the part is and what the driver gives,
  an At a glance table, the datasheet card, the wiring, the port and the first read, and a documentation table
  that says when to read each page. Links to docs pages are relative, so they work before the site is published.

### Fixed

- clang-format checks `src/<name>.ipp`: the lint job's `extensions` include `ipp` (ci-tools 1.5.1 also measures
  its complexity).
- The hook tables in the Doxygen comments of the driver header and every port header keep one row per line:
  clang-format had reflowed each table into a single paragraph, which Doxygen does not render as a table. The
  comment blocks are wrapped in `// clang-format off` / `// clang-format on`.
- The I2C and UART port headers of the scaffold build their frames in `std::array` instead of C arrays, which
  clang-tidy (`cppcoreguidelines-avoid-c-arrays`, `modernize-avoid-c-arrays`) rejected in a scaffolded driver.

### Breaking

- `EnsureInitialized()` is the only way to start the driver. The constructor takes the configuration,
  `XMPL100(port, config = {})` (after the bus argument, such as the I2C address, where there is one), stores it and
  does no I/O; `Initialize(config)` is gone (now private). The first `EnsureInitialized()` checks the stored
  configuration, brings the bus up, resets the chip, checks CHIP_ID and writes the configuration; later calls return
  `Ok` with no I/O, and after a failure the next call starts again from the beginning. Recovery after a fault is
  `Deinitialize()`, then `EnsureInitialized()`. `ApplyConfig()`, `SetMode()` and `SetAlertThresholdsC()` before the
  start store the configuration with no I/O instead of returning `NotInitialized`; no read or write starts the chip
  as a side effect. Replace `sensor.Initialize(c)` with `XMPL100 sensor(port, c);` and `sensor.EnsureInitialized()`.

### Added

- XMPL100 driver: lifecycle with the chip-ID check, continuous and one-shot conversions, CRC-checked reads, alert
  thresholds, `Result<T>` errors, `Config` with datasheet defaults and three presets, optional `DelayUs`,
  `GpioSet` and `Log` port hooks.
- Host tests on a register model, compiled documentation snippets, an install test and an ESP32-C6 example.
- `examples/host/`: the driver on any PC against the register model, through a host port; built and run by the
  host tests and on its own in CI, and the quickstart's first step.
- `tools/setup.py` and `tools/scaffold.py`: turn the template into a driver (SPI, I2C, UART, ADC or GPIO only) or a
  library, with the organisation, repository, author and licence (MIT or Apache-2.0) as options.
