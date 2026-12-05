# MIDI to ALF Converter (`midi2alf`)

A MIDI → ALF converter. It reads a standard MIDI file and writes an `.alf` song file in the format used by the ALF Music Card (MC16 / MC1) software for the Apple II.

Version 1.0 — Copyright (c) 2026 Masato Negishi

## Features

- Merges the notes of **all MIDI tracks and channels** into one timeline and dynamically assigns them to up to **nine monophonic ALF parts**.
- Writes a configuration `.json` next to the output file (title, speed, stereo layout, transpose, per-part envelopes) so you can tune the result and re-run.
- Envelope and other settings can be embedded in the MIDI file itself through **System Exclusive messages** (e.g. `GAP:20`).
- Optional velocity → `VOLUME` conversion with an adjustable gamma curve.
- Optionally writes a compact `.ton` file (Tony only, via `alf2ton.py`).
- Usable both as a **script** (set the MIDI path in the "Settings" section and run it, e.g. from Thonny) and as a **Python module**.

## Requirements

- Python 3
- [`mido`](https://pypi.org/project/mido/) (`pip install mido`, or Thonny: *Tools > Manage packages*)
- `alf2ton.py` in the same folder — only if you enable `.ton` output

## Quick start

1. Open `midi2alf.py` (for example in Thonny) and set the path of your MIDI file in the "Settings" section near the top:

   ```python
   MIDI_PATH = r"C:\music\song.mid"   # Source MIDI file
   ```

2. Run the script.
3. `song.alf` and `song.json` are written to the same folder as `song.mid`.

If `MIDI_PATH` is left as `None`, the script prints a message and exits without converting anything.

To change the output locations, set `OUTPUT_ALF_PATH` and `CONFIG_PATH` in the same section. If they are `None`, the `.alf` file takes the MIDI file's name and folder, and the `.json` file takes the `.alf` file's name and folder.

## Using it from Python

```python
import midi2alf
```

### `convert_midi_to_alf_file()` — MIDI file in, `.alf` file out

```python
path = midi2alf.convert_midi_to_alf_file("song.mid", verbose=True)
# -> Path("song.alf"); song.json is created or updated next to it
```

```python
midi2alf.convert_midi_to_alf_file(
    "song.mid",
    output_path="out/song.alf",     # default: same name as the MIDI file, .alf
    config_path="out/song.json",    # default: same name as the output file, .json
    max_parts=9,
    verbose=True,
    ton=None,                       # True/False overrides export_options["ton"] in the JSON
)
```

If the JSON file does not exist, it is created from the MIDI metadata (track name → title, copyright notice) and the built-in defaults. If it exists but lacks some keys, only the missing keys are added; existing values are never changed. Returns the `Path` of the written `.alf` file.

### `convert_midi_to_alf()` — MIDI file in, bytes out

Does not write any files and does not read a JSON file.

```python
data = midi2alf.convert_midi_to_alf("song.mid")   # bytearray
open("song.alf", "wb").write(data)
```

```python
data = midi2alf.convert_midi_to_alf(
    "song.mid",
    paddle=200,                        # speed (suggested speed byte in the footer)
    title="MY SONG\nBY ME",            # up to 4 lines x 40 characters, separated by \n
    transpose=0,                       # signed 8-bit, in quarter-tone (50-cent) steps
    stereo="LMRLMRLMR",                # output PSG per part (L/M/R; "*" only for target="MC1")
    target="MC16",                     # "MC16" (default) or "MC1": which ENTRY's channel assignment to follow
    envelope_overrides={0: {0xC3: 4096, 0xC4: 20}},   # {part: {ALF command: value}}
    velocity_volume=True,
    velocity_gamma=1.0,
    verbose=False,
    warn_size=True,
)
```

Any argument left as `None` falls back to the built-in default.

### Helper functions

| Function | Purpose |
| :--- | :--- |
| `load_or_create_config(config_path, midi_path, verbose=False)` | Load (and complete) the configuration JSON; returns a `dict` |
| `config_title_text(config)` | Build the 4-line title string from a config `dict` |
| `config_to_envelope_overrides(config)` | Convert the config's `"envelopes"` into the `envelope_overrides` format |
| `part_sizes(data)` | Return the size in bytes of each part of an ALF binary |
| `midi_velocity_to_u16(velocity, gamma=1.0)` | Convert MIDI velocity (1–127) to `VOLUME` (0–65535) |
| `midi_note_to_alf_cmd(midi_note)` | Convert a MIDI note number to an ALF pitch command |

Using a config `dict` with the lower-level function:

```python
cfg = midi2alf.load_or_create_config("song.json", "song.mid")
data = midi2alf.convert_midi_to_alf(
    "song.mid",
    paddle=cfg["speed"],
    title=midi2alf.config_title_text(cfg),
    target=cfg["target"],
    stereo=cfg["stereo"],
    transpose=cfg["transpose"],
    envelope_overrides=midi2alf.config_to_envelope_overrides(cfg),
    velocity_volume=cfg["export_options"]["velocity_volume"],
    velocity_gamma=cfg["export_options"]["velocity_gamma"],
)
```

## Configuration JSON

```json
{
    "title": { "0": "MY SONG                                 ",
               "1": "", "2": "", "3": "" },
    "copyright": "(taken from the MIDI file, if present)",
    "speed": 200,
    "target": "MC16",
    "stereo": "LMRLMRLMR",
    "transpose": 0,
    "export_options": {
        "velocity_volume": true,
        "velocity_gamma": 1.0,
        "ton": false
    },
    "envelopes": {
        "0": { "ATTACK": 8192, "VOLUME": 55000, "DECAY": 50,
               "SUSTAIN": 0, "RELEASE": 50, "GAP": 65535 },
        "1": null
    }
}
```

The generated file pads each title line to 40 characters; shorter strings are accepted too.

| Key | Meaning |
| :--- | :--- |
| `title` | Four lines of up to 40 characters, shown by ENTRY/PLAY while the song plays. Lowercase letters are kept (every file written by this tool carries the Tony marker, so Tony does not "repair" them to uppercase); characters outside printable ASCII become spaces. |
| `speed` | Footer "suggested speed" byte. One ALF tick = `speed × 12 µs`. This sets the **tick length (timing resolution), not the tempo** — see [Speed](#speed). |
| `target` | Which ENTRY program's channel assignment to imitate: `"MC16"` (default) or `"MC1"`. See [Channel assignment](#channel-assignment). Missing in older JSON files: it is added as `"MC16"`, which keeps the previous behavior. |
| `stereo` | One letter per part: `L` = PSG0, `M` = PSG1, `R` = PSG2. Repeats if shorter than the part count. Parts sharing a PSG get its internal channels in the order of the chosen `target`. With `target` `"MC1"`, a `*` after a letter (for example `"LLL*MMM*RRR*"`) reserves channel 2 of that PSG for that part. The same setting also fills the two-board (six-voice) assignment. |
| `transpose` | Signed 8-bit offset in quarter tones, written as the `TRANSPOSE` (`0xC2`) command with high byte `0xFE`. |
| `export_options.velocity_volume` | Insert a `VOLUME` command whenever the note-on velocity changes. |
| `export_options.velocity_gamma` | Velocity curve. `1.0` is linear; above `1.0` lowers low velocities. Must be positive. |
| `export_options.ton` | Also write a `.ton` file (needs `alf2ton.py`). |
| `envelopes` | Per-part initial envelope, keyed by part number. `null` (or a `null` field) keeps the default. |

Setting priority: built-in defaults < JSON < SysEx messages in the MIDI file. A velocity-derived `VOLUME` overrides all of them from the first note onward.

## Settings inside the MIDI file (SysEx)

Put an ASCII string in a System Exclusive message (`F0 ... F7`):

| Message | Effect |
| :--- | :--- |
| `GAP:20`, `TRANSPOSE:2`, `ATTACK:8192`, `DECAY:50`, `VOLUME:55000`, `SUSTAIN:0`, `RELEASE:50` | Emit the matching ALF setting command |
| `TEC:AA,BB` | Extended command `AA` (must be `0xD0`–`0xEF`) with 16-bit parameter `BB`; other values of `AA` are ignored |
| `POKE:AA,BB,CC` | Write the three bytes `AA BB CC` into the command stream as-is, with no validation |

Names are case-insensitive, whitespace is ignored, and numbers may be decimal or hexadecimal (`0x2000`). A setting placed before the first note becomes that part's initial setting; later ones apply from that time onward. A SysEx message affects only the parts that received notes from its track (or all parts if its track has no notes).

## How the conversion works

- **Pitch:** `ALF command = (MIDI note − 21) × 2` (MIDI note 21 = A0 = `0x00`). Notes outside `0x00`–`0xBF` are clamped. No musical transposition is applied to the note numbers; use `transpose` instead.
- **Monophonic parts:** within a track, a new note cuts off the previous one. When assigning notes to parts, a free part that last played a note from the same track is preferred (keeps stereo routing consistent). If all nine parts are busy, the part that will become free first is stolen and its current note is cut off.
- **Timing:** note starts and ends are converted from seconds to absolute ALF ticks and written as the difference from the running tick position, so rounding errors do not accumulate over many short notes. Every note lasts at least one tick.
- **Part endings:** each part ends with a 1-tick rest followed by `STOP`, so the release always starts. The last part waits (with rests, including the release tail of every part) and then executes `END`.
- **No subroutines:** `CALL`/`RETURN` are never generated; every note is written out explicitly. Use an ALF editor afterwards if you want repeats.
- **Marker byte:** the first parameter byte of part 0's `CHANNEL` (`0xC8`) command is `0x94`, marking a file produced by this tool rather than on an Apple II.

### Channel assignment

The second parameter byte of each part's `CHANNEL` (`0xC8`) command holds two assignments:

- **Lower nibble** — three-board (nine-voice) setup, and the only one that matters on the Apple Music ][ (MC1): `(PSG index << 2) | channel`, taken from the `stereo` string.
- **Upper nibble** — two-board (six-voice) setup: bits 7–6 = board (0 = L, 1 = R), bits 5–4 = channel (0–2). Meaningless on the MC1.

The two ALF ENTRY programs hand out the channels of a PSG in different ways, and `target` selects which one is imitated in the lower nibble:

| | `"MC16"` (default) | `"MC1"` |
| :--- | :--- | :--- |
| Order of channels within a PSG | 2, 1, 0 | 0, 1, 2 |
| `*` after a letter | Not available (ignored with a warning) | Reserves channel 2 of that PSG for that part |

With `"MC16"`, channel 0 is used last. This matters for Timing Mode: the oscillator output OUT0 of one board is used for the tick pulses, so leaving a board's third part unused keeps it free.

With `"MC1"`, the part marked `*` is the only one on that PSG that can use the FUZZ (noise) command, which exists only on the MC1; the other parts of that PSG share channels 0 and 1. Only one `*` per PSG is accepted (further ones are ignored with a warning), and a `*` is ignored when `target` is `"MC16"`. This converter does not generate FUZZ by itself. If you need it, write it with `POKE` (for example `POKE:205,0,96` for noise on and `POKE:205,0,0` for off); an MC16 player simply ignores it.

The upper nibble is always derived from the letters only, the same way for both targets. A two-board setup has no `M` output, so `L` goes to board 0, `R` to board 1, and `M` to whichever board has fewer parts. A board holds at most three parts; if the requested board is full, the part moves to the other board. As long as the song has six parts or fewer, no two parts end up on the same board and channel. With more than six parts the two-board nibbles wrap around, which does not matter because such a setup cannot play more than six voices anyway.

If more parts are assigned to a PSG than it has channels, a warning is printed and the channels wrap around.

### Speed

**Changing `speed` does not change the tempo of the converted song.**

Think of `speed` as the unit marked on a ruler. The converter measures every note in real seconds and then writes it down in ticks. If you make the tick shorter, the same note simply takes more ticks; if you make it longer, it takes fewer. A two-second note stays two seconds either way, just as one meter is 100 cm or 1000 mm. So `speed` only changes how finely time is divided:

| | Shorter tick (smaller `speed`) | Longer tick (larger `speed`) |
| :--- | :--- | :--- |
| Timing resolution | Finer | Coarser (note starts/ends are rounded to a larger grid) |
| Tick counts in the file | Larger | Smaller |
| Load on the player | Heavier: the work for each tick must finish within the tick | Lighter |

The footer byte only tells the player how long one tick should be. In ALF, durations are stored as tick counts, so the tempo you hear depends on the tick length the player actually uses. On a real Apple II, set the paddle to the number shown at the start of playback; if you set a different value, the song plays faster or slower than intended (a smaller number plays faster). On the Apple II the usable range is roughly 150–255; if the tick is too short for the processing it has to do, the tempo becomes uneven.

In practice, leave `speed` at the default (`200`) unless you have a reason to change it. If you need a faster or slower song, change the tempo in the MIDI file instead.

The Apple II paddle resolution is about 10.7 µs, but this tool (and Tony) calculates with **12 µs** per unit. To match the 10.7 µs standard, change `speed` from `200` to `224`: the tick length is then nearly identical (200 × 12 µs = 2400 µs; 224 × 10.7 µs ≈ 2397 µs).

### Size warning

The playback side (Tony) has a song buffer of `0x7000` bytes (`SONG_BUFFER_SIZE`). If the converted data exceeds it, a warning with the per-part sizes is printed. When `.ton` output is enabled, the warning is based on the `.ton` size.

## Limitations

- Only the **first tempo** found in the MIDI file is used; later tempo changes are ignored.
- All tracks and channels are merged; drum channels get no special treatment.
- Pitch bend, control changes, and similar messages are ignored.
- Dense polyphony (more than nine simultaneous notes) causes voice stealing; a warning with the count is printed.

## License

 MIT License