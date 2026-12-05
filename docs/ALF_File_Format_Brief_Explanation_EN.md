# ALF File Format Brief Explanation　v1.0

This is a short summary of what I have found out about the file format used by the ALF synthesizer, written to be as easy to follow as possible even for readers who know little about the Apple II.

This explanation was put together by working through several ALF manuals from different eras (for the MC16, for the MC1, and the later combined manual) in sequence, verifying actual behavior on real hardware and in emulators as far as possible. It therefore takes into account how the specifications changed over time and between documents (for example, the addition of `FUZZ`, and the `RATE` command, which can only be confirmed in the manual).

If you need detailed information that is not covered here, please consult the following related manuals.

### Related Manuals

* **MC16 manual (1980)**
  *The Apple Music Synthesizer Owner's Manual: Complete Instructions for the 10-5-16 Apple Music Synthesizer, Part Number 11-1-6B, ALF Products, 1980.*
* **MC1 manual (circa 1981)**
  *The Apple Music ][ Owner's Manual: Complete Instructions for the 10-5-1 Apple Music ][, Part Number 11-1-1A, ALF Products, 1980.*
* **Combined MC16/MC1 manual (1983)**
  *The Music Card Owner's Manual: Complete Instructions for the 10-5-1 MC1 & 10-5-16 MC16 Music Cards, Part Number 11-1-1C, ALF Products, 1983.*

---

## Table of Contents

* [1. Background: System Structure of the ALF Synthesizer](#1-background-system-structure-of-the-alf-synthesizer)
* [2. Overall Structure of the File Format](#2-overall-structure-of-the-file-format)
* [3. Command Details](#3-command-details)
* [4. Envelope Control in Detail](#4-envelope-control-in-detail)
* [5. Calling and Returning from Subroutines](#5-calling-and-returning-from-subroutines)
* [6. About the POKE Command](#6-about-the-poke-command)
* [7. About Timing Mode](#7-about-timing-mode)

---

## 1. Background: System Structure of the ALF Synthesizer

To understand the structure of the ALF format (the performance data), we first need to look at how the ALF synthesizer (the representative model being the MC16) controls sound through its hardware and software.

### ① Track Layout and Oscillators (Hardware)

The ALF synthesizer hardware is a sound board that plugs into an Apple II expansion slot. Each board provides three oscillators (square wave) and D/A converters (for volume control), and up to three boards (nine oscillators in total) can be installed.

Each track/part in the file corresponds one-to-one with **"one oscillator = one monophonic instrument part"** (up to 9 parts).[^1-1]

### ② Note Data and Envelopes (Software Control)

The hardware has only the bare minimum functionality needed to produce sound, so turning that into music requires control by software.

The bundled playback program reads the following two kinds of data from the file and operates the hardware in real time:

* **Note data (Sequence):** pitch (frequency) and duration
* **Tone data (Envelope):** volume-change parameters in the ADSR format (Attack, Decay, Sustain, Release), modeled on typical synthesizers

### ③ Nature of the Data

ALF data is not an audio recording. It is control sequence data that records "which oscillator is played, at what pitch, for how long, and with what volume change." Accordingly, the file stores per-oscillator note data and ADSR settings.

### ④ Bundled Software

Both the MC16 and the MC1 were built exclusively for the Apple II, and all of their bundled software assumes use on the Apple II. A variety of programs were provided, including "ENTRY" for entering and editing music, "PLAY" for loading and playing songs from the command line, and "PERFORM", the machine-language core program that lets users call up and play the songs they have created from their own BASIC programs.

This explanation covers the format of the song files created by "ENTRY", the main score-editing program.

> [^1-1]: The MC1, released after the MC16, carries three sound chips (SN76489) on a single board as standard (with a fourth position or socket available as an option), each chip packing three oscillators and D/A converters into a small package, so it can produce nine voices without occupying three expansion slots. Because the chip also includes a noise generator, a command that uses that function was added to the bundled software. As this shows, song files can be played on either the MC16 or the MC1, but the bundled software itself differs between the MC16 and the MC1 and cannot be combined with the other's hardware.

---

## 2. Overall Structure of the File Format

An ALF file consists of three parts: a **header**, the **song data body**, and a **footer**.
The song data body is in turn made up of a group of subroutines and the per-part data, but the subroutine group is optional and may be absent.

### Header

The header is variable length and sits at the start of the file. Its first byte holds the number of parts in the song (1–9), and from the second byte onward is a table of offsets at which each part's content begins (16-bit values counted from the start of the file as 0, little-endian, one per part). For example, if a header with a single part is `0x01, 0x03, 0x00`, the song data begins at the 4th byte. With two parts, the header runs up to `0x02, 0x05, 0x00, mm, nn` (where `nnmm` depends on the length of the first part).

The order in which the per-part song data appears in the header always matches the order in which they are placed in the file. The part with the highest number in the "ENTRY" program is placed last in the file.

The header has no signature or similar marker identifying the file type.

```text
A header and part of a file (in this example the file contains 7 parts)

 Header
 0000 : 07
 0001 : 0F 00 FF 12 7B 1B F7 23 B8 29 79 2F 88 35
 ____________________________________________________________________________ 

 Part 0
 000F : C8 7E 04 C1 FF FF...

 Part 1
 12FF : C8 7E 00 C1 FF FF...
```

### Footer

The footer is at the end of the file and is fixed-length data starting at the address obtained by subtracting 161 from the file length. The first byte of the footer is a value called the **suggested speed**. It represents the recommended playback speed set when the song was entered, and its unit is approximately **10.7 μs**, equal to the resolution with which the Apple II reads the pulses generated by its game paddle input devices.

This suggested speed value × 10.7 μs equals one Tick, which determines the speed at which the song is played.

The valid range of the suggested speed on the Apple II is roughly 150 to 255. The upper limit of playback speed actually depends on CPU processing speed, so if one Tick is set too short, the necessary processing cannot all finish within it. Depending on the song data, processing then stalls and the playback speed becomes uneven, speeding up and slowing down.

When playing on the Apple II, the suggested speed is first displayed on screen, and the user turns the paddle at hand until it shows the same number; this lets the song be played at the speed its author intended. It is of course possible to ignore this instruction and start playback with any value, but the performance will then differ from what the author intended. If the suggested speed is 0, the paddle step is skipped and playback starts immediately.[^2-1]

The remaining 160 bytes of the footer are the title string set when the song was entered. This string is displayed on the bottom four lines of the Apple II screen while the song plays via the PLAY command of the "ENTRY" program. The Apple II screen can display 40 characters per line, so 40 × 4 = 160 bytes are allotted. The character codes differ from ordinary ASCII: `0x20`–`0x3F` (space, symbols, digits, and "?")　are stored as `0x80`–`0x9F`, ASCII `0x40`–`0x5F` ("@", uppercase letters, and "_") are stored as `0xA0`–`0xBF`.[^2-2]

```text
Footer example

 3939 : 0A D0 00 C0 DD 03 FF 00 00	(end of the last part)
 ____________________________________________________________________________

 Footer
 3942 : C8	(suggested speed = 200)

 3943 : 96 89 8F 8C 89 8E 8F A0 93 8F 8C 8F A0 A0 A0 A0	(title string: VIOLINO SOLO)
 3953 : A0...
              (40char x 4lines, Total 160Byte)    ...A0
 39D3 : A0 A0 A0 A0 A0 A0 A0 A0 A0 A0 A0 A0 A0 A0 A0 A0
```

### Song Data Body

ALF data files make no distinction between data for entry and data for playback. As a result, data that does not affect playback and is needed only when the file is loaded into the "ENTRY" program is stored in the same file. However, the body of the data, excluding the header and footer, is without exception composed entirely of **3-byte commands**, so the length of the song data portion is always a multiple of 3. This can be seen as one of the tricks that made fast score editing possible with the limited computing resources of the time.

Of the 3 bytes, the first is the command and the remaining 2 bytes are the parameters that go with it. The meaning of the parameters is defined for each command.
When a parameter is 16 bits, it is laid out with the lower 8 bits at the lower address followed by the upper 8 bits (little-endian). Even when a command uses no parameters at all, the 2 bytes for parameters are always reserved in order to keep the length fixed.

### Subroutines

A subroutine is a feature that lets you prepare a portion of a song or a group of commands as a reusable part, and transfer control to it just by specifying its number.

The "ENTRY" program of ALF can handle up to 100 subroutines. They are very useful for writing the repeats found in a score concisely and for switching tones at any desired timing.

Using subroutines is not mandatory, but if a song uses subroutine calls, the song data body is divided into two areas: a leading area holding the subroutines, followed by an area holding the per-part performance data.
If CALL is never used in the song, only the per-part area exists, and there is no subroutine area.

* **Without subroutines:**
  `Header` + `Part 1 ... Part n` + `Footer`
* **With subroutines:**
  `Header` + `Subroutine 1 ... Subroutine n` + `Part 1 ... Part n` + `Footer`

Note that regardless of whether subroutines are used, the offset values in the header always point to the start of each part's performance data.

> [^2-1]: Some song files lack this Suggested Speed byte (for example `TWO PART IN F`, `TWO PART NO 8`, `MARCH IN D`, `AIR IN D`, `INVENTION 14 B`, and `MACHINEGUN SONA`).
> These files have the names of ALF-related people such as JOHN RIDGES and TIM GILL in their titles, so they may follow a very early specification of ALF files from before the "ENTRY" program was released.
> When the Suggested Speed byte is absent, the position 161 bytes back from the end of the file is the upper byte of the parameter of the last part's END command. Since the END command uses no parameters, recording the Speed value there does not interfere with playback, and as long as it is accessed by an offset from the end of the file, it is displayed without problems when playback starts.
> However, if you load such a file into the publicly released ENTRY program and perform an operation that increases the number of parts, the data of what was previously the last part becomes 1 byte shorter, leaving a length not divisible by 3. Editing in this state is not recommended.
>
>[^2-2]: Although ENTRY uses only the 0x80–0xBF range for title character codes, some song data uses codes in the 0xC0–0xDF range for uppercase letters in the title section. This difference may stem from direct file editing by users at the time or from custom-built utilities. For example, Integer BASIC's ASC() function returns 0xC1–0xDA for uppercase letters, a user-written tool for modifying the title section that directly POKEd the values returned by ASC() would produce exactly this kind of data. It may also reflect the data-creation environment, such as the tools or computer model used: the combined manual mentions "ENTRY2" (for the Apple III) and software for editing ALF files from the command line. I have not verified either explanation. In any case, ENTRY simply transfers the data directly into screen memory without validating its contents. Note that due to hardware limitations, the original Apple II and Apple II+ cannot display lowercase letters.

---

## 3. Command Details

Commands are assigned as follows. The basic structure is "1-byte command + 2-byte parameters", but one command added in later years (`0xCD`) is an exception in its parameter structure.

| Command | Name | Description |
| :--- | :--- | :--- |
| `0x00`–`0xBF` | Pitch command | Specifies the frequency and duration of a note |
| `0xC0` | Rest | Specifies the duration of silence |
| `0xC1` | GAP | Sets the release timing (envelope related) |
| `0xC2` | TRANSPOSE | Transposition setting |
| `0xC3`–`0xC7` | Envelope settings | Specify the tone (volume change) |
| `0xC8` | CHANNEL | Output channel routing setting |
| `0xC9` | CALL | Subroutine call |
| `0xCA` | RETURN | Return from a subroutine |
| `0xCB` | STOP | End of a part |
| `0xCC` | TEMPO | Specifies playback speed (not usable on the MC1) |
| `0xCD 0x00` | FUZZ | Noise generator control (not usable on the MC16) |
| `0xCD 0x01` | RATE | Playback speed adjustment (described only in the combined manual) |
| `0xCE`–`0xFA` | Undefined | (does nothing) |
| `0xFB` | QUATER | Specifies the number of Ticks per quarter note in the score |
| `0xFC` | KEY | Specifies the key of the score |
| `0xFD` | TIME | Specifies the time signature of the score |
| `0xFE`, `0xFF` | END | End of performance |

---

### Pitch Commands (0x00–0xBF)

For a pitch command, the command itself indicates the pitch of the sound, and its 2 parameter bytes represent the duration of that sound. In that sense a pitch command has essentially the same meaning as a note.

The pitch uses only the 7 bits other than the LSB of the pitch command and is expressed in semitone steps (semitone value = command >> 1).

The least significant bit is treated as auxiliary information needed when the data is displayed as a score, and is ignored during playback. The correspondence between pitch and command is as follows.

| Command | Scientific notation | ENTRY display | Note name / description |
| :--- | :--- | :--- | :--- |
| `0x00` | A0 | AN0 | (La) The lowest note, approx. 27.5 Hz |
| `0x04` | B0 | BN0 | (Si) |
| `0x06` | C1 | CN0 | (Do) |
| `0x0A` | D1 | DN0 | (Re) |
| `0x0E` | E1 | EN0 | (Mi) |
| `0x10` | F1 | FN0 | (Fa) The lowest note that can be entered directly on the MC16 ENTRY screen |
| `0x14` | G1 | GN0 | (Sol) |
| `0x18` | A1 | AN1 | (La) |
| `0x1C` | B1 | BN1 | (Si) |
| `0x1E` | C2 | CN1 | (Do) The lowest note that can be entered directly on the MC1 ENTRY screen |
| `0x22` | D2 | DN1 | (Re) |
|  Below this, add 24 to the command for each octave up |
| `0x4E` | C4 | CN3 | (Do) Middle C |
| ... | ... | ... | |
| `0x60` | A4 | AN4 | (La) International standard pitch (440 Hz) |
| ... | ... | ... | |
| `0x88` | F6 | FN5 | (Fa) The highest note that can be entered directly on the ENTRY screen |
| ... | ... | ... | |
| `0xBE` | G#8 | GS7 | (Sol#) The highest note, approx. 6644.9 Hz |

The notes A–G listed above correspond to the white keys of a piano, and the notes for the black keys are assigned values between these numbers.
For example, the black key between A0 and B0 is `0x02`, and the black key between D1 and E1 is `0x0C`. There is no black key between E and F or between B and C, so no intermediate value can be chosen there either (for example, command `0x0F` has its lowest bit ignored during playback, so it sounds the same as `0x0E`).

The least significant bit is ignored during playback, but it affects the display when entering a score. If you attach a ♭ (flat) to a white-key note in the "ENTRY" program, the file receives the command for that white key minus 1. For example, adding a flat to the E at `0x0E` enters `0x0D` and displays it that way, but during playback the sound is that of `0x0C`, with the lowest bit cleared.

Sharps are somewhat more involved: for a note with a black key a semitone above it, `+2` is applied, and if the semitone above the original white key would be the next white key, the command entered in the file is `+3`. With this specification, the score can preserve accidentals (sharps and flats) exactly as the user wrote them, while playback yields the correct pitch simply by ignoring the lowest bit.

Regarding octaves, the "scientific pitch notation" normally called international notation numbers the octave starting from the lowest C of a piano as 1, but the octave numbers shown in the "ENTRY" program are not this international notation: please note that the octave number changes between G and A.

#### Note Duration

A pitch command carries a parameter of 2 bytes specifying for how many Ticks the command should last.

When the specified number of Ticks has elapsed, execution of the command completes and moves on to the next command, but how much real time one Tick corresponds to is based on the suggested speed recorded in the file footer described above.
There is no particular limit on the duration parameter, and values from 0 to 65535 are possible.

An important point is that **"the time specified by the pitch command" is not necessarily "the time the sound keeps sounding."**
Executing a pitch command reinitializes the part's volume envelope and starts the ATTACK sequence (starts the sound), but how long the sound actually continues depends on the settings of the envelope's volume curve. Depending on the settings, the volume may decay in a time much shorter than that specified by the parameter, leaving the remainder silent. Even in that case, however, the next pitch command is not executed until the number of Ticks specified by the pitch command has elapsed.

---

### Rest (0xC0)

Command `0xC0` indicates a rest. This command has no pitch specification, and only the duration parameter is meaningful.

Although a rest has no pitch, it also has the function of immediately putting the envelope controlling that part's output volume into the RELEASE state (on a keyboard, lifting the finger from the key).

---

### Transpose (0xC2)

The frequency corresponding to a pitch command is always modified by the TRANSPOSE setting value before it is actually sent to the sound hardware. A pitch command can express only semitone steps, but the TRANSPOSE command's setting can be specified in quarter tones (50 cents), half of that. The effect is persistent and continues to affect the part's sound until TRANSPOSE is set again.

This makes it possible to produce sounds slightly off the normal scale (detuned), or sounds lower or higher than the notes you can enter directly on the screen of the score entry program ENTRY.

The specifiable range is 0 to 255: values 0–127 raise the pitch (the frequency goes up), while values from 255 down to 128 lower it. This shift value is stored in the lower byte of the command's parameter.

The upper byte of the parameter stores a mask used during playback.
Because "ENTRY" uses the lowest bit of the pitch command as auxiliary information for score display, this mask value is always set to `0xFE`.

The mask is applied to the pitch command before the pitch is shifted by the transpose. As a result the pitch command becomes a semitone-step number. After that, the quarter-tone-step shift value is added (or subtracted).

The "PERFORM" program has a frequency table with 24 entries per octave and can therefore produce notes a further half-semitone apart. So if you set `0xFF` in the upper byte as the mask (for example, by using the POKE command), the lowest bit is interpreted as-is as a quarter-tone-step note during playback.

The MC1 differs from the MC16 in oscillator specifications, so the lowest frequency it can produce is different. In the "PERFORM" program for the MC1, if the note to be sounded as a result of TRANSPOSE is below 30, it is automatically increased by `+24` (raised one octave) until it is 30 or greater.

---

### Envelope Settings (0xC1, 0xC3–0xC7)

An ALF file contains commands for envelope control within the song data. The commands in this category are GAP (`0xC1`), ATTACK (`0xC3`), DECAY (`0xC4`), VOLUME (`0xC5`), SUSTAIN (`0xC6`), and RELEASE (`0xC7`).

When executed, these commands do nothing other than save their accompanying 16-bit parameter to memory as the respective setting. Only when a pitch command is subsequently executed are they used as the settings of the software envelope generator (EG), and they control the change in volume within the time allotted to the note. These effects also persist until new settings are made.

For how the envelope settings are actually used, see "[4. Envelope Control in Detail](#4-envelope-control-in-detail)".

---

### Channel Setting (0xC8)

This command selects which oscillator on which synthesizer board each part edited on screen is assigned to. Each part of the song data pointed to by the header always begins with this command.

In the ALF system, a minimal single board gives mono output, but when multiple synthesizer boards are used, the output can be divided into stereo (L and R output channels). Restrictions fixed in advance by the hardware cannot be changed later by software,[^3-1] but there is some freedom in choosing which part goes to L or R, and this can be changed with this command.

In the "ENTRY" program this command is entered by default and cannot be deleted. Each time a part is added, the command's parameters are changed automatically, and when the user changes settings with the STEREO command in the program, they are converted into the appropriate setting parameters and the channel settings of all parts are updated to match. This content is stored in the second byte of the accompanying parameters. It can be regarded as the logical specification of sound image positioning set within the song data.

The first byte of the parameters is the byte that the "PERFORM" program actually refers to during playback; immediately after a part is added and initialized in the "ENTRY" program, it contains `0x00`.

To minimize processing during playback, the "PERFORM" program looks only at the first parameter byte to learn the concrete I/O address of the oscillator to access. Therefore, to play a song, the channel assignment must be read from the second parameter byte, and a value recalculated to match your own system's hardware configuration must be written into the first byte beforehand.

When playing from within the "ENTRY" program, the program performs this recalculation and calls the "PERFORM" routine to play.[^3-2] If you save a song that has been played once, the first-byte value at that time is recorded as well, but it is recalculated again next time.
If you want to play directly with "PERFORM" without going through the "ENTRY" program, you must first play using an "ENTRY" program configured for the same system setup, then save the music file (which will now include the pre-calculated first-byte value). Alternatively, the necessary conversions can be performed by a BASIC program that runs at startup.[^3-3]

---

### Subroutine CALL and RETURN (0xC9, 0xCA)

Subroutines are a distinctive feature of the ALF system: small program fragments that are used repeatedly and can be called from the main command sequence as needed.

Early personal computers can be said to have required users to do their own programming, and BASIC was a widely used programming language at the time; the subroutine feature was also the minimum needed to program efficiently in BASIC.
Since the Apple II had BASIC built in from the start, introducing the concept of subroutines into music software was easy for users to understand, and it became a powerful feature.

For these subroutines, ALF provides the CALL and RETURN commands.

CALL (`0xC9`) is the command that specifies a particular subroutine and jumps to it. When a subroutine is added in the "ENTRY" program, RETURN (`0xCA`) is always inserted automatically at its end (RETURN is not a command the user enters directly, but it is always placed at the end of a subroutine).

When command execution proceeds after the jump and reaches RETURN, control returns to the command following the CALL in the calling command sequence.

Subroutines are assigned a unique number from 0 to 99 across the whole system by the "ENTRY" program and do not belong to any particular part.
If another part has the same phrase, there is no need to enter it separately; by preparing it as a common subroutine, it can be called with CALL from any part at any time. This is one reason subroutines are useful. Of course, if a part such as a bass part has many repeated phrases, the same subroutine can also be called many times from a single part.

For how the subroutine feature is implemented, see "[5. Calling and Returning from Subroutines](#5-calling-and-returning-from-subroutines)".

---

### End of Part (0xCB)

STOP (`0xCB`) is placed at the end of each part's command sequence. It is the command that instructs the part to stop progressing; if it is executed during playback, that part stops there and reads no further commands (this does not affect the operation of other parts).

An important point is that **even if command execution stops at STOP, the envelope generator keeps running.** To prevent unexpected behavior after STOP, some kind of rest must always be placed before STOP.

The parameters accompanying this command are not used. At the end of the part with the highest number in the file, the END command is placed instead of STOP.

---

### Tempo Command (0xCC)

The ALF synthesizer (MC16) has an operating mode called "Timing Mode," which uses one of its internal oscillators (normally used for musical tones) as a timer to control the playback tempo, instead of the game paddle timer.

This reduces the number of channels that can sound, but in exchange it allows an accurate Tick interval to be set in advance as a number, without relying on paddle operation.
Because the command is embedded as part of the song data, it is also possible to control the Tick interval dynamically during playback.

This command affects the playback speed of all parts, regardless of which part executes it. The setting value is specified as a 16-bit parameter in units of 1/1,782,000 second (approx. 0.561 μs).

On the MC1, this TEMPO command can no longer be used because of the difference in hardware structure.
I cannot verify this since the actual software is unavailable, but the version of 'ENTRY' described in the combined manual appears to have implemented a RATE command as a replacement.
In that manual, it is described as "the TEMPO command is no longer used; convert with `RATE = TEMPO/19.17 − 1 − 11 × (total number of parts)`."

---

### Noise Generator Control (0xCD, 0x00)

This command was **added with the MC1 (manual Part Number 11-1-1A)**, whose sound chip has a noise function, and it turns the volume control of the chip's built-in noise generator ON/OFF (on the earlier MC16 system it is an undefined instruction).

This command also has a major structural exception. All other commands are made up of "1-byte command + 2-byte parameters," but this command is **"2-byte command + 1-byte parameter."** The command extends through the `0x00` that follows `0xCD`; if that byte is anything else, the command is not recognized as the FUZZ command.

In the ALF system, each of the nine parts has a software envelope generator, and these are normally assigned to the regular oscillator (tone) output.
This command disconnects the tone EG from the oscillator and instead switches it over to controlling the volume of the noise generator. If you switch while sound is coming from the oscillator, that sound will stay on, so you must switch after the sound has faded. The same applies when switching from noise back to normal mode.

The accompanying parameter is `0` for noise off and `96 (0x60)` for noise on.[^3-4]

Incidentally, when I checked the commands used in about 1,000 ALF-format song files, about 100 of them used this command.

---

### Playback Rate Adjustment (0xCD, 0x01)

Setting the playback speed uniquely through the song file itself, by software, was achievable on the original MC16 by using Timing Mode and the TEMPO command.
On the MC1, Timing Mode became unavailable because of the hardware change, but according to the **1983 combined manual (Part Number 11-1-1C)**, a RATE command was implemented that achieves software tempo changes by a method different from the TEMPO command. (I have not verified this command with the actual software.)

Like the FUZZ command, this command has an exceptional structure: "2-byte command + 1-byte parameter." (If the byte following `0xCD` is not `0x01`, the command itself is invalid.)
The parameter of the RATE command can be set to a value from 0 to 255.
The unit of this setting is approximately **10.7 μs**, the same as paddle speed setting, but unlike the Suggested Speed, the value to set must be found with the following formula:

　**SPEED − 11 \* (number of parts)**

For example, to set a speed of 200 in paddle terms for a song with 3 parts, 200 − 11 × 3 = 167, so 167 must be specified in the RATE command.
It appears that you can change the tempo during playback by increasing or decreasing this value.

I do not know when this command was implemented, but the MC1 manual (Part Number 11-1-1A) contains no mention of it.
At that time, upgrading a program once released was not as easy as it is today, so even if the latest version had this feature, existing users likely did not know about it. I checked about 1,000 ALF-format song files I have on hand, but found no song that used this command.[^3-5]

---

### Undefined Instructions (0xCE to 0xFA)

The functions of these commands are undefined, and they are ignored (without an error) when executed by the bundled "PERFORM" program.

However, since the "ENTRY" program provides operations to insert and delete them in the song data as commands, they can be used if you prepare a playback program that supports these commands yourself.

---

### Score Commands (0xFB, 0xFC, 0xFD)

These commands relate only to screen display in the "ENTRY" program and are ignored during playback.

* **QUATER (`0xFB`)**
  A command that specifies in advance how many Ticks a quarter note in the score equals; the default is 240.
  In this state, when you enter a quarter note in the score, `0x00F0` (240 in decimal) is set in the duration parameter of that pitch command.
  Using this as the reference, entering a half note gives 480 as the duration, and an eighth note gives 120.

* **KEY (`0xFC`)**
  Specifies the key signature.
  When the first parameter byte is `0x00`, the score is displayed in C major.
  Otherwise, if the MSB of the parameter is 0, flats are applied, and if it is 1, sharps are applied. The lower 3 bits indicate the number of sharps or flats, in the range 0 to 6.
  For example, `0x83` is displayed by the "ENTRY" program as A major, with three ♯ on the score.
  The second parameter byte is not used.

* **TIME (`0xFD`)**
  Specifies the time signature of the score.
  The 2 parameter bytes are treated as the numerator and denominator of the time signature, respectively.
  The valid range for both the numerator (first byte) and the denominator (second byte) is 1 to 16. If any other number is specified, it can cause unpredictable behavior in the program when the file is loaded into the "ENTRY" program.
  If there is no TIME setting, the "ENTRY" program displays the score in 4/4.

---

### End of Performance (0xFF and 0xFE)

The part with the highest number in the file (the part placed last) always ends with this END command (`0xFF`). When this command is executed, the performance ends regardless of the state of the other parts.

When the "ENTRY" program starts up, or when a new part is added during entry, this end-of-performance command is automatically inserted at the end of that part.
What this means is that even after you have already entered a fair number of notes, if you add a new part and immediately try to play with the PLAY command, the highest-numbered part has no notes, so END ends the performance at once. This is surprising at first, but the other parts have not vanished: as you enter notes in the last part, the other parts "come back to life" to match its length.

`0xFE` is not used as a command and is not an official end command, but if `0xFE` is executed as a command, it behaves exactly the same as `0xFF`.

In both cases, the parameters are not used.

> [^3-1]: You cannot assign arbitrarily, such as making all nine parts L. When producing 6 voices with two synthesizer boards, three parts must be assigned to L and the remaining three to R. Similarly, with three synthesizer boards, three parts must be assigned to L and three to R, and the remaining three parts must be set to M (Middle: meaning output to both L and R).
>
> [^3-2]: The ENTRY program includes a built-in PERFORM program, so there is no need to provide a separate PERFORM program. While the built-in PERFORM is functionally identical to a standalone PERFORM program, it has been modified to also invoke routines within the ENTRY program that handle graphical displays during playback. A standalone PERFORM program contains only the code responsible for sound generation.
>
> [^3-3]: The first parameter byte is set to the number (0–7) of the physical Apple II peripheral card slot in which the synthesizer card is inserted × 16, plus the channel number within that card (0–2). This value is used as-is as the address the Apple II's CPU uses to access the hardware when PERFORM runs.
> The second byte specifies the assignment for when there are two synthesizer cards (upper 4 bits) and for when there are three (lower 4 bits). For example, when playing on a system with three synthesizers capable of up to 9 voices, looking only at the lower 4 bits of the second parameter byte tells you on which board (b3, b2) and which channel (b1, b0) that part should sound.
> Likewise, when playing with two boards, the upper 4 bits b7, b6 specify the board and b5, b4 specify the channel.
> On the MC1, a single board can produce 9 voices, so only the setting for three boards is meaningful.
>
> [^3-4]: There is one noise generator per sound chip, so a total of three can be used: one of the parts specified as L, one of those specified as M, and one of those specified as R.
> Furthermore, the oscillator (counter) that controls the period of the white noise is available only on Channel 2 (the last channel) of each sound chip. 
> Therefore, when using FUZZ, it is necessary to declare in advance which part will use the noise generator so that the selected part can be assigned to Channel 2.
> In the ENTRY program for MC1, the STEREO command has been extended to support this feature. When specifying the L, M, and R parts, up to three identical letters may be used, and one of them can be marked with an asterisk (*). The part marked with * will be assigned to the channel that has access to the noise generator.
>
> [^3-5]: The combined manual shows many changes and additions that were not described before. The speed setting that the "ENTRY" program had called "SUGGESTED SPEED" was renamed "INITIAL SPEED." Also, the **PLAY** command that starts playback gained a form, **PLAY:P**. According to the manual, there are two ways to specify playback speed: the **PLAY:P** form "selects the playback speed continuously with the paddle," while plain **PLAY** "selects the playback speed with INITIAL SPEED and the RATE command." The mechanism of the RATE command is unknown, but the split at the playback start command may be because the content of the patch to PERFORM had to change accordingly. Although the manual explains that "the speed can be changed during playback," it is unclear whether this command solves the problem of needing paddle operation during automatic continuous playback.

---

## 4. Envelope Control in Detail

The EG (envelope generator) of ALF controls only volume; it cannot be applied to frequency or tone. It was also designed around the digital processing speed of the time, which by today's standards is not fast, so please note that its usability differs considerably from the settings on a typical synthesizer.

ALF was developed in an era when analog synthesizers were mainstream, and even then synthesizers allowed intuitive envelope settings through the "ATTACK TIME," "DECAY TIME," "SUSTAIN LEVEL," and "RELEASE TIME" knobs on the ADSR panel. In ALF, however, every setting must be made numerically, and you have to work out the settings by imagining how an internal 16-bit unsigned value called Loudness changes at every Tick.

### Current Loudness (CL) and Desired Loudness (DL)

The Current Loudness value (CL) is a number representing the volume level output by that part's oscillator at a given instant. It has a 16-bit range, far finer than the resolution of the hardware that controls volume. In addition, a number called Desired Loudness (DL) is set at the same time, as the target value that CL is to be brought to match by changing it at fixed intervals.

ALF's envelope generation judges which phase of the envelope it is currently in from the magnitude relationship between these two numbers, and controls the increase or decrease at every Tick using the setting values from the various commands. The processing steps of this envelope are as follows.

1. **Executing a pitch command**  
   At the start of the performance, in the first stage before sound is produced, there is silence, so CL starts at 0.  
   DL is set to the Volume setting value as the target of the Attack phase, in which the volume increases.  
   (The Volume setting specifies, in 16 bits, the maximum value Loudness can reach.)

2. **During Attack**  
   When `current loudness (CL) < desired loudness (DL)`, the envelope is in Attack.  
   To increase the volume, the Attack setting value is added to CL (that is, the Attack setting must be given not as a time but as an "increment").  
   If, as a result of the addition, CL is equal to or exceeds DL, Attack is finished, so DL is assigned to CL, and the Sustain setting value is set in DL as the new target.  
   (To enter the following Decay, the condition Sustain setting < Volume setting must hold.)

3. **During Decay**  
   When `current loudness (CL) > desired loudness (DL)`, the volume is decreasing.  
   The Decay setting value is subtracted from CL (that is, the Decay setting is the absolute value of the negative increment during Decay).  
   If, as a result of the subtraction, CL is equal to or below DL, Decay is finished, so DL is assigned to CL.  
   (CL = DL = the Sustain setting value.)

4. **During Sustain**  
   When `current loudness (CL) = desired loudness (DL)`, that volume continues to be maintained.

5. **Release**  
   There are two triggers for the EG entering the Release phase.  
   One is when the command following a pitch command (note) is a Rest (`0xC0`) command.  
   Normally, when pitch commands follow one another, the Release phase does not occur and the next Attack begins during the previous note's Sustain, but if the next one is a rest, the sound does not cut off abruptly; it shifts to the Release phase and starts to decay (the "afterglow" of the previous note remains).  
   At the start of Release, CL starts from the Sustain setting value and DL is set to 0. This state satisfies the condition "current loudness CL > desired loudness DL," so in the actual processing it is handled in exactly the same way as Decay. CL is reduced by the Release setting value each Tick, and if CL reaches the target of 0, it becomes "CL = DL," so silence is maintained, just as with Sustain.

6. **Gap**  
   The other trigger for the EG entering the Release phase is early Release due to the Gap setting.  
   During envelope generation, the system subtracts from the remaining number of Ticks allotted to that pitch command (note) every time one Tick elapses. When the remaining Ticks run out, the next pitch command becomes executable, but if before that the remaining Tick count becomes equal to the Gap setting value, Release is forcibly started at that moment (that is, the Gap setting is a remaining-Tick count).[^4-1]  
   By setting this Gap appropriately, Release can begin earlier than the time set in the pitch command, producing an expression like staccato, in which the sound disappears for the rest of the allotted time.[^4-2]

### Changes in Current Loudness (CL) During Song Playback

The above is the schematic course of envelope change, but in an actual song the volume does not always start from 0 at the timing of a note. Rather, it is normal for the next note to arrive while the sound of the previous note is still sounding.

If at this point the volume were always reset to 0 at the start of a note before beginning ATTACK, then especially in fast-tempo passages the next note would come again long before the volume reached the target Volume level, and the volume would remain low throughout. A phenomenon in which volume changes extremely with the song's tempo sounds quite unnatural.

In ALF, CL is forcibly reset only at the start of song playback.
Whatever state the envelope is in, a pitch command sets DL to the maximum volume (the Volume setting), sets only the post-target decay rate (the Decay setting) and the volume to be maintained afterward (the Sustain setting), and does not change CL.

When CL is already smaller than DL, this gives almost the same result as a normal ATTACK, and even when CL has not yet dropped, its volume is not reset, which avoids an unnatural drop in volume level.

A side effect of this method is that if the next pitch command is executed while the previous note's volume (CL) is still high, the envelope moves to Decay with little or no perceptible Attack, so in fast passages the Attack of each note is not sharply separated and the passage sounds connected as a whole, producing a legato-like effect. When you need a distinct ATTACK, as when repeating the same note, you need to work around it, for example by adjusting the envelope settings in the song data to an extent where the volume drop is not noticeable.

### Initial Envelope Settings

The default envelope setting values entered when the ALF "ENTRY" program starts up differ somewhat depending on the software version, and are as follows.

| Parameter | ALF 13-3-1b | ALF MC1 13-3-8A |
| :--- | :--- | :--- |
| ATTACK | 8192 | 8192 |
| VOLUME | 55000 | 55000 |
| DECAY | 50 | 25 |
| SUSTAIN | 0 | 0 |
| RELEASE | 50 | 1500 |
| GAP | 65535 | 20 |

ATTACK reaches VOLUME on the 7th Tick, so it rises quite sharply, and then a long decay by DECAY follows.
Because the SUSTAIN level is 0, this decay continues until the sound disappears.
A RELEASE value is set, but if the volume has already dropped fully, there is no RELEASE.
Also, the 65535 in the GAP setting is the maximum value that can be expressed in 16 bits, and it is the setting used when the GAP function is not in use.

Although the tones are entirely different, the envelope takes a shape like a "piano." If SUSTAIN is set to 50000 here, it becomes a "pipe organ"-like envelope with a lingering sound.

> [^4-1]: The ALF manual states "GAP:65535 is used when no automatic release stage is desired." A question this raises is what happens if there is a note whose length is 65535. In ALF's "PERFORM," the Tick counter is decremented by 1 immediately after a note command is executed, and on the next Tick the remaining Tick count is first compared with the Gap value and only then counted down, so even a note of 65535 Ticks will not suddenly match the Gap value. Also, because of the −1 count at the start, the end of the Ticks allotted to a note is judged not when the remaining Tick count reaches 0 but when it passes beyond that and underflows (when it becomes `0xFFFF`).
>
> [^4-2]: If a STOP command is executed before the remaining Tick count and the Gap setting coincide, the trigger for that part's envelope to move to the Release phase is lost. If CL is 0 at that time there is no problem, but if this happens while sound is being produced, the sound may keep going for a long time. In ALF, software envelope control and execution of commands within a part are separate processes, so even if command execution stops at STOP, envelope processing continues. In this case the Tick count eventually passes 0 and keeps counting down from the `0xFFFF` side (this does not become a trigger for moving to RELEASE), and the result is that the sound continues after STOP until it eventually matches Gap. This problem can be avoided by always placing a rest at the end of a part so that it reliably moves to the Release phase.

---

## 5. Calling and Returning from Subroutines

### Handling in the "ENTRY" Program

For a user to use the CALL command in the "ENTRY" program, the subroutine to be called must be prepared beforehand (a CALL command to a nonexistent subroutine causes an error and is not accepted).

For example, if at the "ENTRY" program prompt you run a command like "`SUB:10`", specifying an unused subroutine number from 0 to 99, the program automatically prepares an area to store a new subroutine and makes it callable by that subroutine number. If you specify a number that already exists, only the contents of that subroutine are displayed and no new subroutine is created.

At this time the user can create a new subroutine by specifying any number, without any requirement such as consecutive numbering from 0. Also, when calling it with the CALL command, the call is made by subroutine number rather than by the address where the actual subroutine is located (this is the same approach as a user being able to use arbitrary line numbers in a BASIC program). The "ENTRY" program maintains a table mapping subroutine addresses within the song file to the subroutine numbers in use, and subroutines for unused numbers are not generated in the file.

An important point to note is that this subroutine number is a temporary number assigned by the "ENTRY" program as a UI for the session, and **no information about number assignments is stored inside the song file**.[^5-1]

Once a saved file is loaded again, the assignment information is lost. Because the "ENTRY" program builds a new table, it reassigns (renumbers) numbers sequentially from 0 to the subroutines it finds in the file. If the user had specified non-consecutive numbers, the UI subroutine number assignments are changed on the spot by the "ENTRY" program, on its own.
For example, if a song has only one subroutine, number 10, then during that session only "`CALL:10`" can be entered as a command. When it is reloaded, the subroutine number changes to "0," and the CALL commands are likewise displayed as "`CALL:0`".

---

### Subroutine Structure

To implement subroutines, a mechanism is needed to remember the place from which CALL was made (the return address) and to return correctly with the RETURN command to the location of the instruction after the CALL.

At the CPU level a stack area is normally used, but **the ALF format has its own distinctive structure in which it does not use a stack and instead records the return address in a "separate buffer area provided for each subroutine within the file."**[^5-2]

Looking closely at an individual subroutine generated by the "ENTRY" program, it is made up of the following two areas:

* **Front buffer area (for storing return addresses)**  
  This is not commands but an area that initially holds consecutive `0xFE` bytes. Its length is reserved to be "**at least 1 byte longer than the number of parts used in the whole song × 2 bytes, and a multiple of 3**."[^5-3]

* **Subroutine body**  
  A normal command sequence follows the buffer, and at the end is the RETURN (`0xCA`) command automatically inserted by the "ENTRY" program.

---

### Execution Flow of CALL and RETURN

The parameter of CALL (`0xC9`) is a relative address (offset value) with the start of the file as 0, but more precisely it holds **"an address pointing inside the front buffer area attached to that subroutine."**
Note that this is neither "the start address of the subroutine body's command sequence" nor "the start address of the front buffer area."

When executing CALL, the program first calculates where the return address (the address containing the instruction following the CALL command) should be saved, as follows:

$$\text{Return address save location} = \text{CALL parameter} + (\text{own part number}(0\sim8) \times 2)$$

The part number is doubled because a return address occupies 2 bytes in the buffer. Since the buffer area reserves space to hold the return addresses of all parts, the write position differs for each part, so even if other parts call the same subroutine at the same time, overwriting of return addresses can be avoided.

Next, it calculates the start position of the subroutine body's commands and jumps there.

$$\text{Subroutine command start position} = \text{CALL parameter} + (\text{total number of parts in the file} \times 2)$$

At the end of the subroutine is RETURN (`0xCA`), and this parameter is also set to the same value as the CALL.
To return from the subroutine after processing, as with CALL,

$$\text{Return address save location} = \text{RETURN parameter} + (\text{own part number}(0\sim8) \times 2)$$

is used to find the part's own save area in the buffer, retrieve the address to return to, and jump there, which completes the RETURN.

---

### Restrictions on Using Subroutines

Buffer areas are not only reserved for all parts but are also prepared separately for each subroutine, so it is possible to call another subroutine from within a subroutine.

However, **if a subroutine makes a recursive call to itself, the return address is overwritten.** As a result that part repeats forever, but even in this case, if the highest-numbered part ends without making such a call, the playback program ends.[^5-4]

> [^5-1]: On the Apple II, in order to let users LOAD and SAVE data files by specifying just a file name, files are often deliberately saved not as binary data but with the attribute denoting a BASIC program. What is saved at this time is limited to a single contiguous memory area. In the ENTRY program the subroutine table uses 200 bytes starting at 0x4F38, immediately before address 0x5000 where the buffer storing the song data lies, so it seems it would be easy to save them together; perhaps the format in which a file starts with a header beginning with the total number of parts had been decided before the subroutine feature was implemented.
>
> [^5-2]: This structure is thought to be due to the harsh limitation that the Apple II's CPU, the 6502, has a fixed stack area of only 256 bytes, and conversely that this CPU can process indirect addressing instructions using index registers quickly.
>
> [^5-3]: The reason at least 1 extra byte is reserved is to make it easier to reconstruct the subroutine table when a file is loaded. As the calculation of a subroutine's execution start address shows, the extra area is always the first 1 or 2 bytes of the buffer area. That area is initialized to 0xFE and is not overwritten even after playback. When loading in the "ENTRY" program, starting immediately after the header, it scans every 3 bytes, doing the following: "if it starts with 0xFE, add an entry to the table and skip the buffer area." What it checks at that time is only two things: "whether it is 0xFE" and "whether it has reached the start position of Part 0 (which is always stored at buffer addresses 0x5001 and 0x5002)."
>
> [^5-4]: If you intentionally want to use such an infinite loop, the commands executed within the subroutine must include at least one command that consumes time (a note or a rest). If an infinite loop containing no notes or rests at all is executed, control never passes to the other parts and the progress of all parts in the playback program stops.

---

## 6. About the POKE Command

The POKE command is a command entered from the keyboard in the Apple II ENTRY program (there is no command called POKE inside an ALF file).

For example, if you type the command `POKE:224,85,170` from the keyboard, the undefined command `0xE0 0x55 0xAA` is embedded in the on-screen score as a special note.
It can be deleted just like ordinary notes and envelope setting commands.

If the entered command is the same as an existing command, it is displayed on screen as an ordinary note or setting parameter.
This is mainly used when entering notes of special lengths or notes in a range that cannot be entered directly.

---

## 7. About Timing Mode

This is also somewhat apart from the ALF file format itself, but the ALF system (MC16) on the Apple II has a special operating mode called Timing Mode, in which songs are played at a predetermined tempo using the TEMPO command in the song data, without setting the speed with a paddle.

Even the smallest of today's computers has a built-in timer for knowing the passage of time, but the Apple II has no such function.
For playing music at a steady tempo, this is a major obstacle. ALF solved it by **repurposing the RC timer for the game paddles** that comes standard on the Apple II. It took as its reference not a digital timer rewritable by a program, but an analog timer with a variable resistor, originally intended for input in games such as PONG.
This is why the user must match the game paddle to the number displayed before playback starts. Without realizing it, the user had been assigned the job of manually adjusting the hardware timer that sets the pace of the performance.
But this method has one big problem. It was fine while song data was being loaded one at a time from cassette tape, but even once floppy disks made it possible to load song data one after another, human operation was required every time, so automatic playback was not possible.

Timing Mode provides a means of solving this.
Using it requires a simple hardware extension,[^7-1] which makes it possible to use one of the oscillators as a timer that sets the performance tempo.[^7-2]

Normally the ENTRY program asks for paddle operation before playback begins, but if the song's Suggested Speed is set to 0, that step is skipped and playback starts immediately. After that, if a TEMPO command is placed at the beginning of the song, before the first note sounds, the value specified there as its parameter is written to the oscillator assigned for Timing Mode, which outputs Tick pulses at regular intervals. "PERFORM", the machine-language core playback program, receives those Tick pulses instead of reading the paddle timer and plays accordingly.

Timing Mode is needed when you want to play songs continuously without paddle operation, but it has the drawback that the number of voices is reduced by one as a result.[^7-3]
This feature also cannot be used on the MC1, whose hardware is different.

> [^7-1]: One method is to plug a small dedicated add-on board called the "Timing Mode Input Board," ALF part number 10-5-17 or 5-1-17A, into an expansion slot and connect it to the synthesizer, reading the timer state via the expansion slot. The drawback is that it requires one more expansion slot.
> Another method is to use the "Header to Header cable," ALF part number 10-1-8, to jumper the GAME I/O port on the Apple II motherboard to the synthesizer and read the timer state that way. This blocks the GAME I/O port, but a product called the "Game I/O Socket Extender," ALF part number 10-1-9, was available to split the GAME I/O port so both could be connected at the same time.
>
> [^7-2]: Using Timing Mode also requires preparation on the software side. The "PERFORM" program, whose listing appears in the MC16 manual, does not automatically determine during playback whether it is in normal mode or Timing Mode. To use Timing Mode, you must either prepare a playback program modified and saved for it in advance, or load the PERFORM program into memory from the BASIC program run at startup and then rewrite (patch) its machine-language instructions so that it receives the Tick pulses from the oscillator instead of reading the paddle timer.
>
> [^7-3]: When Timing Mode is used, one oscillator channel is consumed to generate the Tick pulses. To keep the timing pulses from being heard as noise, this channel must be left without a part assigned.
> The board that generates the pulses is fixed in advance for each board configuration, following the specification of the ALF software. With one board (3 voices) it is that board; with two boards (6 voices) it is the board in the higher slot number (the one responsible for the R output); and with three boards (9 voices) it is the middle board (the one responsible for the M output). Of the three oscillator outputs OUT0, OUT1, and OUT2 of that board, the signal of OUT0 is taken and used.
> When the "ENTRY" program for MC16 assigns oscillators to parts with the STEREO command, it assigns them in the order OUT2 → OUT1 → OUT0. Therefore, to keep OUT0 free, it is enough to leave the third part unused with one board, to use no more than two parts on R with two boards, and no more than two parts on M with three boards. This specific assignment order applies only to the MC16; in the MC1’s "ENTRY" program, assignments are made in ascending order

---

**"ALF File Format Brief Explanation" Version 1.0 — November 21, 2026**
Copyright (c) 2026 Masato Negishi

This manual is an English translation of the original Japanese "「ALF File Format 簡解」Version 1.0" and is licensed under the Creative Commons Attribution 4.0 International License (CC BY 4.0).
https://creativecommons.org/licenses/by/4.0/
