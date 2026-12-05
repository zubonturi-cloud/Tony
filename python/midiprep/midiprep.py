"""
    midiprep.py - Preprocessing program for converting MIDI files to ALF format
    Version 1.0
    Copyright (c) 2026 Masato Negishi (MIT License)

    midiprep.py (for Thonny)

    This tool prepares MIDI files for conversion to the ALF format.

    Required library: mido
    Install it from Thonny's package manager (Tools > Manage packages).

    Converting MIDI files to ALF
    The ALF synthesizer can play a maximum of nine notes simultaneously.
    For the best results, prepare a MIDI file in which the number of simultaneous notes
    is limited to nine before converting it to an ALF file.
    Conversion is still possible if this limit is exceeded, but automatic conversion
    cannot prevent notes from being cut off unnaturally during playback.

    This tool checks the maximum number of notes sounding simultaneously.
    It can also distribute the notes of chords across separate MIDI channels, placing
    each channel in its own track.
    Edit this tool's output with a MIDI editor to reduce it to nine tracks or fewer,
    then convert it to ALF. This can help prevent notes from being cut off unnaturally.

"""
from pathlib import Path
from tkinter import Tk, filedialog

from mido import MidiFile, MidiTrack, Message

def find_max_polyphony_and_measure(midi_path):
    mid = MidiFile(midi_path)
    tpb = mid.ticks_per_beat
    
    # Collect events from all tracks into a single list, recording their absolute times in ticks.
    events = []
    for track_idx, track in enumerate(mid.tracks):
        first_time = 0
        abs_time = 0
        for msg in track:
            abs_time += msg.time
            if first_time == 0: # Record the time of the first message.
                first_time = msg.time
            # Collect tempo, time-signature, and note messages.
            if msg.type in ['note_on', 'note_off', 'time_signature']:
                events.append((abs_time, msg, track_idx))
                
        print(f"Track:{track_idx:2d} from={first_time:<7d}  till={abs_time:<7d}  length={abs_time - first_time}")
            
    # Sort by time, processing note-off events first when timestamps are equal.
    events.sort(key=lambda x: (x[0], 0 if getattr(x[1], 'type', '') == 'note_off' or getattr(x[1], 'velocity', 0) == 0 else 1))
    
    # Variables used when scanning the timeline.
    active_notes = set()  # Identifies currently sounding notes by (track, channel, note).
    max_count = 0
    max_time_ticks = 0
    
    # Time-signature change log: [(start_ticks, numerator, denominator, accumulated_measures)].
    time_sigs = []
    current_num = 4
    current_denom = 4
    last_sig_time = 0
    accumulated_measures = 1.0  # Start at measure 1.
    
    # First pass: build the time-signature change log.
    for time_ticks, msg, _ in events:
        if msg.type == 'time_signature':
            # Add the number of measures elapsed under the previous time signature.
            ticks_per_measure = (tpb * (4 / current_denom)) * current_num
            duration = time_ticks - last_sig_time
            if ticks_per_measure > 0:
                accumulated_measures += duration / ticks_per_measure
            
            current_num = msg.numerator
            current_denom = msg.denominator
            last_sig_time = time_ticks
            time_sigs.append((time_ticks, current_num, current_denom, accumulated_measures))
            
    if not time_sigs:
        time_sigs = [(0, 4, 4, 1.0)]

    # Second pass: find the maximum number of simultaneously sounding notes.
    for time_ticks, msg, track_idx in events:
        if msg.type == 'note_on' and msg.velocity > 0:
            ch = getattr(msg, 'channel', 0)
            active_notes.add((track_idx, ch, msg.note))
            
            # Check whether a new maximum has been reached.
            if len(active_notes) > max_count:
                max_count = len(active_notes)
                max_time_ticks = time_ticks
                
        elif msg.type == 'note_off' or (msg.type == 'note_on' and msg.velocity == 0):
            ch = getattr(msg, 'channel', 0)
            active_notes.discard((track_idx, ch, msg.note))

    # Calculate the measure and beat at which the maximum polyphony occurred.
    # Find the time signature applicable at that point.
    applicable_sig = time_sigs[0]
    for sig in time_sigs:
        if sig[0] <= max_time_ticks:
            applicable_sig = sig
        else:
            break
            
    sig_start_ticks, num, denom, acc_meas = applicable_sig
    ticks_per_measure = (tpb * (4 / denom)) * num
    ticks_per_beat = tpb * (4 / denom)
    
    elapsed_ticks = max_time_ticks - sig_start_ticks
    measure_offset = elapsed_ticks / ticks_per_measure if ticks_per_measure > 0 else 0
    
    exact_measure = acc_meas + measure_offset
    measure_number = int(exact_measure)
    beat_number = int((elapsed_ticks % ticks_per_measure) / ticks_per_beat) + 1

    return max_count, measure_number, beat_number, exact_measure

from collections import defaultdict
from mido import MidiFile, MidiTrack

def split_polyphony_to_channels(max_ch, MIDI_PATH, output_path):
    mid = MidiFile(MIDI_PATH)
    new_mid = MidiFile(ticks_per_beat=mid.ticks_per_beat)
    
    # Collect all events, convert their times to absolute ticks, and sort them chronologically.
    all_events = []
    for track in mid.tracks:
        abs_time = 0
        for msg in track:
            abs_time += msg.time
            all_events.append((abs_time, msg))
            
    all_events.sort(key=lambda x: x[0])
    
    # Create the meta track and one track for each channel.
    meta_track = MidiTrack()
    new_mid.tracks.append(meta_track)
    
    available_channels = list(range(max_ch))
    channel_tracks = {ch: MidiTrack() for ch in available_channels}
    for ch in available_channels:
        new_mid.tracks.append(channel_tracks[ch])
        
    last_event_time = {ch: 0 for ch in available_channels}
    meta_last_time = 0
    
    # Manage currently sounding notes using a queue for each pitch.
    # Example: active_notes[60] = [0, 1] means that C4 is sounding on channels 0 and 1.
    active_notes = defaultdict(list)
    
    # Process events.
    for current_time, msg in all_events:
        
        # A. Meta events
        if msg.is_meta:
            delta = max(0, current_time - meta_last_time)
            meta_track.append(msg.copy(time=delta))
            meta_last_time = current_time
            
        # B. Note-on (start a note)
        elif msg.type == 'note_on' and msg.velocity > 0:
            # Get the list of all channels currently in use.
            currently_used_channels = [
                ch for ch_list in active_notes.values() for ch in ch_list
            ]
            
            # Find an available channel.
            free_channels = [ch for ch in available_channels if ch not in currently_used_channels]
            
            if free_channels:
                assigned_ch = free_channels[0]
            else:
                # If no channel is free, fall back to a channel based on the number currently in use.
                assigned_ch = len(currently_used_channels) % len(available_channels)
            
            # Append the assigned channel to the pitch queue (FIFO management).
            active_notes[msg.note].append(assigned_ch)
            
            delta = max(0, current_time - last_event_time[assigned_ch])
            new_msg = msg.copy(channel=assigned_ch, time=delta)
            channel_tracks[assigned_ch].append(new_msg)
            last_event_time[assigned_ch] = current_time

        # C. Note-off (stop a note)
        elif msg.type == 'note_off' or (msg.type == 'note_on' and msg.velocity == 0):
            if active_notes[msg.note]:
                # Retrieve the channel assigned to the oldest note-on (the first item, removed with pop(0)).
                assigned_ch = active_notes[msg.note].pop(0)
                
                delta = max(0, current_time - last_event_time[assigned_ch])
                new_msg = msg.copy(channel=assigned_ch, time=delta)
                channel_tracks[assigned_ch].append(new_msg)
                last_event_time[assigned_ch] = current_time
            else:
                # Ignore an unmatched note-off message for which no corresponding note-on was found.
                pass

    new_mid.save(output_path)
    print(f"Output Path={output_path}")

# ============ Main ============

def main():
    root = Tk()
    root.withdraw()           # Hide the main Tk window.
    root.attributes('-topmost', True)  # Keep the file dialog in the foreground.
    MIDI_PATH = filedialog.askopenfilename(
        title="Select a MIDI file to process",
        filetypes=[("MIDI files", "*.mid"), ("All files", "*.*")]
    )
    root.destroy()

    if not MIDI_PATH:
        # If the dialog is cancelled, exit without doing anything.
        print("No file was selected. Exiting without processing.")
        return

    print("Reading...")
    max_notes, measure, beat, exact_m = find_max_polyphony_and_measure(MIDI_PATH)
    print()
    
    print("Maximum number of simultaneous voices in the entire song: ", end="" )
    if max_notes > 9:
        print(f"{max_notes}")
    else:
        print(f"{max_notes}")
    print(f"Location: Near the {beat}-th beat of measure {measure} (exact measure position: {exact_m:.2f})")
    if max_notes > 9:
        print("*** Warning: There are sections where more than 9 notes played simultaneously.")
        print()
        
    print("Distributing channels to individual tracks.");
    output_path = str(Path(MIDI_PATH).with_stem(Path(MIDI_PATH).stem + "_split"))
    split_polyphony_to_channels(max_notes, MIDI_PATH, output_path)
    print()
        
    print("Writing...")
    max_notes, measure, beat, exact_m = find_max_polyphony_and_measure(output_path)
    
    print()
    print("Done.\n");


if __name__ == "__main__":
    main()
    