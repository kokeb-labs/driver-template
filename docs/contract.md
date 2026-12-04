# Contract

What the XMPL100 driver promises, what it needs, and the rules a caller follows.

The driver inherits the [Kokeb Labs driver contract](https://kokeb-labs.github.io/handbook/standards/driver/);
this page states only what is specific to it. A change to anything here is a breaking change, listed under
**Breaking** in the [changelog](changelog.md).

## Promises

- The constructor is `noexcept`, stores the configuration, does no I/O and cannot fail.
- `EnsureInitialized()` is the only way to start the driver. Its first call checks the stored configuration
  (`InvalidArgument`, nothing sent), brings the bus up, resets the chip (RESET_N when the port has `GpioSet()`,
  otherwise CTRL.SOFT_RESET), checks CHIP_ID and only then writes the configuration. On any failure the driver
  stays uninitialised and the next call starts again from the beginning; once it has succeeded, later calls return
  `Ok` with no I/O.
- Every call that touches the chip returns `Error::NotInitialized` before `EnsureInitialized()` succeeds. No call
  initialises or resets the chip as a side effect. `ApplyConfig()` before the start only stores the configuration.
- Every port failure propagates as `Error::Bus`; no getter returns a stale or zero value after a failed read.
- Every wait is bounded: a reset by `kResetTimeMaxUs` plus three STATUS reads, a one-shot by
  `Config::conversion_timeout_ms`.
- `Config{}` equals the datasheet reset values.
- A missing `DelayUs()` is a compile error; a missing `GpioSet()` gives `Error::Unsupported` from
  `HardwareReset()`; a missing `Log()` logs nothing. A misdeclared hook is a compile error.
- `Deinitialize()` leaves the chip in shutdown, its lowest-current state.

## Depends on

| Dependency | Version | Why |
| --- | --- | --- |
| A C++20 compiler | GCC 10, Clang 13 or later | Concepts constrain the port |
| CMake | 3.16 or later | Generates `xmpl100_version.h` |
| Your port | | The bus, within the bus requirements; the delay; optionally RESET_N, at its idle level before the first transfer; and logging ([Porting](porting.md)) |

Nothing else: no RTOS, no SDK, no other repository of the org.

## Threading

The driver is not thread-safe and takes no lock. Use each driver object from one task at a time, or guard every
call on it with one mutex; the layer that owns the driver owns that lock, and the bus lock when several chips
share a bus. Nothing may run in an ISR: every call can block for a bus transfer or a delay. Separate objects
share no state.

## Errors

`xmpl100::Error` inside `xmpl100::Result<T>`. Values 0 to 12 are the shared base set (13 to 15 are reserved);
this driver returns every one of them, plus one chip-specific value.

| `Error` | Value | Returned when |
| --- | --- | --- |
| `Ok` | 0 | The call succeeded |
| `NotInitialized` | 1 | `EnsureInitialized()` has not succeeded, or `Deinitialize()` ran since |
| `InvalidArgument` | 2 | A `Config` field or argument is out of range (`Validate()`); nothing was sent |
| `Bus` | 3 | A port hook returned `false` |
| `Timeout` | 4 | A reset or a conversion did not finish in time |
| `DeviceIdMismatch` | 5 | CHIP_ID read the same value other than `0xA1` twice: another part answers |
| `Crc` | 6 | The CRC-8 of a result does not match |
| `Busy` | 7 | Continuous mode runs, or a conversion is in progress (`TriggerOneShot()`) |
| `DeviceFault` | 8 | STATUS.FAULT is set |
| `Unsupported` | 9 | CRC on revision A silicon, or `HardwareReset()` without `GpioSet()` |
| `NoDevice` | 10 | The reply is one a stuck, floating or looped line produces: all zeros or all ones where an anchor rules them out, or the read fill (`kReadFill`) echoed |
| `InvalidReply` | 11 | Something answered, but not validly: STATUS reserved bits set, or two CHIP_ID reads differ |
| `OutOfRange` | 12 | A temperature result outside what the chip can produce (below -55 degC or above 150 degC plus the offset range) |
| `UnexpectedReset` | 16 | STATUS.POR is set during a read: the chip reset behind the driver's back. The driver is uninitialised afterwards |

The [API guide](api-guide.md#handle-errors) says what to do about each.

## Error context

Every failure also leaves `LastErrorContext()`: 16 bytes written only on the failure path, so a successful call
costs nothing and leaves it untouched. `sequence` moves on each failure (wrapping, never 0). The `Evidence` values
are the same in every driver; `docs/decode.json` names them for a host decoder.

| `evidence` | Set by this driver when | `observed` | `expected` |
| --- | --- | --- | --- |
| `None` | `NotInitialized`, `InvalidArgument`, `Unsupported`, `Busy` (continuous mode) | 0 | 0 |
| `PortFailure` | A hook returned `false` (`Bus`) | 0 | 0 |
| `LineLow`, `LineHigh` | A reply all zeros or all ones that the anchor rules out (`NoDevice`) | Raw reply | Anchor (`0xA1`, the computed CRC, or 0 for STATUS reserved bits) |
| `Loopback` | The reply equals the read fill (`NoDevice`) | Raw reply | `kReadFill` (`0x3C` on SPI), repeated for a burst |
| `Checksum` | The result CRC does not match (`Crc`) | CRC received | CRC computed |
| `Structure` | STATUS reserved bits set by a live chip (`InvalidReply`) | STATUS | 0 |
| `Unstable` | Two CHIP_ID reads differ (`InvalidReply`) | Second read | First read |
| `Identity` | The same wrong CHIP_ID twice (`DeviceIdMismatch`) | ID read | `0xA1` |
| `Range` | A result outside the chip's range (`OutOfRange`) | Raw counts | The limit crossed |
| `ChipStatus` | STATUS.FAULT, STATUS.POR, or a conversion in progress | STATUS | 0 |
| `Wait` | DRDY or the reset never came (`Timeout`) | Last STATUS | The bit waited for |

`where` is the register read (`kNoRegister` when none), and `attempts` the reads behind the verdict (2 after the
CHIP_ID re-read).

## Proof of presence

A reply of all zeros or all ones is a legal value of most registers, so the driver judges a constant reply only
against an anchor (handbook reply-validity rules R1 to R7, [Recurring defects](recurring-defects.md) RD-03):

- **CHIP_ID** is `0xA1`: it has bits of both polarities (`kAnchorMustBeOne`, `kAnchorMustBeZero`, proved by
  `detail::AnchorHasBothPolarities` in a `static_assert`), so a stuck-low and a stuck-high line both fail it, and it
  differs from the read fill `kReadFill` (`0x3C` on SPI), so a looped line fails it too.
- **STATUS** bits 5..4 are reserved and read 0: a line stuck high, or a looped SPI line (fill `0x3C`), sets them.
- **The result CRC** (polynomial 0x31, init 0xFF) of an all-zero or all-ones frame is not that frame's CRC byte;
  the line pattern is checked before the CRC.
- **A legal 0x0000 or 0xFFFF result without CRC** gets one confirming CHIP_ID read, and only then (R4).
- **An identity verdict** needs the same wrong CHIP_ID twice; two differing reads are `InvalidReply` (R6).

## Memory

No heap, no exceptions, no RTTI, no `std::function`, no `std::string`, no `printf` and no static mutable state. A
driver object holds a reference to the port, a `Config`, the revision, a few flags and the 16-byte error context:
72 bytes on a 64-bit host. The largest stack
buffer is 5 bytes (one register burst).

## Platform

Platform-free: the same code runs on any target with a C++20 compiler, including the host tests. The ESP-IDF port
in [`examples/esp32`](examples.md) is an example, not part of the driver.

## Deviations from the standard

None.
