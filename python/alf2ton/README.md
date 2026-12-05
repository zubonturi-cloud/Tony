# ALF to TON Converter (alf2ton.py)

A bidirectional conversion utility between standard Apple II ALF synthesizer song files (`.alf`) and the optimized, compressed `.ton` format designed for the **Tony** player engine.

Version 1.0 — Copyright (c) 2026 Masato Negishi

---

## Background

ALF files converted from MIDI sources (using tools such as `midi2alf`) do not employ subroutines; also, they translate MIDI velocity events into individual volume control commands. Consequently, such converted files tend to be quite large in size.

Because the **Tony** music player has a strict buffer size limit (`TONY_BUFFER_SIZE = 0x7000` bytes, or 28,672 bytes), large `.alf` files may fail to load or play properly. `alf2ton.py` addresses this issue by compressing the file size without sacrificing musical information, utilizing Tony's extension feature (**TEC Command 0xD1: Instruction Length**).

---

## File Format Comparison

| Feature | Standard `.alf` | Compressed `.ton` |
| :--- | :--- | :--- |
| **Instruction Length** | Fixed 3 bytes for all commands | Variable length (1 to 3 bytes) for Notes/Rests |
| **Compatibility** | Apple II `ENTRY` & `PERFORM` routines | **Tony Player Engine Only** |
| **Subroutines (`CALL`/`RETURN`)** | Supported | **Not Supported** |
| **Reversibility** | Native | Losslessly convertible back to `.alf` |

---

## How Compression Works (`.ton` Rules)

In standard `.alf` files, pitch instructions (`0x00`–`0xBF`) and rest instructions (`0xC0`) require 3 bytes:
`[Command] [Duration Low Byte] [Duration High Byte]`

The `.ton` format introduces **TEC Command `0xD1` (`Instruction Length`)**, which changes the active instruction length for pitch and rest commands on a per-part basis:

- **Mode 3 (3 Bytes - Default):** `[Command] [Duration Low] [Duration High]` (Standard 16-bit duration).
- **Mode 2 (2 Bytes):** `[Command] [Duration Low]` (Reuses high byte of the previous duration).
- **Mode 1 (1 Byte):** `[Command]` (Reuses the entire previous 16-bit duration).

`alf2ton.py` uses Dynamic Programming to analyze note durations for each track and insert `0xD1` mode-switch commands only when doing so yields a net reduction in file size.

---

## Limitations

1. **No Subroutines:** Files containing `CALL` (`0xC9`) or `RETURN` (`0xCA`) commands cannot be converted to `.ton`.
2. **Standard Player Incompatibility:** `.ton` files cannot be played in native Apple II software (`ENTRY` / `PERFORM`). Convert `.ton` files back to `.alf` prior to playback on original Apple II systems or legacy emulators.

---

## Usage

### 1. Graphical User Interface (GUI)

Simply execute the script:
```bash
python alf2ton.py
```
A file picker dialog will open:
- Selecting a `.alf` file exports a compressed `.ton` file in the same directory.
- Selecting a `.ton` file expands it into a standard `<filename>_expanded.alf` file.

### 2. Python Module Integration

```python
import alf2ton

# Read ALF file
with open("song.alf", "rb") as f:
    alf_data = f.read()

# Convert ALF -> TON (Includes automatic verification)
ton_data = alf2ton.alf_to_ton(alf_data)

# Save compressed file
with open("song.ton", "wb") as f:
    f.write(ton_data)

# Decompress TON -> ALF
restored_alf_data = alf2ton.ton_to_alf(ton_data)
```

---

## License & Attribution

MIT License.
Designed for use with the **Tony** ALF synthesizer engine.