| Evidence | Read | Likely cause | Fix |
| --- | --- | --- | --- |
| `PortFailure` (`Bus`, not `NoDevice`) | Nothing | No ACK at the address | Check ADDR against the address you passed, the pull-ups and VDD |
| `LineLow` | `0x00` | SDA held low by a stuck device or a short | Power-cycle the bus; check SDA continuity and for a short to GND |
| `LineHigh` | `0xFF` | SDA released with nothing driving it: the chip unpowered behind the pull-ups | Check VDD at the chip |
