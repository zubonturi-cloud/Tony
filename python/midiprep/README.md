# MIDI preparation tool (midiprep.py)

`midiprep.py` is a MIDI preparation tool intended to be run from Thonny. It analyzes a MIDI file's maximum polyphony (the maximum number of notes sounding at the same time) and creates a new MIDI file in which note events are distributed across separate MIDI channels and tracks.
The tool is intended to prepare MIDI files for conversion to the ALF format.

Version 1.0 — Copyright (c) 2026 Masato Negishi

---

## Why prepare a MIDI file?

The ALF synthesizer can play up to **nine notes simultaneously**. A MIDI file that exceeds this limit may still be converted, but the resulting playback can contain unnatural note cutoffs.

For the best results, prepare the MIDI file so that no more than nine notes sound at once. midiprep helps by:

- reporting the maximum simultaneous note count and its approximate location in the song;
- distributing note events across separate MIDI channels;
- writing each channel to its own MIDI track.

After running midiprep, use a MIDI editor to review and edit the generated file so that it contains no more than nine tracks, then convert it to ALF.

## Requirements

- Python 3
- [mido](https://mido.readthedocs.io/)
- tkinter (normally included with standard desktop Python installations)

## Installation

1. Open Thonny.
2. Select **Tools > Manage packages**.
3. Search for `mido` and install it.

## Usage

1. Open `midiprep.py` in Thonny and run it.
2. Select the MIDI file (`.mid`) to process in the file dialog.
3. midiprep reports the maximum number of simultaneous notes and the approximate measure and beat where that maximum occurs.
4. It creates a new MIDI file in the same folder, with `_split` appended to the original filename.
5. Review the generated file in a MIDI editor. If necessary, edit it to reduce the number of tracks to nine or fewer before converting it to ALF.

For example, processing `sample.mid` creates `sample_split.mid`.

If the file dialog is cancelled, the program exits without processing a file.

## What the analysis reports

The analysis combines note events from all MIDI tracks and calculates their absolute times in ticks. It tracks active notes and records the highest simultaneous note count.

The reported location includes:

- the measure number;
- the beat number within that measure;
- an approximate measure position as a decimal.

Time-signature changes are taken into account when calculating the location. If the MIDI file contains no time-signature event, the analysis assumes 4/4 time.

## How channel splitting works

The output file contains:

- one meta track for MIDI meta events;
- one MIDI track for each channel created by the splitter.

Note-on events are assigned to an available channel. The channel assignment is tracked by pitch so that a corresponding note-off event can be sent to the channel used for the matching note-on. When multiple notes of the same pitch are active, the matching note-off is assigned in FIFO order.

The number of channels created is based on the maximum polyphony measured in the input file. The generated tracks are a preparation aid; they are not a guarantee that the resulting MIDI file is ready for ALF conversion without further editing.

## Notes and limitations

- midiprep does not itself convert MIDI files to ALF.
- The generated file should be checked in a MIDI editor before ALF conversion.
- The tool's polyphony analysis identifies active notes using the source track, MIDI channel, and note number. The splitting stage then redistributes notes by pitch across newly created channels.
- The measure/beat position is a calculated location based on MIDI ticks and time-signature events; it should be treated as approximate.

## License

 MIT License