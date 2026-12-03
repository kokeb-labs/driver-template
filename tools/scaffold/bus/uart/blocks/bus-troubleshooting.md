| Symptom | Likely cause | Fix |
| --- | --- | --- |
| `NoDevice` on the first request | No reply (`Silence`) or a line held low or high: TX and RX swapped, the wrong baud rate, no supply | Cross TX and RX; 115200 8N1 |
| `Crc` now and then | Noise, or a baud-rate error above 2 % | Shorten the wires; check the UART clock |
| `InvalidReply` | A reply that does not start with `0xA5`, or a write not acknowledged with `0x06` | Another device on the line, or a stale byte: check `FlushInput()` |
