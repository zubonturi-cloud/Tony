# TEC Command Reference (Tony Extended Commands) v1.0

TEC commands (Tony Extended Commands) are an extended set of ALF synthesizer commands available in "Tony," the ALF file player.

These commands use the `0xD0`–`0xDF` and `0xE0`–`0xEF` ranges, which are unused in the original ALF file format, to provide additional features not found in the conventional ALF synthesizer.

## Concepts and Roles

* **Sound engine control (`0xD0`–`0xDF`):**
  Used to control the sound engine layer, such as music file parsing and the envelope generator. The available features depend on the version of the sound engine.

* **Driver-level control (`0xE0`–`0xEF`):**
  Used to control the driver layer, such as sound hardware and tuning settings. The available features depend on the type of driver in use.
  *Note: The driver extension commands currently defined (`0xE1`–`0xE4`) are specifications targeting the **PSG (AY-3-8910) driver**.*

## Table of Contents

* [1. Sound Engine Commands](#1-sound-engine-commands)

  * [Command 0xD0: SUB-TICK INTERVAL](#command-0xd0-sub-tick-interval)

  * [Command 0xD1: Instruction Length](#command-0xd1-instruction-length)

* [2. Driver Commands](#2-driver-commands)

  * [Command 0xE0: TEC ENABLE](#command-0xe0-tec-enable)

* [3. AY-3-8910 (PSG) Driver Commands](#3-ay-3-8910-psg-driver-commands)

  * [Command 0xE1: Noise / Microtone Enable](#command-0xe1-noise--microtone-enable)

  * [Command 0xE2: Set Noise table](#command-0xe2-set-noise-table)

  * [Command 0xE3: Set Division table](#command-0xe3-set-division-table)

  * [Command 0xE4: FUZZ Enable](#command-0xe4-fuzz-enable)

## 1. Sound Engine Commands

The following features are implemented as sound engine commands.

| Command | Name | Description |
| ----- | ----- | ----- |
| `0xD0` | Sub-Tick Interval | Distributes hardware writes within a single Tick |
| `0xD1` | Instruction Length | Variable byte length for note and rest commands (for optimization) |
| `0xD2`–`0xDF` | Not implemented | (Reserved for future expansion) |

### Command 0xD0(208): SUB-TICK INTERVAL

The SUB-TICK INTERVAL command is a setting that spreads out, in time and within the span of a single Tick, the issuing of the division-ratio setting commands sent to the driver.

#### Background

On a real Apple II, processing the envelopes of all parts, setting frequencies, interpreting commands, and updating the display within a single Tick was close to the limit of the machine's processing power. Modern microcontrollers such as the Raspberry Pi Pico, on the other hand, are overwhelmingly faster, so if processing is performed consecutively, the update processing for all parts finishes in a very short time, about 10% of one Tick. Because this excessive concentration of processing can affect sound quality depending on the type of sound hardware, Tony provides a feature that distributes the timing of frequency-setting changes within a Tick.

#### Parameters and Control Mechanism

`0xD0` is a command that sets, in units of $\mu\text{s}$, the interval time obtained by further dividing one Tick.

The absolute length of one Tick varies with the tempo of the song (e.g., with a paddle value of 255, 1 Tick ≈ $3060\,\mu\text{s}$; with a paddle value of 170, 1 Tick ≈ $2040\,\mu\text{s}$). Users may set any interval calculated from the song's tempo, but adjusting with absolute values is complicated. If you only need to switch the interval between the minimum and the maximum, you can easily switch modes by setting the following extreme values:

* **Parameter `0`:** Write at the minimum interval (processing at intervals of roughly $10\,\mu\text{s}$, the minimum time required to process one part)

* **Parameter `65535`:** Distributed writes with the maximum configurable interval (default value)

The maximum interval that can be set internally is based on **1/11 of the Tick period**. If a value larger than this (such as `65535`) is specified, it is automatically clamped to the upper limit, and processing is performed with the maximum distribution interval.

#### Structure of the 11 Time Slots

The 11 time slots delimited by the interval are allocated as follows:

1. **Slot 0 (first time slot):** Envelope processing for all parts in use

2. **Slots 1–9:** Division-ratio settings for each part (up to 9 parts)

3. **Slot 10 (last time slot):** Reserved as a margin before the next Tick period (unused)

#### Validity Period

The setting made by this command is always reset to the default state (65535) by the engine initialization performed when playback of a song starts.


### Command 0xD1(209): Instruction Length

The Instruction Length command changes the command length of pitch commands (`0x00`–`0xBF`) and rest commands (`0xC0`) within a range of **1 to 3 bytes**, optimizing file size. Files that use this command use the extension .ton instead of .alf.

#### Operating Principle

* When a note or rest with the standard 3-byte instruction is executed, the duration parameter (2 bytes) at that time is stored internally as the "previous duration."

* Depending on the value (`1`–`3`) specified with the `0xD1` command, the parameter omission rules for subsequent note and rest commands change.

| 0xD1 Parameter | Command Length | Behavior |
| ----- | ----- | ----- |
| `3` | 3 bytes | 1 Pitch command byte + full 16-bit duration is specified (standard ALF compatible) |
| `2` | 2 bytes | 1 Pitch command byte + low byte specified; high byte reused from the previous duration |
| `1` | 1 byte | 1 Pitch command byte only; the entire 2-byte duration reused unchanged |

#### Notes and Restrictions

* This feature applies only to pitch commands and rest commands (`0xC0` and below), and has no effect whatsoever on other control commands.

* The setting works **independently for each part**. When the sound engine is initialized, all parts are reset to the default of `3` (3 bytes).

* After a 3-byte or 2-byte instruction, the resulting 16-bit duration value becomes the new "previous duration" used by subsequent commands.

* To use this feature, you need a file that has been optimized in advance using this command. Because optimized files are not compatible with standard ALF, they are distinguished by the extension `.ton`.

* This command is intended mainly for use when converting from MIDI files. **It cannot be used together with the subroutine feature (CALL/RETURN).**
  Subroutines cannot be used within `.ton` files.

#### Validity Period

The setting made by this command is always reset to the default state (3) by the engine initialization performed when playback of a song starts.

## 2. Driver Commands

The following feature is implemented as a driver-level command common to all driver types.

| Command | Name | Description |
| ----- | ----- | ----- |
| `0xE0` | TEC Enable | Enables or disables TEC commands for the driver |

### Command 0xE0(224): TEC ENABLE

`0xE0` is a command that controls whether the driver accepts extension commands (`0xE0`–`0xEF`).

*Note: Sound engine feature commands (the `0xD0` series) operate at all times, regardless of this setting.*

#### Mechanism and Signature

When the sound engine reaches a command in the `0xE0`–`0xEF` range, it passes the content on to the driver layer as is. The driver responds only if TEC commands have been enabled. They are disabled by default, so they must be enabled before use.

The parameter (16 bits) specifies the **driver signature** that the song data assumes.

| Signature Value (decimal) | Target Driver | Status / Notes |
| ----- | ----- | ----- |
| `0` | (Disable command) | Reserved for disabling TEC commands |
| `38910` | PSG (AY-3-8910) driver | **Implemented.** TEC commands `0xE1`–`0xE4` are available |
| `18253` | Intel 8253 (PIT) driver | **Reserved** |

* **Enabling:** If you specify a value that matches the driver's signature, subsequent driver-directed TEC commands are enabled. If the value does not match, it is ignored. Executing the command again while already enabled has no side effects.

* **Disabling:** Specifying `0` as the signature disables them.

#### Validity Period

The setting made by this command is always reset to the default state (TEC commands disabled) by the driver CLOSE performed when playback of a song ends.
**Whether CLOSE affects settings made by machine-specific driver commands other than this one depends on the implementation of each individual driver.**

## 3. AY-3-8910 (PSG) Driver Commands

*Note: The following commands are specifications for the AY-3-8910 (PSG) driver.*

| Command | Name | Description |
| ----- | ----- | ----- |
| `0xE1` | Noise / Microtone Enable | Per-part Noise mode / Microtone mode control (for PSG) |
| `0xE2` | Set Noise table | Modifies the noise period table (up to 12 entries) (for PSG) |
| `0xE3` | Set Division table | Modifies the division-ratio table (up to 12 entries) (for PSG) |
| `0xE4` | FUZZ Enable | Controls PSG emulation of the MC1 noise feature (for PSG) |
| `0xE5`–`0xEF` | Not implemented | (Reserved for future expansion) |

### Command 0xE1(225): Noise / Microtone Enable


Switches **Noise mode** and **Microtone mode** ON/OFF for each part.

#### Parameter Settings

| Value | Mode State |
| ----- | ----- |
| `0` | Microtone OFF, Noise OFF (normal mode) |
| `1` | Microtone OFF, Noise ON |
| `2` | Microtone ON, Noise OFF |
| `3` | Microtone ON, Noise ON |

#### Behavior of Each Mode

* **Noise mode (value: 1):**
  Turns ON the noise output of the PSG mixer for the channel in question. Normally, the `set_pitch()` function sets the tone's division ratio according to the note, but when Noise mode is enabled, it instead selects one entry from a preconfigured noise period table.

      Selected index = (note mod 24) / 2

  This calculation selects one of the 12 noise period settings.

* **Microtone mode (value: 2):**
  The mixer's tone output remains enabled, but the `set_pitch()` function selects one of 12 arbitrary division ratios from a modifiable table instead of the standard tuning table. The formula for the selected index is the same as in Noise mode.

* **Both modes enabled simultaneously (value: 3):**
  The values at the same index position in the noise period table and the division-ratio table are selected and applied as a pair.

* Use `0xE2` and `0xE3` to configure the tables.

#### Validity Period

The setting made by this command is always reset to the default state (`0`: Microtone OFF, Noise OFF) by the driver CLOSE performed when playback of a song ends.

### Command 0xE2(226): Set Noise table

Modifies the up to 12 noise periods used in Noise mode.

* **Parameter specification (16 bits):**

  * **Upper 8 bits:** Index number within the table (`0`–`11`)

  * **Lower 8 bits:** Noise period value (5-bit range: `0`–`31`)

#### Validity Period

The setting made by this command is always reset to the following default state by the driver CLOSE performed when playback of a song ends.

| Index | Period Value |
| ----- | ----- |
| `0` | 11 |
| `1` | 10 |
| `2` | 9 |
| `3` | 8 |
| `4` | 7 |
| `5` | 6 |
| `6` | 5 |
| `7` | 4 |
| `8` | 3 |
| `9` | 2 |
| `10` | 1 |
| `11` | 0 |

### Command 0xE3(227): Set Division table

Modifies the up to 12 division ratios used in Microtone mode.

* **Parameter specification (16 bits):**

  * **Upper 4 bits:** Index number within the table (`0`–`11`)

  * **Lower 12 bits:** Division-ratio parameter (`0`–`4095`)

#### Validity Period

The setting made by this command is always reset to the following default state by the driver CLOSE performed when playback of a song ends.

| Index | Division Ratio |
| ----- | ----- |
| `0` | 19 |
| `1` | 18 |
| `2` | 17 |
| `3` | 16 |
| `4` | 15 |
| `5` | 14 |
| `6` | 13 |
| `7` | 12 |
| `8` | 11 |
| `9` | 10 |
| `10` | 9 |
| `11` | 8 |

### Command 0xE4(228): FUZZ Enable

Controls whether the `FUZZ ON` / `FUZZ OFF` commands added in the MC1 synthesizer are emulated using the PSG's noise generator. It works regardless of which part executes it.

#### Operating Specification

* **DISABLED state (parameter `0` / default):**
  The driver ignores the noise argument of set_loudness() and outputs using tone (equivalent to MC16 behavior). Because the noise generator structure differs between the PSG and the MC1 (SN76489), making it difficult to reproduce the sound quality exactly, the default is set to Disabled.

* **ENABLED state (parameter other than `0`):**
  The driver follows the request of the noise argument and outputs using the PSG's noise generator (an approximate reproduction of MC1 behavior).

#### Notes

1. Because this feature internally uses the same mechanism as `0xE1` (Noise Enable) and `0xE2` (Set Noise table), the features interfere with each other (the behavior when `FUZZ ON` is equivalent to `0xE1` with parameter `1`, and is affected by the period table set with `0xE2`).

2. **The `FUZZ Enable` state is not reset by the driver CLOSE.** To change the state, you must either execute the command explicitly or restart.
   By taking advantage of this, you can control FUZZ behavior for all subsequent songs by placing an **.alf** file containing `0xE4` command at the beginning of a playlist.  
   The `FUZZ_DISABLE.alf` and `FUZZ_ENABLE.alf` files for this purpose are located in the samples folder.

---

**"TEC Command Reference" Version 1.0 — November 21, 2026**
Copyright (c) 2026 Masato Negishi

This manual is an English translation of the original Japanese "「TECコマンド解説」 Version 1.0" and is licensed under the Creative Commons Attribution 4.0 International License (CC BY 4.0).
https://creativecommons.org/licenses/by/4.0/