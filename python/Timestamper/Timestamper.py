"""
    timestamper.py - ALF Lyric Synchronizer
    Version 1.0
    Copyright (c) 2026 Masato Negishi (MIT License)

    Overview:
      This GUI utility generates ".tlc" (Tony Lyric) files used to display 
      synchronized karaoke-style lyrics during song playback on the "Tony" 
      synthesizer board (connected via USB serial).

    Key Features:
      - Two-Stage Workflow:
          1. Text Edit Mode: Format lyrics and enforce the 40-character line limit.
          2. Time Stamp Mode: Capture real-time playback ticks from Tony using 
             the [Space] key, adjust individual word/line timestamps manually, 
             and control playback (Play, Pause, Fast-Forward, Tempo).
      - Quick Preview: Upon saving a file, the generated .tlc data is automatically
        transferred to the Tony, allowing you to immediately verify the lyric
        synchronization on the actual hardware.
      - Persistent Serial Configuration: Remembers the last used COM/Serial port 
        in 'startup.ini'.

    Prerequisites & Setup:
      1. Prepare a plain ASCII '.txt' file containing the lyrics for your song 
         (maximum 40 characters per line).
      2. Ensure the corresponding '.alf' song file is either:
         - Placed in the exact same directory with the same base filename 
           (e.g., 'mysong.txt' and 'mysong.alf'), OR
         - Already loaded and active on the Tony synthesizer board.
      3. Connect the Tony board via USB before launching this script.

===============================================================================
"""
import os
import re
import time
import threading
import FreeSimpleGUI as sg   # 5.2.0 post1

# Lyrics Window Mode
is_edit_mode = True

# Global state for managing tag insertion positions
insert_indices = []
recorded_ticks = []
current_idx = 0

# A global variable that stores the index that was orange just before this point
prev_target_idx = None 

# -------------------------------------------------------------
# Open the Serial port
# -------------------------------------------------------------
import serial
import serial.tools.list_ports
import sys
from pathlib import Path

import json
import configparser

CONFIG_FILE = Path("startup.ini") 

ser = None

def load_config_json():
    """Read startup.json or returns default values if can not"""
    default_config = {"port": get_default_port_name()}
    if CONFIG_FILE.exists():
        try:
            with open(CONFIG_FILE, "r", encoding="utf-8") as f:
                data = json.load(f)
                if isinstance(data, dict) and "port" in data:
                    return data
        except Exception as e:
            print(f"[Config Error] Failed to read {CONFIG_FILE}: {e}")
            
    return default_config

def save_config_json(port_name):
    """Save the port name to startup.json"""
    try:
        config = load_config_json()
        config["port"] = port_name
        with open(CONFIG_FILE, "w", encoding="utf-8") as f:
            json.dump(config, f, indent=4)
        print(f"[Config] Saved port '{port_name}' to {CONFIG_FILE}")
    except Exception as e:
        print(f"[Config Error] Failed to save {CONFIG_FILE}: {e}")

def load_config_ini():
    """Read startup.ini or returns default values if can not"""
    config = configparser.ConfigParser()
    default_port = get_default_port_name()

    if CONFIG_FILE.exists():
        try:
            config.read(CONFIG_FILE, encoding="utf-8")
            if "Serial" in config and "port" in config["Serial"]:
                return config["Serial"]["port"]
        except Exception as e:
            print(f"[Config Error] Failed to read {CONFIG_FILE}: {e}")

    return default_port

def save_config_ini(port_name):
    """Save the port name to startup.ini"""
    config = configparser.ConfigParser()

    if CONFIG_FILE.exists():
        try:
            config.read(CONFIG_FILE, encoding="utf-8")
        except Exception:
            pass

    if "Serial" not in config:
        config["Serial"] = {}

    config["Serial"]["port"] = port_name

    try:
        with open(CONFIG_FILE, "w", encoding="utf-8") as f:
            config.write(f)
        print(f"[Config] Saved port '{port_name}' to {CONFIG_FILE}")
    except Exception as e:
        print(f"[Config Error] Failed to save {CONFIG_FILE}: {e}")

def load_config():
    p = Path(CONFIG_FILE)

    if p.suffix == '.json':
        config = load_config_json()
        return config.get("port")
    elif p.suffix == '.ini':
        return load_config_ini()

def save_config(target_port):
    p = Path(CONFIG_FILE)

    if p.suffix == '.json':
        save_config_json(target_port)
    elif p.suffix == '.ini':
        save_config_ini(target_port)

def get_default_port_name():
    """Returns the default port string based on the OS"""
    if sys.platform.startswith('win'):
        return 'COM1'
    elif sys.platform.startswith('darwin'):  # macOS
        return '/dev/tty.usbmodem14101'
    else:  # Linux
        return '/dev/ttyACM0'

def get_available_ports():
    """Retrieve the list of serial ports recognized"""
    ports = serial.tools.list_ports.comports()
    return [port.device for port in ports]

def verify_target_device(ser_instance):
    try:
        ser_instance.reset_input_buffer()
        ser_instance.write(b"\x03")
        ser_instance.write(b"\x05")
        time.sleep(0.2)
        response_data = b""
        while ser_instance.in_waiting > 0:
            response_data += ser_instance.read(ser_instance.in_waiting)
            time.sleep(0.05) 
            
        response_str = response_data.decode('utf-8', errors='ignore')
        
        print(f"[Debug] Received: {repr(response_str)}")

        if "Tony" in response_str:
            return True
            
    except Exception as err:
        print(f"[Handshake Error] {err}")
        
    return False

def init_serial_connection(baudrate=115200):
    """
    Use last successful connection saved in startup.ini
    or prompt to re-select the valid port via a dialog
    upon success, updates startup.ini
    """
    global ser
    
    # Load settings from startup
    target_port = load_config()

    while True:
        try:
            if ser and ser.is_open:
                ser.close()

            ser = serial.Serial(target_port, baudrate, timeout=0.5)
            
            if not verify_target_device(ser):
                ser.close()
                raise serial.SerialException("Connected device did not match the expected target.")
            
            print(f"[Serial] Connected to {target_port}")
            
            # Save to the startup.ini upon success
            save_config(target_port)
            return True

        except (serial.SerialException, Exception) as e:
            print(f"[Serial Error] Cannot open {target_port}: {e}")

            if "Permission" in str(e):
                sg.popup_error(
                    f"{e}"
                )

            available_ports = get_available_ports()

            if not available_ports:
                res = sg.popup_ok_cancel(
                    f"Could not connect to port '{target_port}'.\n"
                    "No available serial ports found.\n"
                    "Would you like to connect the device and try again?",
                    title="Serial Connection Error"
                )
                if res != "OK":
                    return False
            else:
                # Display the port selection dialog
                chosen_port = popup_select_port(available_ports, target_port)
                if chosen_port:
                    target_port = chosen_port  # Retry with the selected port
                else:
                    return False  # Upon cancellation

def popup_select_port(available_ports, default_port):
    layout = [
        [sg.Text("Multiple available serial ports were detected,\n or the specified port could not be connected to.")],
        [sg.Text("Please select the port to connect to:")],
        [
            sg.Combo(
                available_ports,
                default_value=default_port if default_port in available_ports else (available_ports[0] if available_ports else ''),
                key='-PORT-COMBO-',
                size=(20, 1),
                readonly=True
            )
        ],
        [sg.Button("OK", bind_return_key=True), sg.Button("Cancel")]
    ]

    pop_window = sg.Window("Select Serial Port", layout, keep_on_top=True, modal=True)
    
    selected_port = None
    while True:
        event, values = pop_window.read()
        if event in (sg.WIN_CLOSED, "Cancel"):
            break
        if event == "OK":
            selected_port = values['-PORT-COMBO-']
            break

    pop_window.close()
    return selected_port

# -------------------------------------------------------------
# Communication with Tony
# -------------------------------------------------------------
def send_command(cmd):
    """Send command to Pico"""
    ser.write(f"{cmd}\r".encode('ascii'))
    print(f"[Sent] {cmd}")

def init_direct():
    sg.popup_quick_message("Starting Tony in direct mode...", non_blocking=True, auto_close_duration=2.5) 
    print("[Command] Entering Direct Mode...")
    time.sleep(1)
    send_command(chr(3))
    time.sleep(0.3)
    send_command("NOECHO")
    time.sleep(0.3)
    send_command("NODEBUG")
    time.sleep(0.3)
    send_command("RUN DIRECT")

def exit_direct():
    send_command(chr(3))
    time.sleep(0.3)
    send_command("DEBUG\n")
    time.sleep(0.3)
    send_command("ECHO\n")
    time.sleep(0.3)
    send_command("RUN PICKER\n")

def query_tick():
    """Get the absolute tick value for the current playback position"""
    try:
        if ser and ser.is_open:
            ser.reset_input_buffer()
            send_command("?")
            
            start_time = time.time()
            while time.time() - start_time < 1.0:
                if ser.in_waiting > 0:
                    rx_data = ser.readline().decode('utf-8', errors='ignore').strip()
                    if rx_data:
                        print(f"[Tony] {rx_data}")
                        if rx_data.startswith('@'):
                            result = re.match(r'@([0-9]+)', rx_data)
                            if result:
                                return int(result.group(1))
                time.sleep(0.005)
    except Exception as e:
        print(f"[Serial Error] {e}")
        
    return 0

def query_loaded_filename():
    try:
        if ser and ser.is_open:
            ser.reset_input_buffer()
            send_command("FI:")
            
            start_time = time.time()
            while time.time() - start_time < 1.0:
                if ser.in_waiting > 0:
                    rx_data = ser.readline().decode('utf-8', errors='ignore').strip()
                    if rx_data:
                        print(f"[Tony Path] {rx_data}")
                        path_obj = Path(rx_data.replace('\\', '/'))
                        if path_obj.name:
                            return path_obj.name.lower()
                time.sleep(0.005)
    except Exception as e:
        print(f"[Serial Error query_loaded_filename] {e}")
        
    return None

def send_alf():
    sg.popup_quick_message("Sending song file to Tony...", non_blocking=True, auto_close_duration=1.3) 
    send_command("B:")  
    time.sleep(0.2)
    ser.write(alfdata)
    ser.flush()
    time.sleep(1.1)

def send_karaoke():
    sg.popup_quick_message("Sending lyric file to Tony...", non_blocking=True, auto_close_duration=1.3) 
    send_command("K:")  
    time.sleep(0.2)
    ser.write(tlc_text.encode("ascii", errors="ignore"))
    send_command("\26")
    ser.flush()
    time.sleep(1.1)
    
# -------------------------------------------------------------
# Loading .alf file
# -------------------------------------------------------------
def load_alf_file(file_path, window):
    global alfdata, loaded_song_path
    
    try:
        with open(file_path, 'rb') as f:
            alfdata = f.read()
            
        file_size = len(alfdata)
        print(f"[ALF] Loaded '{file_path}' ({file_size} bytes)")
        loaded_song_path = file_path
        return True
        
    except Exception as e:
        print(f"[ALF ERROR] Failed to load file: {e}")
        sg.popup_error(f"File read error:\n{e}")
        return False

# -------------------------------------------------------------
# Loading .tlc files
# -------------------------------------------------------------
def load_tlc_file(tlc_path, window):
    global tlc_text, insert_indices, recorded_ticks, current_idx
    
    try:
        with open(tlc_path, 'r', encoding='ascii', errors='ignore') as f:
            tlc_text = f.read()
        
    except Exception as e:
        sg.popup_error(f"Failed to load the .tlc file:\n{e}")
        return False

    # Parsing and removal of T<numeric value> headers
    lines = tlc_text.splitlines(keepends=True)
    lag_val = 0
    if lines and lines[0].startswith('T'):
        match = re.match(r'^T(-?\d+)', lines[0].strip())
        if match:
            lag_val = int(match.group(1))
            tlc_text_body = "".join(lines[1:])
        else:
            tlc_text_body = tlc_text
    else:
        tlc_text_body = tlc_text

    window['-INP-LAG-'].update(str(lag_val))

    # Generate plain text with tags removed
    clean_text = re.sub(r'(<\d+>|\[\d+\])', '', tlc_text_body)
    
    # Extract tags (<Tick> and [Tick]) and Tick values
    tag_pattern = re.compile(r'(<(\d+)>|\[(\d+)\])')
    raw_ticks = [int(m.group(2) if m.group(2) is not None else m.group(3)) for m in tag_pattern.finditer(tlc_text_body)]
        
    formatted_text = format_and_check_lyrics(clean_text, window)
    if formatted_text is None:
        return False
    
    window['-ML-LYRICS-'].update(formatted_text)
    
    insert_indices = []
    recorded_ticks = raw_ticks
    
    text_lines = formatted_text.splitlines(keepends=True)
    char_count = 0
    
    for line in text_lines:
        stripped = line.strip()
        if stripped == "♪" or not stripped:
            insert_indices.append(char_count)
        else:
            first_word_match = re.search(r'\S', line)
            if first_word_match:
                insert_indices.append(char_count + first_word_match.start())
            
            for m in re.finditer(r'[ \t]+(\S)', line):
                insert_indices.append(char_count + m.start(1))
                
        char_count += len(line)

    redraw_all_highlights(window)
    refresh_ticks_display(window)
    return True

# -------------------------------------------------------------
# .tlc file output
# -------------------------------------------------------------
def generate_tlc_text(window, lag_ticks=0):
    """Combine the on-screen text with the recorded list of ticks, then remove the "♪" symbols to create the text for saving."""
    widget = window['-ML-LYRICS-'].Widget
    text_on_screen = widget.get("1.0", "end-1c")
    text_len = len(text_on_screen)
    
    output_chars = []
    last_pos = 0
    
    for i, raw_pos in enumerate(insert_indices):
        safe_raw_pos = min(raw_pos, text_len)
        
        output_chars.append(text_on_screen[last_pos:safe_raw_pos])
        
        if i < len(recorded_ticks):
            tick = recorded_ticks[i]
            
            is_line_start = (
                (safe_raw_pos == 0) or 
                (0 < safe_raw_pos <= text_len and text_on_screen[safe_raw_pos - 1] == '\n') or
                (safe_raw_pos >= text_len)
            )
            
            if is_line_start:
                output_chars.append(f"<{tick}>")
            else:
                output_chars.append(f"[{tick}]")
            
        last_pos = safe_raw_pos
        
    if last_pos < text_len:
        output_chars.append(text_on_screen[last_pos:])
        
    full_tagged_text = "".join(output_chars)
    
    # Remove '♪' from the concatenated text
    final_text = re.sub(r'♪', '', full_tagged_text)
    
    # Addition of a time-lag header
    if lag_ticks != 0:
        final_text = f"T{lag_ticks}\n" + final_text
        
    return final_text

# -------------------------------------------------------------
# File loading and verification process
# -------------------------------------------------------------
def load_song_file(file_path, window):
    p = Path(file_path)
    
    target_alf_path = p.with_suffix('.alf')
    required_alf_name = target_alf_path.name.lower()
    
    tony_loaded_filename = query_loaded_filename()
    print(f"[Check] PC target ALF: {required_alf_name} | Tony loaded: {tony_loaded_filename}")

    if tony_loaded_filename and tony_loaded_filename == required_alf_name:
        print("[Check] Filenames match. Using song_data currently in Tony's memory.")
    else:
        if target_alf_path.exists():
            print(f"[ALF Found] Sending {target_alf_path.name} to Tony...")
            if load_alf_file(target_alf_path, window):
                send_alf()
            else:
                return
        else:
            sg.popup_ok(
                "Launch the application while the target song\n"
                "is playing in Tony, or place a .alf file with\n"
                "the same name as lyric in the same directory.\n\n"
                "File currently loaded in Tony:\n"
                f"  {tony_loaded_filename}\n",
                title="File Not Found"
            )
            return

    window['-TXT-FILE-'].update(p.name)

    if p.suffix.lower() == '.tlc':
        print(f"[Lyrics] Loading TLC file: {p.name}")
        if load_tlc_file(p, window):
            send_karaoke()
            switch_to_stamp_mode(window)
            
    elif p.suffix.lower() == '.txt':
        print(f"[Lyrics] Loading TXT file: {p.name}")
        try:
            with open(p, 'r', encoding='ascii', errors='ignore') as f:
                lyrics_text = f.read()
            window['-ML-LYRICS-'].update(lyrics_text)
            switch_to_edit_mode(window)
        except Exception as e:
            sg.popup_error(f"Failed to load TXT file:\n{e}")
            
# -------------------------------------------------------------
# Display tools
# -------------------------------------------------------------
def redraw_all_highlights(window):
    global prev_target_idx
    
    widget = window['-ML-LYRICS-'].Widget
    raw_text = widget.get("1.0", "end-1c")
    text_len = len(raw_text)

    widget.tag_remove("done_tag", "1.0", "end")
    widget.tag_remove("target_tag", "1.0", "end")
    
    if not insert_indices:
        return

    for i in range(len(recorded_ticks)):
        if i < len(insert_indices) and recorded_ticks[i] is not None:
            s = insert_indices[i]
            e = insert_indices[i + 1] if (i + 1) < len(insert_indices) else text_len
            widget.tag_add("done_tag", f"1.0 + {s} chars", f"1.0 + {e} chars")

    prev_target_idx = None
    update_highlight(widget, current_idx)
    
    ticks_widget = window['-ML-TICKS-'].Widget
    update_ticks_highlight(ticks_widget, current_idx)

def follow_the_lyric(idx, window):
    widget = window['-ML-LYRICS-'].Widget
    lrc_lines = get_line_number_from_char_index(insert_indices[idx], widget)
    widget = window['-ML-TICKS-'].Widget
    tag_lines = int(widget.index('end-1c').split('.')[0])
    if lrc_lines > tag_lines:
        for i in range(lrc_lines - tag_lines):
            window['-ML-TICKS-'].print("")

def get_safe_lag_val(window):
    raw_val = window['-INP-LAG-'].get().strip()
    if not raw_val or raw_val == '-':
        return 0
    try:
        val = int(raw_val)
        clamped_val = max(-32768, min(32767, val))
        if clamped_val != val:
            window['-INP-LAG-'].update(str(clamped_val))
        return clamped_val
    except ValueError:
        return 0

def get_line_number_from_char_index(n, widget):
    tk_idx = widget.index(f"1.0 + {n} chars")
    return int(tk_idx.split('.')[0])

# -------------------------------------------------------------
#  Checking and formatting of lyric data
# -------------------------------------------------------------
def format_and_check_lyrics(raw_text, window):
    """Perform a 40-character check; if the limit is exceeded, display a warning and return `None`."""
    trimmed_lines = raw_text.strip('\r\n').splitlines()
    
    over_length_lines = []
    for idx, line in enumerate(trimmed_lines, start=1):
        if len(line) > 40:
            over_length_lines.append(f"Line {idx} ({len(line)} chars): {line[:20]}...")

    if over_length_lines:
        msg = "The following line exceeds 40 characters. Please fix it in Edit Mode:\n\n" + "\n".join(over_length_lines)
        sg.popup_ok(msg, title="Line Length Error")
        return None

    formatted_lines = ["♪", "♪"]
    for line in trimmed_lines:
        if not line.strip():
            formatted_lines.append("♪")
        else:
            formatted_lines.append(line)
            
    formatted_lines.extend(["♪", "♪"])
    return "\n".join(formatted_lines)

# -------------------------------------------------------------
# Setting up the lyrics window
# -------------------------------------------------------------
def setup_lyric_color(raw_text, window):
    global insert_indices, recorded_ticks, current_idx
    
    formatted_text = format_and_check_lyrics(raw_text, window)
    if formatted_text is None:
        return False
        
    window['-ML-LYRICS-'].update(formatted_text)

    insert_indices = []
    recorded_ticks = []
    current_idx = 0
    
    lines = formatted_text.splitlines(keepends=True)
    char_count = 0
    
    for line in lines:
        stripped = line.strip()
        if stripped == "♪" or not stripped:
            insert_indices.append(char_count)
        else:
            first_word_match = re.search(r'\S', line)
            if first_word_match:
                insert_indices.append(char_count + first_word_match.start())
            
            for m in re.finditer(r'[ \t]+(\S)', line):
                insert_indices.append(char_count + m.start(1))
                
        char_count += len(line)
    
    current_idx = 0
    redraw_all_highlights(window)
    window['-ML-TICKS-'].update("")
    return True

# -------------------------------------------------------------
# Updating the Tick window
# -------------------------------------------------------------
def refresh_ticks_display(window):
    widget = window['-ML-LYRICS-'].Widget
    text_on_screen = widget.get("1.0", "end-1c")
    
    window['-ML-TICKS-'].update("")
    
    for i in range(len(recorded_ticks)):
        if i >= len(insert_indices):
            break
            
        tick = recorded_ticks[i]
        raw_pos = insert_indices[i]
        is_line_start = (raw_pos == 0) or (raw_pos > 0 and text_on_screen[raw_pos - 1] == '\n')
        
        if is_line_start and i > 0:
            window['-ML-TICKS-'].print(f"\n<{tick}>", end=" ")
        elif is_line_start:
            window['-ML-TICKS-'].print(f"<{tick}>", end=" ")
        else:
            window['-ML-TICKS-'].print(f"[{tick}]", end=" ")

def update_ticks_highlight(ticks_widget, current_idx):
    ticks_widget.tag_remove("target_tag", "1.0", "end")
    text_content = ticks_widget.get("1.0", "end-1c")
    matches = list(re.finditer(r'(<\d+>|\[\d+\])', text_content))
    
    if 0 <= current_idx < len(matches):
        m = matches[current_idx]
        tk_start = f"1.0 + {m.start()} chars"
        tk_end = f"1.0 + {m.end()} chars"
        ticks_widget.tag_add("target_tag", tk_start, tk_end)

def adjust_current_tick(delta, window):
    global current_idx
    
    if not recorded_ticks or not (0 <= current_idx < len(recorded_ticks)):
        return

    current_val = recorded_ticks[current_idx]
    if current_val is None:
        return

    min_limit = recorded_ticks[current_idx - 1] + 1 if current_idx > 0 and recorded_ticks[current_idx - 1] is not None else 0
    max_limit = recorded_ticks[current_idx + 1] - 1 if (current_idx + 1) < len(recorded_ticks) and recorded_ticks[current_idx + 1] is not None else 9999999

    new_val = current_val + delta
    new_val = max(min_limit, min(new_val, max_limit))

    if new_val != current_val:
        recorded_ticks[current_idx] = new_val
        refresh_ticks_display(window)
        
        ticks_widget = window['-ML-TICKS-'].Widget
        lyrics_widget = window['-ML-LYRICS-'].Widget
        update_ticks_highlight(ticks_widget, current_idx)
        update_highlight(lyrics_widget, current_idx)

def update_highlight(widget, current_idx):
    global prev_target_idx
    
    if not insert_indices:
        return

    raw_text = widget.get("1.0", "end-1c")
    text_len = len(raw_text)

    if prev_target_idx is not None and 0 <= prev_target_idx < len(insert_indices):
        p_start = insert_indices[prev_target_idx]
        p_end = insert_indices[prev_target_idx + 1] if (prev_target_idx + 1) < len(insert_indices) else text_len
        
        tk_p_start = f"1.0 + {p_start} chars"
        tk_p_end = f"1.0 + {p_end} chars"
        
        widget.tag_remove("target_tag", tk_p_start, tk_p_end)
        
        if prev_target_idx < len(recorded_ticks) and recorded_ticks[prev_target_idx] is not None:
            widget.tag_add("done_tag", tk_p_start, tk_p_end)
        else:
            widget.tag_remove("done_tag", tk_p_start, tk_p_end)

    if 0 <= current_idx < len(insert_indices):
        c_start = insert_indices[current_idx]
        c_end = insert_indices[current_idx + 1] if (current_idx + 1) < len(insert_indices) else text_len
        
        tk_c_start = f"1.0 + {c_start} chars"
        tk_c_end = f"1.0 + {c_end} chars"
        
        widget.tag_remove("done_tag", tk_c_start, tk_c_end)
        widget.tag_add("target_tag", tk_c_start, tk_c_end)

    prev_target_idx = current_idx

# -------------------------------------------------------------
# Event handling (key, click)
# -------------------------------------------------------------
def on_space_pressed(tick, window):
    global current_idx
    
    if is_edit_mode or current_idx >= len(insert_indices):
        return

    if current_idx < len(recorded_ticks):
        recorded_ticks[current_idx] = tick
    else:
        recorded_ticks.append(tick)

    follow_the_lyric(current_idx, window)

    current_idx += 1
    widget = window['-ML-LYRICS-'].Widget
    update_highlight(widget, current_idx)
    refresh_ticks_display(window)

def on_return_pressed(tick, window):
    if is_edit_mode:
        return
    recorded_ticks.append({'type': 'empty_line', 'tick': tick, 'pos_idx': current_idx})
    window['-ML-TICKS-'].print(f"<{tick}>")

def select_word_for_retime(event, window):
    global current_idx
    if is_edit_mode or not insert_indices:
        return

    widget = window['-ML-LYRICS-'].Widget
    text_on_screen = widget.get("1.0", "end-1c")
    click_tk_idx = widget.index(f"@{event.x},{event.y}")
    click_pos = len(widget.get("1.0", click_tk_idx))

    matched_idx = None
    for i in range(len(insert_indices)):
        start_pos = insert_indices[i]
        end_pos = insert_indices[i + 1] if (i + 1) < len(insert_indices) else len(text_on_screen)
        
        if start_pos <= click_pos < end_pos:
            matched_idx = i
            break
            
    if matched_idx is None and click_pos >= insert_indices[-1]:
        matched_idx = len(insert_indices) - 1

    if matched_idx is not None:
        # -------------------------------------------------------------
        # If the user clicks further ahead—beyond where the next tick 
        # should be placed—the position is restricted so that it does 
        # not exceed the next intended tick location.
        #  (determined by the current number of existing ticks)
        # -------------------------------------------------------------
        max_selectable_idx = len(recorded_ticks)
        target_idx = min(matched_idx, max_selectable_idx)
        
        # Keep within the index range of the array
        if target_idx >= len(insert_indices):
            target_idx = len(insert_indices) - 1

        current_idx = target_idx
        
        # Synchronize highlights and scrolling
        update_highlight(widget, current_idx)
        ticks_widget = window['-ML-TICKS-'].Widget
        update_ticks_highlight(ticks_widget, current_idx)
        follow_the_lyric(current_idx, window)
        
def select_tick_for_retime(event, window):
    global current_idx
    if is_edit_mode or not recorded_ticks:
        return

    ticks_widget = window['-ML-TICKS-'].Widget
    click_tk_idx = ticks_widget.index(f"@{event.x},{event.y}")
    click_pos = len(ticks_widget.get("1.0", click_tk_idx))
    text_content = ticks_widget.get("1.0", "end-1c")

    matches = list(re.finditer(r'(<\d+>|\[\d+\])', text_content))
    
    matched_idx = None
    for i, m in enumerate(matches):
        if m.start() <= click_pos <= m.end():
            matched_idx = i
            break

    if matched_idx is not None and matched_idx < len(recorded_ticks):
        current_idx = matched_idx
        lyrics_widget = window['-ML-LYRICS-'].Widget
        update_highlight(lyrics_widget, current_idx)
        update_ticks_highlight(ticks_widget, current_idx)
        follow_the_lyric(current_idx, window)

# -------------------------------------------------------------
# Mode Control & Button Lock
# -------------------------------------------------------------
edit_mode_lyric_msg = "<Text Edit Mode> Enter/edit lyrics (<= 40 chars/line).\nPress [Save] to transition to Time Stamp Mode."
tick_mode_lyric_msg = "<Time Stamp Mode> Press [Space] to capture current tick.\nClick a word to select, then [Space] to overwrite."

def set_controls_state(window, enabled=True):
    """Activation/deactivation of stamping and playback controls"""
    state = 'normal' if enabled else 'disabled'
    for key in ['-BTN-PLAY-', '-BTN-PAUSE-', '-BTN-FF-', '-BTN-DEFAULT-SPEED-', 
                '-SLD-TEMPO-', '-BTN-INCR-TICK-', '-BTN-DECR-TICK-']:
        window[key].update(disabled=not enabled)

def switch_to_edit_mode(window):
    global is_edit_mode, recorded_ticks, current_idx
    is_edit_mode = True
    recorded_ticks = []
    current_idx = 0

    window['-TXT-LYRIC-MSG-'].update(edit_mode_lyric_msg)
    window['-ML-TICKS-'].update("")
    
    # Unlock the lyrics area (enable free-text input)
    lyrics_widget = window['-ML-LYRICS-'].Widget
    lyrics_widget.unbind("<Key>")
    lyrics_widget.unbind("<Button-1>")
    lyrics_widget.config(state="normal")
    lyrics_widget.tag_remove("done_tag", "1.0", "end")
    lyrics_widget.tag_remove("target_tag", "1.0", "end")

    set_controls_state(window, enabled=False)

def switch_to_stamp_mode(window):
    global is_edit_mode
    is_edit_mode = False

    window['-TXT-LYRIC-MSG-'].update(tick_mode_lyric_msg)
    
    # Blocking key input in the lyrics area & binding word selection events
    lyrics_widget = window['-ML-LYRICS-'].Widget
    lyrics_widget.bind("<Key>", block_key_input)
    lyrics_widget.bind("<Button-1>", lambda event: select_word_for_retime(event, window))
    lyrics_widget.config(state="normal")

    set_controls_state(window, enabled=True)

def reset_lyric_stamp(window):
    """Use the Reset button to discard the recorded data and return to Edit Mode"""
    switch_to_edit_mode(window)
    print("[Reset] Timestamps reset and returned to Text Edit Mode.")

# -------------------------------------------------------------
# GUI
# -------------------------------------------------------------
def set_color_tags(window):
    lyrics_widget = window['-ML-LYRICS-'].Widget
    ticks_widget = window['-ML-TICKS-'].Widget
    
    lyrics_widget.tag_configure("done_tag", foreground='#00ffff')    # turquoise
    lyrics_widget.tag_configure("target_tag", foreground='#ff9900')  # orange
    ticks_widget.tag_configure("target_tag", foreground='#ff9900')   # orange

def block_key_input(event):
    if event.state & 4 and event.keysym.lower() == 'c':  # Ctrl+C
        return None
    return "break"
  
def block_ticks_input(window):
    ticks_widget = window['-ML-TICKS-'].Widget
    ticks_widget.bind("<Key>", block_key_input)
    ticks_widget.bind("<Button-1>", lambda event: select_tick_for_retime(event, window))
    ticks_widget.config(state="normal")
    
def prepare_ff_button(window):
    def on_press_FF(event):
        send_command(f"TE:0,1")

    def on_release_FF(event):
        send_command(f"TE:0,{int(values['-SLD-TEMPO-'])}")

    ff_btn = window['-BTN-FF-'].Widget
    ff_btn.bind("<ButtonPress-1>", on_press_FF)
    ff_btn.bind("<ButtonRelease-1>", on_release_FF)

def synchro_scroll(window):
    is_syncing = False

    def on_lyrics_scroll(*args):
        nonlocal is_syncing
        if not is_syncing:
            is_syncing = True
            ticks_widget.yview_moveto(float(args[0]))
            is_syncing = False

    def on_ticks_scroll(*args):
        nonlocal is_syncing
        if not is_syncing:
            is_syncing = True
            lyrics_widget.yview_moveto(float(args[0]))
            is_syncing = False

    lyrics_widget = window['-ML-LYRICS-'].Widget
    ticks_widget = window['-ML-TICKS-'].Widget

    lyrics_widget.config(yscrollcommand=on_lyrics_scroll)
    ticks_widget.config(yscrollcommand=on_ticks_scroll)

    def sync_yview(*args):
        lyrics_widget.yview(*args)
        ticks_widget.yview(*args)

    def on_mouse_wheel(event):
        delta = int(-1 * (event.delta / 120)) if event.delta else (1 if event.num == 5 else -1)
        sync_yview('scroll', delta, 'units')
        return "break"

    lyrics_widget.bind('<MouseWheel>', on_mouse_wheel)
    ticks_widget.bind('<MouseWheel>', on_mouse_wheel)
    lyrics_widget.bind('<Button-4>', on_mouse_wheel)
    lyrics_widget.bind('<Button-5>', on_mouse_wheel)
    ticks_widget.bind('<Button-4>', on_mouse_wheel)
    ticks_widget.bind('<Button-5>', on_mouse_wheel)

def make_lyrics_gui():
    global tlc_text
    loaded_song_path = None

    sg.theme('DarkAmber')
    sg.set_options(font=("Consolas", 12))
    
    layout = [
        [
            sg.FilesBrowse("Load", key='-FILE-LOAD-', pad=(5, (14, 0)),
            file_types=(("Lyric Files (*.tlc, *.txt)", "*.tlc;*.txt"), ("TLC Files (*.tlc)", "*.tlc"), ("TXT Files (*.txt)", "*.txt"), ("All Files", "*.*")),
            target='-PATH-FLD-'),
            sg.InputText("", key='-PATH-FLD-', pad=(5, (14, 0)), visible=False, enable_events=True),
            
            sg.Text("File: None", key='-TXT-FILE-', pad=(5, (14, 0)), size=(36, 1)),
            
            sg.Push(),
            sg.Button("Save", key='-BTN-SAVE-', pad=(5, (14, 0))),
            sg.Text("Time Lag:", pad=((0, 0),(14, 0))),
            sg.InputText("-75", key='-INP-LAG-', size=(6, 1), pad=(5, (14, 0)), justification='right', enable_events=True),
            sg.Text(" ", pad=((0, 0),(14, 0))),
            
            sg.Push(),
            sg.Button("Play", key='-BTN-PLAY-', pad=(5, (14, 0))),
            sg.Button("Pause", key='-BTN-PAUSE-', pad=(5, (14, 0))),
            sg.Button(" >> ", key='-BTN-FF-', pad=(5, (14, 0))),
            
            sg.Text(" Speed:", pad=((5, 0),(14, 0))),
            sg.Button("Default", key='-BTN-DEFAULT-SPEED-', pad=(5, (14, 0))),
            sg.Slider(key='-SLD-TEMPO-', size=(20, 12), pad=(5, (14, 0)), range=(1, 350), default_value=200, resolution=1, orientation='h', enable_events=True)
        ],
        [
            sg.Multiline(
                default_text="Lyrics will be loaded here.",
                size=(44, 34),
                key='-ML-LYRICS-',
                font=("Consolas", 12),
                disabled=False,
                autoscroll=True,
                pad=((5,0),(0,0))
            ),
            sg.Multiline(
                default_text="[Tick] will be displayed here.",
                size=(80, 34),
                key='-ML-TICKS-',
                font=('Consolas', 12),
                disabled=True,
                horizontal_scroll=True,
                autoscroll=True,
                do_not_clear=True,
                pad=((0,5),(15,0))
            )
        ],
        [
            sg.Text(edit_mode_lyric_msg, key='-TXT-LYRIC-MSG-', pad=(5, (8, 8)), text_color='#808080'),
            
            sg.Push(),
            sg.Button("Reset", key='-BTN-RESET-', pad=(5, (16, 16))),
            
            sg.Text(" Select [Tick] and use ↑ ↓ to adjust", pad=(5, (16, 16)) ,text_color='#808080'),
            sg.Button(" ↑ ", key='-BTN-INCR-TICK-', pad=(5, (16, 16))),
            sg.Button(" ↓ ", key='-BTN-DECR-TICK-', pad=(5, (16, 16)))
        ]
    ]
            
    window = sg.Window(
        "ALF Lyric Synchronizer",
        layout,
        return_keyboard_events=True,
        use_default_focus=False,
        finalize=True
    )
    return window

# -------------------------------------------------------------
# M A I N
# -------------------------------------------------------------
if __name__ == "__main__":
    
    window = make_lyrics_gui()
    
    if not init_serial_connection():
        window.close()
        raise SystemExit
  
    init_direct()
 
    if ser and ser.is_open:
        ser.reset_input_buffer()
    
    set_color_tags(window)
    block_ticks_input(window)
    prepare_ff_button(window)
    synchro_scroll(window)
    
    # The initial state is text editing mode (with time-recording operations locked).
    switch_to_edit_mode(window)
    
    window.TKroot.lift()
    window.TKroot.focus_force()
    
    # -------------------------------------------------------------
    # Event loop
    # -------------------------------------------------------------
    while True:
        event, values = window.read()

        if event == sg.WIN_CLOSED:
            break

        # Song & Lyrics Load
        elif event == '-PATH-FLD-':
            file_path = values['-FILE-LOAD-']
            if file_path:
                loaded_song_path = file_path
                load_song_file(file_path, window)
                            
        elif event == '-BTN-RESET-':
            if sg.popup_yes_no("Reset timestamps and return to Text Edit Mode?",
                               title="Reset Confirm") == 'Yes':
                reset_lyric_stamp(window)
                
        elif event == '-BTN-PLAY-':
            send_command("PL:")
            print("[Command] Playing...")
            
        elif event == '-BTN-PAUSE-':
            send_command("PA:")
            print("[Command] PAUSE")

        elif event == '-BTN-DEFAULT-SPEED-':
            send_command("TE:0,0")
            
        elif event == '-SLD-TEMPO-':
            send_command(f"TE:0,{int(values['-SLD-TEMPO-'])}")

        elif event in (" ", "space:32", "Special:32"):
            if not is_edit_mode:
                tick = query_tick()
                on_space_pressed(tick, window)
            
        elif event in ("\r", "Return", "special:13", "Return:13"):
            if not is_edit_mode:
                tick = query_tick()
                on_return_pressed(tick, window)

        elif event == '-INP-LAG-':
            raw_val = values['-INP-LAG-']
            if raw_val.startswith('-'):
                clean_val = '-' + re.sub(r'[^0-9]', '', raw_val[1:])
            else:
                clean_val = re.sub(r'[^0-9]', '', raw_val)
                
            if clean_val != raw_val:
                window['-INP-LAG-'].update(clean_val)

        elif event == '-BTN-INCR-TICK-':
            if not is_edit_mode:
                adjust_current_tick(1, window)

        elif event == '-BTN-DECR-TICK-':
            if not is_edit_mode:
                adjust_current_tick(-1, window)

        elif event in ("Up:38", "Up", "Special:38"):
            if not is_edit_mode:
                adjust_current_tick(1, window)

        elif event in ("Down:40", "Down", "Special:40"):
            if not is_edit_mode:
                adjust_current_tick(-1, window)
            
        # Saving the lyrics file & switching to timestamping mode
        elif event == '-BTN-SAVE-':
            if loaded_song_path:
                # If in edit mode, perform a 40-character check and tag construction before saving.
                if is_edit_mode:
                    raw_lyric_text = window['-ML-LYRICS-'].get()
                    if not setup_lyric_color(raw_lyric_text, window):
                        continue  # If a 40-character limit error occurs, abort the save process and remain in edit mode.
                
                lag_val = get_safe_lag_val(window)
                tlc_text = generate_tlc_text(window, lag_ticks=lag_val)
                
                save_tlc_path = Path(loaded_song_path).with_suffix('.tlc')
                try:
                    # Export using ASCII encoding
                    with open(save_tlc_path, 'w', encoding='ascii', errors='ignore') as f:
                        f.write(tlc_text)
                    
                    send_karaoke()
                    sg.popup("Saved", f"Saved lyric file and entering Time Stamp Mode:\n{save_tlc_path.name}")
                    
                    # Automatically switches to timestamp mode upon successful save
                    switch_to_stamp_mode(window)
                    redraw_all_highlights(window)
                    
                except Exception as e:
                    sg.popup_error(f"Failed to save:\n{e}")
            else:
                sg.popup("Notice", "No song file has been loaded")
                
    window.close()
    exit_direct()
    if ser and ser.is_open:
        ser.close()