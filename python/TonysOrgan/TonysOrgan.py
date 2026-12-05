"""
    TonysOrgan.py - Support software for Tony (for Thonny)
    Version 1.0
    Copyright (c) 2026 Masato Negishi (MIT License)

"""
#
#    Tony's Organ
#

#  This application is support software for using the "Tony"
#  synthesizer board when connected to a PC via USB.
#  By using this tool on your PC, you can utilize the PSG noise
#  generator, test extended commands for setting oscillator frequency
#  division ratios, and observe the effects of modifying envelope
#  settings. It also includes features to assist creating ALF files
#  from MIDI files.
#
#  When this program is launched, Tony switches to [DIRECT MODE].
#  At this point, the data for the last-played track remains in memory;
#  you can play it simply by pressing the "PLAY" button, or you can use
#  the LOAD button to upload a different ALF command file to Tony from
#  your PC.
#
#  To easily experiment with envelope variations, select a preset.
#  This applies only to the specific part currently selected.
#  Envelopes created by adjusting individual parameters can be saved as
#  user presets. User preset data is stored in `startup.ini` and
#  restored upon startup. User preset can be accessed via a button,
#  just same as the default presets.
#
#  Envelope settings adjusted here affect the synthesizer's temporary
#  memory only and are not saved to the song file directly.
#  Changes you make to the envelope settings for individual parts on
#  "Tony" can be saved using the "DN" button. This downloads the
#  envelope settings for all parts from Tony and records them in a
#  `[filename].env` file.
#  These envelope settings can be loaded into the MIDI conversion
#  modal when creating an ALF file from a MIDI file.
#
#  To convert MIDI files, "midi2alf.py" must be present in the
#  same folder. If the file is found when the application starts, the
#  "MIDI" button will become available.
#
#  For the "TEC" parameter, #00 corresponds to note A, #01 to A# and
#  so on (octave settings are ignored). On Tony's Organ, the leftmost
#  key is C—following the standard keyboard layout—which makes it
#  difficult to see how the keys align with the TEC settings; however,
#  setting the octave selector to 0 shifts the starting position to A,
#  making it easier to test the TEC parameter.
#
import re
import threading
import time
import json
import configparser
import os
import sys
from pathlib import Path
import serial
import serial.tools.list_ports
import FreeSimpleGUI as sg

# -------------------------------------------------------------
# Open the Serial port
# -------------------------------------------------------------

# Change extension .ini/.json to switch file format
CONFIG_FILE = Path("startup.ini")

ser = None
last_mid_path = None

# --- json version


def load_config_json():
    """Read startup.json or return default values if unavailable."""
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
    """Save the port name to startup.json."""
    try:
        config = load_config_json()
        config["port"] = port_name
        with open(CONFIG_FILE, "w", encoding="utf-8") as f:
            json.dump(config, f, indent=4)
        print(f"[Config] Saved port '{port_name}' to {CONFIG_FILE}")
    except Exception as e:
        print(f"[Config Error] Failed to save {CONFIG_FILE}: {e}")


# --- ini version


def load_config_ini():
    """Read startup.ini or return default values if unavailable."""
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
    """Save the port name to startup.ini."""
    config = configparser.ConfigParser()

    # Load existing file beforehand to preserve existing sections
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
    """Return the default port string based on the OS."""
    if sys.platform.startswith('win'):
        return 'COM1'
    elif sys.platform.startswith('darwin'):  # macOS
        return '/dev/tty.usbmodem14101'
    else:  # Linux
        return '/dev/ttyACM0'


def get_available_ports():
    """Retrieve the list of recognized serial ports."""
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
    or prompt to re-select a valid port via a dialog.
    Upon success, updates startup.ini.
    """
    global ser

    # Load settings from startup config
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

            # Save to startup config upon success
            save_config(target_port)
            return True

        except (serial.SerialException, Exception) as e:
            print(f"[Serial Error] Cannot open {target_port}: {e}")

            if "Permission" in str(e):
                sg.popup_error(f"{e}")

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
    """Custom port selection dialog for FreeSimpleGUI."""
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

    # Create a pop-up window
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

# Receive thread function
def safe_serial_reader(ser, stop_event):
    while not stop_event.is_set():
        try:
            if ser and ser.is_open:
                if ser.in_waiting > 0:
                    rx_data = ser.readline().decode('utf-8', errors='ignore').strip()
                    if rx_data:
                        print(f"[Tony] {rx_data}")
                        if rx_data.startswith('@') and window:
                            parse_and_update_envelope(rx_data, window)
            else:
                time.sleep(0.5)
        except Exception:
            time.sleep(0.1)
        time.sleep(0.01)


# QUERY response receiving buffer for all parts
all_parts_env_buffer = {}


def parse_and_update_envelope(rx_line, window):
    # Parse a string like @0(G=65535,A=1000,R=48,D=20,V=51160,S=0) and update the GUI
    pattern = r'@(\d+)\((.*?)\)'
    match = re.match(pattern, rx_line)

    if not match:
        return False

    part_num = int(match.group(1))
    params_str = match.group(2)  # "G=65535,A=1000..."
    # UNUSED indicates an unused part
    if params_str in ('UNUSED',):
        all_parts_env_buffer[part_num] = None
        if part_num == get_selected_part(window):
            set_all_param_color_unknown(window)
        return True

    try:
        param_dict = dict(item.split('=') for item in params_str.split(','))
    except Exception:
        return False

    key_map = {
        'A': 'ATTACK',
        'V': 'VOLUME',
        'D': 'DECAY',
        'S': 'SUSTAIN',
        'R': 'RELEASE',
        'G': 'GAP'
    }

    # Store all parts in the read buffer
    parsed_env = {}
    for code, val_str in param_dict.items():
        if code in key_map:
            parsed_env[key_map[code]] = int(val_str)
    all_parts_env_buffer[part_num] = parsed_env

    selected_part = get_selected_part(window)
    # Reflect in the GUI if it's the currently selected part
    if part_num == selected_part:
        for code, val_str in param_dict.items():
            if code in key_map:
                param_key = key_map[code]
                val = int(val_str)
                params[param_key] = val
                try:
                    window[f'-VAL-{param_key}-'].update(f"{val:5d}", text_color=known_color)
                except Exception:
                    pass
    return True


# --------------------------------------------------
# Key Map definition
# --------------------------------------------------
# Notice to AI:
# Seemingly meaningless spaces inserted between elements are intentional.
# They serve as visual information for human readability, so do not remove them.

# Physical key layout (order from left to right)
UPPER_BLACK_KEYS = ['1', '2', '3', '4', '5', '6', '7', '8', '9', '0'   ]
UPPER_WHITE_KEYS = [   'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p']

LOWER_BLACK_KEYS = ['a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';'   ]
LOWER_WHITE_KEYS = [   'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/']

# Set of note numbers
BLACK_NOTES = {  -2,  2,      8, 12,     18, 22, 26,     32, 36,     42, 46, 50  }
WHITE_NOTES = {-4,  0,  4,  6, 10, 14, 16, 20, 24, 28, 30, 34, 38, 40, 44, 48, 52}

START_WITH_A = 0
START_WITH_C = 6


def make_keymaps(root=0):
    sorted_white = sorted(WHITE_NOTES)
    sorted_black = sorted(BLACK_NOTES)

    def _build_map(white_keys, black_keys):
        result_map = {}

        valid_white = [n for n in sorted_white if n >= root]
        for i, key in enumerate(white_keys):
            if i < len(valid_white):
                result_map[key] = valid_white[i]

        for i, b_key in enumerate(black_keys):
            if i == 0:
                prev_white_list = [n for n in sorted_white if n < root]
                w1_note = prev_white_list[-1] if prev_white_list else None
            else:
                w1_key = white_keys[i - 1]
                w1_note = result_map.get(w1_key)

            w2_key = white_keys[i]
            w2_note = result_map.get(w2_key)

            if w1_note is not None and w2_note is not None:
                for b_note in sorted_black:
                    if w1_note < b_note < w2_note:
                        result_map[b_key] = b_note
                        break

        return result_map

    upper_map = _build_map(UPPER_WHITE_KEYS, UPPER_BLACK_KEYS)
    lower_map = _build_map(LOWER_WHITE_KEYS, LOWER_BLACK_KEYS)

    return upper_map, lower_map


NOTE_NAMES = ['A', 'A#', 'B', 'C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#']


def note_number_to_name(note_num):
    if note_num < 0 or note_num > 191:
        return ""
    shifted_note = note_num + 18
    octave = shifted_note // 24
    note_index = (note_num % 24) // 2
    return f"{NOTE_NAMES[note_index]}{octave}"


# Initial Setting (ALF 13-3-1b)
params = {
    'ATTACK': 8192,
    'VOLUME': 55000,
    'DECAY': 50,
    'SUSTAIN': 0,
    'RELEASE': 50,
    'GAP': 65535,
}

PARAM_COMMANDS = {
    'ATTACK': 'A:',
    'VOLUME': 'V:',
    'DECAY': 'D:',
    'SUSTAIN': 'S:',
    'RELEASE': 'R:',
    'GAP': 'G:',
}

PARAM_KEYS = ['ATTACK', 'VOLUME', 'DECAY', 'SUSTAIN', 'RELEASE', 'GAP']
PARAM_TOOLTIPS = {
    'ATTACK': (
        'Loudness increase per tick during the attack phase'
    ),
    'VOLUME': 'Maximum attainable loudness value',
    'DECAY': 'Loudness decrease per tick during the decay phase',
    'SUSTAIN': 'Loudness level maintained during the sustain phase',
    'RELEASE': 'Loudness decrease per tick following the start of the release phase',
    'GAP': 'Number of remaining ticks that trigger a forced release',
}

PRESETS = {
    'PIANO': {'ATTACK': 8192,  'VOLUME': 55000, 'DECAY': 50,    'SUSTAIN': 0,     'RELEASE': 50,    'GAP': 65535},
    'ORGAN': {'ATTACK': 12000, 'VOLUME': 55000, 'DECAY': 50,    'SUSTAIN': 50000, 'RELEASE': 200,   'GAP': 65535},
    'PAD':   {'ATTACK': 20000, 'VOLUME': 65535, 'DECAY': 3000,  'SUSTAIN': 0,     'RELEASE': 0,     'GAP': 65535},
}

USER_PRESETS_FILE = 'startup.ini'
user_presets_data = {
    0: {'label': 'User1', 'params': params.copy()},
    1: {'label': 'User2', 'params': params.copy()},
    2: {'label': 'User3', 'params': params.copy()},
    3: {'label': 'User4', 'params': params.copy()},
}


def load_user_presets():
    config = configparser.ConfigParser()
    if os.path.exists(USER_PRESETS_FILE):
        config.read(USER_PRESETS_FILE, encoding='utf-8')
        for i in range(4):
            sec = f'UserPreset_{i}'
            if config.has_section(sec):
                user_presets_data[i]['label'] = config.get(sec, 'label', fallback=f'User{i+1}')
                for k in PARAM_KEYS:
                    if config.has_option(sec, k):
                        user_presets_data[i]['params'][k] = config.getint(sec, k)


def save_user_presets():
    config = configparser.ConfigParser()
    # Load existing INI file beforehand to preserve existing sections
    if os.path.exists(USER_PRESETS_FILE):
        config.read(USER_PRESETS_FILE, encoding='utf-8')

    for i in range(4):
        sec = f'UserPreset_{i}'
        config[sec] = {
            'label': user_presets_data[i]['label'],
            **{k: str(user_presets_data[i]['params'][k]) for k in PARAM_KEYS}
        }
    with open(USER_PRESETS_FILE, 'w', encoding='utf-8') as f:
        config.write(f)


def load_tec_params():
    config = configparser.ConfigParser()
    if os.path.exists(USER_PRESETS_FILE):
        config.read(USER_PRESETS_FILE, encoding='utf-8')
        for i in range(12):
            sec = f'TEC_{i}'
            if config.has_section(sec):
                tec_params[i]['param1'] = config.getint(sec, 'param1', fallback=tec_params[i]['param1'])
                tec_params[i]['param2'] = config.getint(sec, 'param2', fallback=tec_params[i]['param2'])


def save_tec_params():
    config = configparser.ConfigParser()
    # Load existing INI file beforehand to preserve existing sections
    if os.path.exists(USER_PRESETS_FILE):
        config.read(USER_PRESETS_FILE, encoding='utf-8')

    # Create or overwrite sections [TEC_0] to [TEC_11]
    for i in range(12):
        sec = f'TEC_{i}'
        config[sec] = {
            'param1': str(tec_params[i]['param1']),
            'param2': str(tec_params[i]['param2'])
        }

    with open(USER_PRESETS_FILE, 'w', encoding='utf-8') as f:
        config.write(f)

COARSENESS_CHOICE = [10000, 1000, 200, 100, 50]
DEFAULT_COARSENESS = 200
FINE_STEP = 1

coarse_step = DEFAULT_COARSENESS

LETTER_TO_PARAM_KEY = {
    'a': 'ATTACK',
    'v': 'VOLUME',
    'd': 'DECAY',
    's': 'SUSTAIN',
    'r': 'RELEASE',
    'g': 'GAP',
}

tec_params = [
    {'param1': 11, 'param2': 19},
    {'param1': 10, 'param2': 18},
    {'param1': 9,  'param2': 17},
    {'param1': 8,  'param2': 16},
    {'param1': 7,  'param2': 15},
    {'param1': 6,  'param2': 14},
    {'param1': 5,  'param2': 13},
    {'param1': 4,  'param2': 12},
    {'param1': 3,  'param2': 11},
    {'param1': 2,  'param2': 10},
    {'param1': 1,  'param2': 9},
    {'param1': 0,  'param2': 8},
]

mixer_mode = 0

NUM_CHANNELS = 9
upper_channels = 5
lower_channels = NUM_CHANNELS - upper_channels

channel_slots = {ch: None for ch in range(NUM_CHANNELS)}
active_key_to_channel = {}

# Colors and status messages
known_color = '#0f0'
unknown_color = '#F58220'
active_color = '#0ff'
inactive_color = '#808080'
inactive_msg = "The Organ is OFF"
fuzz_busy_msg = "Enabling FUZZ overrides these settings"
use_setup_msg = "[Setup] to change TEC settings"

alfdata = None
loaded_song_path = None
fuzz_enabled = None


def get_selected_part(window):
    # Get the part number (0-8) currently selected via the radio button
    for part_idx in range(9):
        if window[f'-RAD-PART-{part_idx}-'].get():
            return part_idx
    return 0


def load_songfile(file_path, window):
    """Load only .alf files from the main Load button."""
    if not file_path:
        return

    if (Path(file_path).suffix.lower() == '.alf') or (Path(file_path).suffix.lower() == '.ton'):
        load_and_send_alf(file_path, window)
    else:
        sg.popup_error("Load supports .alf or .ton files only.\nUse the MIDI button to convert .mid files.")


def load_and_send_alf(file_path, window):
    global alfdata, loaded_song_path

    try:
        with open(file_path, 'rb') as f:
            alfdata = f.read()

        file_size = len(alfdata)
        print(f"[ALF] Loaded '{file_path}' ({file_size} bytes)")
        loaded_song_path = str(file_path)
        set_all_param_color_unknown(window)
        do_enable_play(True, window)
        send_alf()

    except Exception as e:
        print(f"[ALF ERROR] Failed to load file: {e}")
        sg.popup_error(f"File read error:\n{e}")


def send_command(cmd_string):
    try:
        if ser and ser.is_open:
            ser.write((cmd_string + '\n').encode('ascii'))
            print(f"[Python] {cmd_string}")
    except (serial.SerialException, PermissionError, OSError):
        print("[SEND ERROR] COM port unavailable (USB disconnected)")


def send_control(cmd_char):
    try:
        if ser and ser.is_open:
            ser.write((cmd_char).encode('ascii'))
    except (serial.SerialException, PermissionError, OSError):
        print("[SEND ERROR] COM port unavailable (USB disconnected)")


def init_tony():
    sg.popup_no_buttons("Starting Tony in direct mode...", non_blocking=True, auto_close=True, auto_close_duration=2.5)
    time.sleep(1)
    send_command(chr(3))
    time.sleep(0.3)
    send_command("NOECHO")
    time.sleep(0.3)
    #send_command("NODEBUG")
    time.sleep(0.3)
    send_command("RUN DIRECT")
    time.sleep(0.3)


def exit_tony():
    send_command("E:0,224,0")
    time.sleep(0.3)
    send_control(chr(3))
    time.sleep(0.3)
    send_command("DEBUG")
    send_command("ECHO")


def send_alf():
    send_command("B:")
    time.sleep(0.2)
    if ser and ser.is_open and alfdata is not None:
        ser.write(alfdata)
        ser.flush()


def send_tec_enable():
    send_command("E:0,224,38910") # TEC Enable
    
    
def send_tec_disable():
    send_command("E:0,224,0") # TEC Disable

    
def send_param_value(key, val, window, part_idx=None):
    if key not in PARAM_COMMANDS:
        return

    cmd_prefix = PARAM_COMMANDS[key]
    if part_idx is None:
        part_idx = get_selected_part(window)

    try:
        cmd = f"{cmd_prefix}{part_idx},{val}"
        send_command(cmd)
        if part_idx == get_selected_part(window):
            window[f'-VAL-{key}-'].update(text_color=known_color)
        print(f"[SEND] {key}: {val} -> Part {part_idx} ({cmd})")
    except Exception as e:
        print(f"[SEND ERROR] Failed to send {key}: {e}")


def query_envelope(part_idx):
    # Query the envelope state of the specified part
    send_command(f"Q:{part_idx}")


def query_all_envelopes():
    send_command("Q:*")


def set_all_param_color_unknown(window):
    for key in PARAM_KEYS:
        window[f'-VAL-{key}-'].update(text_color=unknown_color)


def set_mixer(ch, window):
    send_tec_enable()
    send_command(f"E:{ch},225,{mixer_mode}")
    print(f"E:{ch},225,{mixer_mode} sent")


def allocate_channel_upper(key_char):
    for ch in range(upper_channels):
        if channel_slots[ch] is None:
            channel_slots[ch] = key_char
            active_key_to_channel[key_char] = ch
            return ch
    return None


def allocate_channel_lower(key_char):
    for ch in range(lower_channels):
        if channel_slots[ch + upper_channels] is None:
            channel_slots[ch + upper_channels] = key_char
            active_key_to_channel[key_char] = ch + upper_channels
            return ch + upper_channels
    return None


def release_channel(key_char):
    if key_char in active_key_to_channel:
        ch = active_key_to_channel.pop(key_char)
        channel_slots[ch] = None
        return ch
    return None


active_key_to_note = {}


def update_status_display(window):
    if not window['-BTN-ORGAN-'].Disabled:
        window['-STATUS-TEXT-'].update(text_color=inactive_color)
        window['-STATUS-TEXT-'].update(inactive_msg)
        return

    try:
        if active_key_to_note:
            notes_str = " ".join(sorted(set(active_key_to_note.values())))
            display_text = notes_str
        else:
            display_text = "Ready"

        window['-STATUS-TEXT-'].update(text_color=active_color)
        window['-STATUS-TEXT-'].update(display_text)
    except Exception:
        pass


def apply_preset(preset_data, window):
    for key, val in preset_data.items():
        params[key] = val
        try:
            window[f'-VAL-{key}-'].update(f"{params[key]:5d}")
        except Exception:
            pass
        if key in PARAM_COMMANDS:
            send_param_value(key, val, window)
            time.sleep(0.01)

    print(f"[PRESET] Applied to Part {get_selected_part(window)}")


def build_current_envelopes_dict(window):
    """Build a 9-part envelope dictionary from the latest buffer or current GUI values."""
    sel_part = get_selected_part(window)
    formatted_envelopes = {}
    for p in range(9):
        p_str = str(p)
        if p in all_parts_env_buffer:
            formatted_envelopes[p_str] = all_parts_env_buffer[p]
        elif p == sel_part:
            formatted_envelopes[p_str] = params.copy()
        else:
            formatted_envelopes[p_str] = None
    return formatted_envelopes


def save_all_envelopes_to_file(current_song_path, window):
    """Download envelopes for all parts (0-8) and save them to a .env file."""
    default_env_path = ""
    if current_song_path:
        default_env_path = str(Path(current_song_path).with_suffix('.env'))

    # Query the latest envelopes for all parts
    all_parts_env_buffer.clear()
    query_all_envelopes()

    file_path = sg.popup_get_file(
        title="Download and Save Envelopes",
        message="ENV file to save:",
        save_as=True,
        default_path=default_env_path,
        file_types=(("Envelope Files", "*.env"), ("All Files", "*.*")),
        default_extension=".env"
    )

    if not file_path:
        return

    env_path = Path(file_path).with_suffix('.env')

    try:
        formatted_envelopes = build_current_envelopes_dict(window)
        env_payload = {"envelopes": formatted_envelopes}

        with open(env_path, 'w', encoding='utf-8') as f:
            json.dump(env_payload, f, indent=4, ensure_ascii=False)

        sg.popup("Success", f"Envelopes saved to:\n{env_path}")

    except Exception as e:
        sg.popup_error(f"Failed to save ENV file:\n{e}")


def load_all_envelopes_from_file(current_song_path, window):
    """Load envelopes for all parts from a .env file and send them to Tony."""
    default_env_path = ""
    if current_song_path:
        default_env_path = str(Path(current_song_path).with_suffix('.env'))

    file_path = sg.popup_get_file(
        title="Upload Envelopes",
        message="Select an ENV file:",
        default_path=default_env_path,
        file_types=(("Envelope Files", "*.env"), ("All Files", "*.*"))
    )
    if not file_path or not os.path.exists(file_path):
        return

    try:
        with open(file_path, 'r', encoding='utf-8') as f:
            data = json.load(f)

        envelopes_data = data.get("envelopes", data)

        sel_part = get_selected_part(window)
        for part_str, env in envelopes_data.items():
            if not part_str.isdigit():
                continue  # Skip non-part keys

            p_idx = int(part_str)
            if env is None:
                continue  # Skip UNUSED parts

            for k, val in env.items():
                if k in PARAM_COMMANDS and val is not None:
                    send_param_value(k, val, window, part_idx=p_idx)
                    time.sleep(0.005)

        # Refresh the envelope display
        query_envelope(sel_part)
        sg.popup("Success", "All part envelopes loaded and sent to synthesizer.")
    except Exception as e:
        sg.popup_error(f"Failed to read ENV file:\n{e}")


def handle_user_preset_right_click(idx, window):
    # User preset right-click handling: label change dialog and saving current parameters
    cur_label = user_presets_data[idx]['label']
    new_label = sg.popup_get_text("Enter new label for user preset:", "Save User Preset", default_text=cur_label)
    if new_label is not None and new_label.strip() != "":
        user_presets_data[idx]['label'] = new_label.strip()
        user_presets_data[idx]['params'] = params.copy()

        # Update the button's display text
        window[f'-USER-PRESET-{idx}-'].update(text=new_label.strip())

        # Save to INI file
        save_user_presets()
        print(f"[USER PRESET] Saved to Slot {idx} with Label '{new_label.strip()}': {params}")


# --- Event handler ---

def handle_note_on(event, window):
    char = event.char.lower() if event.char else ''
    if not char:
        return

    ch = None
    note = None
    if char not in active_key_to_channel:
        if char in UPPER_MAP:
            octave_base = max(0, int(window['-UPPER-OCTAVE-'].Widget.get()) - 1)
            note = KEY_MAP[char] + octave_base * 24
            ch = allocate_channel_upper(char)
        elif char in LOWER_MAP:
            octave_base = max(0, int(window['-LOWER-OCTAVE-'].Widget.get()) - 1)
            note = KEY_MAP[char] + octave_base * 24
            ch = allocate_channel_lower(char)

        if ch is not None and note is not None:
            note_name = note_number_to_name(note)
            active_key_to_note[char] = note_name

            send_command(f"N:{ch},{note}")
            print(f"[ON] Key '{char}' ({note_name}) -> Part {ch} | Note: {note}")
            update_status_display(window)


def handle_note_off(event, window):
    char = event.char.lower() if event.char else ''
    if not char:
        return

    if char in active_key_to_channel:
        if char in active_key_to_note:
            del active_key_to_note[char]

        ch = release_channel(char)
        if ch is not None:
            send_command(f"O:{ch}")
            print(f"[OFF] Key '{char}' -> Part {ch}")
            update_status_display(window)


def handle_scroll(delta, window):
    direction = 1 if delta > 0 else -1
    try:
        if window['-RAD-NONE-'].get():
            return

        for key in PARAM_KEYS:
            is_coarse = window[f'-RAD-COARSE-{key}-'].get()
            is_fine = window[f'-RAD-FINE-{key}-'].get()

            if is_coarse or is_fine:
                step = coarse_step if is_coarse else FINE_STEP
                new_val = params[key] + (step * direction)
                params[key] = max(0, min(65535, new_val))
                window[f'-VAL-{key}-'].update(f"{params[key]:5d}")

                send_param_value(key, params[key], window)
                break

    except Exception as e:
        print(f"[SCROLL ERROR] {e}")


def do_enable_play(enable, window):
    window['-FILE-PLAY-'].update(disabled=not enable)
    window['-FILE-PAUSE-'].update(disabled=not enable)
    window['-BTN-ORGAN-'].update(disabled=not enable)
    update_status_display(window)


def handle_envelope_edit(event, window):
    char = event.char.lower() if event and event.char else ''
    if not char:
        return
    # Select Part 0–8 using key 1–9
    if char in '123456789':
        part_idx = int(char) - 1
        window[f'-RAD-PART-{part_idx}-'].update(value=True)
        set_all_param_color_unknown(window)
        query_envelope(part_idx)
        return

    # Select the 'Coarse' for A, V, D, S, R, or G key
    if char in LETTER_TO_PARAM_KEY:
        param_key = LETTER_TO_PARAM_KEY[char]
        window[f'-RAD-COARSE-{param_key}-'].update(value=True)
        return

    # Open the Coarseness drop-down in C key
    if char == 'c':
        combo_widget = window['-COARSENESS-'].Widget
        combo_widget.focus_set()
        # Open the Tk Combobox drop-down list
        combo_widget.event_generate('<Button-1>')
        return

    # Use F key to toggle Coarse/Fine for the currently selected parameter
    if char == 'f':
        for key in PARAM_KEYS:
            coarse_elem = window[f'-RAD-COARSE-{key}-']
            fine_elem = window[f'-RAD-FINE-{key}-']
            if coarse_elem.get():
                fine_elem.update(value=True)
                break
            if fine_elem.get():
                coarse_elem.update(value=True)
                break

# fixup for down key for Coarsenese dropdown combo
def on_combo_down(event, window):
  handle_scroll(-1, window)
  return "break"

# ================= TEC Settings window =================================

def tec_checkbox_enable():
    for key in range(9):
        window[f'-CHK-NOISE-{key}-'].update(disabled=False)
        window[f'-CHK-UTONE-{key}-'].update(disabled=False)


def tec_checkbox_disable():
    for key in range(9):
        window[f'-CHK-NOISE-{key}-'].update(disabled=True)
        window[f'-CHK-UTONE-{key}-'].update(disabled=True)


def tec_checkbox_clear():
    send_tec_enable()
    for key in range(9):
        window[f'-CHK-NOISE-{key}-'].update(value=False)
        window[f'-CHK-UTONE-{key}-'].update(value=False)
        send_command(f"E:{key},225,0")

def do_fuzz_enable():
    global fuzz_enabled
    send_tec_enable()
    send_command("E:0,228,1")
    tec_checkbox_clear()
    tec_checkbox_disable()
    fuzz_enabled = True

    
def do_fuzz_disable():
    global fuzz_enabled
    send_tec_enable()
    send_command("E:0,228,0")
    tec_checkbox_enable()
    # tec_checkbox_clear()
    fuzz_enabled = False

    
def open_tec_window(window):
    global fuzz_enabled
    
    tec_layout = []

    tec_layout.append([
        sg.Text("   No.", size=(7, 1), font=('Consolas', 10, 'bold')),
        sg.Text("Noise Period(0-31)", size=(18, 1), font=('Consolas', 10, 'bold')),
        sg.Text("Division ratio(0-4095)", size=(25, 1), font=('Consolas', 10, 'bold'))
    ])

    for i in range(12):
        p1_val = tec_params[i]['param1']
        p2_val = tec_params[i]['param2']

        row = [
            sg.Text(f"  #{i:02d}", size=(6, 1)),
            sg.Spin(
                values=[j for j in range(32)],
                initial_value=p1_val,
                key=f'-TEC-P1-{i}-',
                size=(12, 1)
            ),
            sg.Spin(
                values=[j for j in range(4096)],
                initial_value=p2_val,
                key=f'-TEC-P2-{i}-',
                size=(13, 1)
            )
        ]
        tec_layout.append(row)
    tec_layout.append([sg.Text("FUZZ Command"), sg.Push(), sg.Text("Parameter Tables")])
    tec_layout.append([
        sg.Button("Enable", key='-TEC-FUZZ-ENABLE-', disabled=fuzz_enabled),
        sg.Button("Disable", key='-TEC-FUZZ-DISABLE-', disabled=not fuzz_enabled),
        sg.Push(),
        sg.Button("Send", key='-TEC-SAVE-'),
        sg.Button("Cancel", key='-TEC-CANCEL-')
    ])

    tec_window = sg.Window("TEC Parameters", tec_layout, modal=True, finalize=True)

    while True:
        # The organ is always FUZZ ON by special song data,
        # so simply "FUZZ Enable/Disable" switches between Noise and Tone
        event, values = tec_window.read()
        if event == '-TEC-FUZZ-ENABLE-':
            do_fuzz_enable()
            tec_window['-TEC-FUZZ-ENABLE-'].update(disabled = True)
            tec_window['-TEC-FUZZ-DISABLE-'].update(disabled = False)
            window['-TXT-MIXER-SELECT-'].update(fuzz_busy_msg)
            break

        if event == '-TEC-FUZZ-DISABLE-':
            do_fuzz_disable()
            tec_window['-TEC-FUZZ-ENABLE-'].update(disabled = False)
            tec_window['-TEC-FUZZ-DISABLE-'].update(disabled = True)
            window['-TXT-MIXER-SELECT-'].update(use_setup_msg)
            break

        if event in (sg.WIN_CLOSED, '-TEC-CANCEL-'):
            print("[TEC] Cancelled.")
            break

        if event == '-TEC-SAVE-':
            print("[TEC] Saving and sending all parameters...")

            for i in range(12):
                p1 = int(values[f'-TEC-P1-{i}-'])
                p2 = int(values[f'-TEC-P2-{i}-'])

                p1 = max(0, min(31, p1))
                p2 = max(0, min(4095, p2))

                tec_params[i]['param1'] = p1
                tec_params[i]['param2'] = p2

                cmd1_val = (i << 8) | p1
                cmd1 = f"E:0,226,{cmd1_val}"
                send_command(cmd1)

                cmd2_val = (i << 12) | p2
                cmd2 = f"E:0,227,{cmd2_val}"
                send_command(cmd2)

                print(f"  -> Set #{i:02d} | Sent: {cmd1} / {cmd2}")

            save_tec_params()
            print("[TEC] Saved settings to startup.ini")
            break

    tec_window.close()


# ================= [MIDI] Modal window ========================

SPEED_CHOICES = [150, 200, 224, 255]
DEFAULT_SPEED = 200
ENV_HINT_SELECT = "            Please select an envelope source to enable the conversion"
ENV_HINT_LEGEND = "       A(Attack), V(Volume), D(Decay), S(Sustain), R(Release), G(Gap)"
V2V_WARN_MESSAGE = "This option overrides the Volume setting in the envelope"

def format_envelopes_summary(envelopes_dict):
    """Format a 9-part envelope dictionary into human-readable lines."""
    if not envelopes_dict:
        lines = [f"Part {p}: [Default / UNUSED]" for p in range(9)]
        return "\n".join(lines)

    lines = []
    for p in range(9):
        env = envelopes_dict.get(str(p))
        if not env:
            lines.append(f"Part {p}: [Default / UNUSED]")
        else:
            a = env.get('ATTACK', '-')
            v = env.get('VOLUME', '-')
            d = env.get('DECAY', '-')
            s = env.get('SUSTAIN', '-')
            r = env.get('RELEASE', '-')
            g = env.get('GAP', '-')
            lines.append(f"Part {p}: A={a} V={v} D={d} S={s} R={r} G={g}")
    return "\n".join(lines)


def open_option_window(parent_window, initial_mid_path=None, prefetched_tony_envs=None):
    """
    Open the MIDI-to-ALF conversion modal.
    Always starts with no envelope specified; Convert to ALF stays disabled
    until an envelope source is selected in the modal.
    Returns the exported .alf file path as a string if converted, or None if cancelled.
    """
    global last_mid_path
    global all_parts_env_buffer
    
    selected_mid_path = [initial_mid_path if initial_mid_path else None]
    current_json_data = {}
    # None indicates "no envelope specified yet"
    current_envelopes_data = None
    exported_alf_path = None

    def apply_envelope_selection(env_dict, source_label, window_elem):
        nonlocal current_envelopes_data
        current_envelopes_data = env_dict
        has_env = isinstance(current_envelopes_data, dict) and len(current_envelopes_data) > 0

        window_elem['-ENV-SOURCE-'].update(source_label if has_env else "")
        window_elem['-ENV-SUMMARY-'].update(format_envelopes_summary(current_envelopes_data))
        window_elem['-BTN-CONVERT-ALF-'].update(disabled=not has_env)

        if has_env:
            window_elem['-ENV-HINT-'].update(ENV_HINT_LEGEND, text_color=inactive_color)
        else:
            window_elem['-ENV-HINT-'].update(ENV_HINT_SELECT, text_color=active_color)

    def update_transpose_hint(raw_val, window_elem):
        try:
            raw = int(raw_val)
        except (TypeError, ValueError):
            raw = 0
        sign = "+" if raw >= 0 else "-"
        octave, cent24 = divmod(abs(raw), 24)
        if octave == 0 and cent24 == 0:
            trns = ""
        elif cent24 == 0:
            trns = f"({sign}{octave} octave)"
        elif octave == 0:
            trns = f"({sign}{cent24 * 50} cents)"
        else:
            trns = f"({sign}{octave} octave {sign}{cent24 * 50} cents)"
        window_elem['-OCTAVE-CENT-'].update(trns)

    def update_v2vconv_warning(checked):
        if checked == True:
            option_window['-V2V-CONV-WARN-'].update(V2V_WARN_MESSAGE)
        else:
            option_window['-V2V-CONV-WARN-'].update("")

    def update_json_display(json_path, window_elem):
        """Load or initialize config for the selected MIDI/JSON and populate non-envelope UI fields."""
        nonlocal current_json_data

        try:
            if json_path:
                current_json_data = midi2alf.load_or_create_config(json_path, selected_mid_path[0])
            else:
                current_json_data = {}

            # Title (4 lines)
            title_dict = current_json_data.get("title", {})
            for i in range(4):
                line_text = str(title_dict.get(str(i), "")).rstrip()
                window_elem[f'-TITLE-{i}-'].update(line_text)

            # Stereo
            window_elem['-STEREO-'].update(current_json_data.get("stereo", "LMRLMRLMR"))

            # Top-level transpose (quarter-tone / 50-cent steps)
            transpose_val = current_json_data.get("transpose", 0)
            window_elem['-TRANSPOSE-'].update(transpose_val)
            update_transpose_hint(transpose_val, window_elem)

            # Speed
            speed_val = current_json_data.get("speed", DEFAULT_SPEED)
            if speed_val not in SPEED_CHOICES:
                speed_val = DEFAULT_SPEED
            window_elem['-SPEED-'].update(value=speed_val)

            # Export options
            exp_opt = current_json_data.get("export_options", {})
            window_elem['-CHK-VVCONVERT-'].update(exp_opt.get("velocity_volume", True))
            update_v2vconv_warning(exp_opt.get("velocity_volume", True))
            window_elem['-SPIN-GAMMA-'].update(exp_opt.get("velocity_gamma", 1.0))
            window_elem['-CHK-TON-'].update(exp_opt.get("ton", False))
            
            
            # Enable "From JSON" button if JSON has an envelopes dict
            has_json_env = isinstance(current_json_data.get("envelopes"), dict)
            window_elem['-BTN-JSON-ENV-'].update(disabled=not has_json_env)

            print(f"[Option] Loaded config for {json_path}")
        except Exception as e:
            print(f"[Option Error] Failed to load config: {e}")

    def save_current_json(json_path, window_elem, win_values):
        """Save current modal settings and selected envelopes into the target JSON file."""
        if not json_path:
            sg.popup_error("No MIDI file or target JSON path has been specified.")
            return False
        if not isinstance(current_envelopes_data, dict):
            sg.popup_error("Please specify envelopes before converting.")
            return False
        try:
            title_dict = {}
            for i in range(4):
                raw_text = win_values.get(f'-TITLE-{i}-', "")
                filtered_text = "".join(ch for ch in raw_text if 0x20 <= ord(ch) <= 0x7E)[:40]
                title_dict[str(i)] = filtered_text.ljust(40)

            stereo_text = win_values.get('-STEREO-', "LMRLMRLMR")[:9].upper().ljust(9, 'L')

            try:
                speed_val = int(win_values.get('-SPEED-', DEFAULT_SPEED))
            except ValueError:
                speed_val = DEFAULT_SPEED

            try:
                transpose_val = int(win_values.get('-TRANSPOSE-', 0))
            except ValueError:
                transpose_val = 0

            try:
                gamma_val = float(win_values.get('-SPIN-GAMMA-', 1.0))
            except ValueError:
                gamma_val = 1.0

            ton_flag = bool(win_values.get('-CHK-TON-', False))

            updated_data = dict(current_json_data) if isinstance(current_json_data, dict) else {}
            updated_data["title"] = title_dict
            updated_data["stereo"] = stereo_text
            updated_data["transpose"] = transpose_val
            updated_data["speed"] = speed_val
            updated_data["envelopes"] = current_envelopes_data

            exp_opt = dict(updated_data.get("export_options", {}))
            exp_opt.pop("transpose", None)
            exp_opt["velocity_volume"] = bool(win_values.get('-CHK-VVCONVERT-', True))
            exp_opt["velocity_gamma"] = gamma_val
            exp_opt["ton"] = ton_flag
            updated_data["export_options"] = exp_opt

            with open(json_path, 'w', encoding='utf-8') as f:
                json.dump(updated_data, f, indent=4, ensure_ascii=False)

            return True
        except Exception as e:
            sg.popup_error(f"Failed to save JSON:\n{e}")
            return False

    gamma_values = [round(i * 0.01 + 0.45, 2) for i in range(178)]
    transpose_values = [i for i in range(-128, 128)]

    title_rows = []
    for i in range(4):
        title_rows.append([
            sg.Text(f"    Line {i+1}:", size=(11, 1)),
            sg.InputText("", key=f'-TITLE-{i}-', font=('Consolas', 12, 'bold'), size=(41, 1), enable_events=True)
        ])

    alf_option_layout = [
        # MIDI file selection
        [
            sg.Text("MIDI File:", size=(11, 1), font=("Consolas", 11, "bold")),
            sg.Text(
                selected_mid_path[0] or "",
                key="-MID-PATH-",
                size=(50, 2),
                pad=((5, 5), 5),
                font=("Consolas", 11),
                background_color="#705e52"
            ),
            sg.Button("Select MID...", key="-BROWSE-MID-")
        ],

        [sg.HSeparator()],

        [
            sg.Text("Envelopes for Conversion:", font=('Consolas', 11, 'bold')),
            sg.Text("", key='-ENV-SOURCE-', size=(12, 1), font=('Consolas', 11, 'bold')),
            sg.Push(),
            sg.Button("From Tony", key='-BTN-TONY-ENV-', tooltip="Query current envelopes from Tony"),
            sg.Button("Load .env", key='-BTN-LOAD-ENV-', tooltip="Load envelopes from an .env file"),
            sg.Button("From JSON", key='-BTN-JSON-ENV-', disabled=True, tooltip="Use envelopes stored in the selected MIDI's JSON")
        ],
        [
            sg.Multiline(
                format_envelopes_summary(None),
                key='-ENV-SUMMARY-',
                size=(78, 9),
                disabled=True,
                font=('Consolas', 11),
                background_color="#222"
            ),
        ],

        [sg.Text(ENV_HINT_SELECT, key='-ENV-HINT-', text_color=known_color)],

        [sg.HSeparator()],

        # Stereo & Transpose settings
        [
            sg.Text("Stereo settings:", size=(16, 1), font=('Consolas', 11, 'bold')),
            sg.InputText("LMRLMRLMR", key='-STEREO-', size=(10, 1), enable_events=True, tooltip="9 characters using L, M, R"),
            sg.Text("for Parts 0 through 8, from left to right", text_color=inactive_color)
        ],
        [
            sg.Text("Transpose (quarter tone):", size=(25, 1), font=('Consolas', 11, 'bold')),
            sg.Spin(key='-TRANSPOSE-', values=transpose_values, initial_value=0, size=(6, 1), background_color="#705e52", enable_events=True),
            sg.Text("", key='-OCTAVE-CENT-', text_color=inactive_color)
        ],

        [sg.HSeparator()],

        # Suggested speed setting
        [
            sg.Text("Suggested Speed:", size=(16, 1), font=('Consolas', 11, 'bold')),
            sg.Combo(SPEED_CHOICES, default_value=DEFAULT_SPEED, key='-SPEED-', size=(4, 1), enable_events=True, readonly=True),
            sg.Text("", key='-SPEED-HINT-', text_color=inactive_color)
        ],

        [sg.HSeparator()],

        # Title settings (4 lines x 40 chars)
        [
            sg.Text("Title (4 lines, 40 chars max):", font=('Consolas', 11, 'bold')),
            sg.Text("", key='-TITLE-HINT-', text_color=inactive_color)
        ],
        *title_rows,

        [sg.HSeparator()],

        [sg.Text("Export Options:", font=('Consolas', 11, 'bold')),
         sg.Text("", key='-V2V-CONV-WARN-', pad=(0,0), text_color=unknown_color)
        ],
        [
            # Volume & TON options
            sg.Checkbox("Convert MIDI Velocity to ALF Volume,", key='-CHK-VVCONVERT-', pad=((38, 0), 4), default=False, enable_events=True),
            sg.Text("with Gamma:"),
            sg.Spin(key='-SPIN-GAMMA-', values=gamma_values, initial_value=1.00, size=(6, 1), background_color="#705e52"),
        ],
        [
            # Action buttons: Convert to ALF or Cancel
            sg.Button("Convert to ALF", key='-BTN-CONVERT-ALF-', disabled=True, tooltip="Select envelopes first to enable conversion"),
            sg.Checkbox("Use TON format", key='-CHK-TON-', pad=(4, (8, 8)), default=False, tooltip="The .ton format is not compatible with ALF software"),
            sg.Push(),
            sg.Button("Cancel", key='-BTN-CANCEL-')
        ],
        [sg.Push()], # small vertical spacer
    ]

    option_window = sg.Window("MIDI to ALF Conversion", alf_option_layout, modal=True, finalize=True)

    # Make a copy of Tony's envelope
    prefetched_tony_envs = all_parts_env_buffer
 
    # Always start with no envelope selected
    apply_envelope_selection(None, "", option_window)

    if selected_mid_path[0]:
        json_init_path = Path(selected_mid_path[0]).with_suffix('.json')
        update_json_display(json_init_path, option_window)

    while True:
        event, values = option_window.read()

        if event in (sg.WIN_CLOSED, '-BTN-CANCEL-'):
            exported_alf_path = None
            break

        elif event == '-BROWSE-MID-':
            mid_path_str = sg.popup_get_file(
                "Select MID...",
                file_types=(("MIDI Files", "*.mid"), ("All Files", "*.*")),
                no_window=True,
            )
            if mid_path_str and Path(mid_path_str).exists():
                option_window['-MID-PATH-'].update(mid_path_str)
                selected_mid_path[0] = mid_path_str
                last_mid_path = mid_path_str
                json_path = Path(mid_path_str).with_suffix('.json')
                update_json_display(json_path, option_window)

        elif event == '-TRANSPOSE-':
            update_transpose_hint(values.get('-TRANSPOSE-', 0), option_window)

        elif event == '-SPEED-':
            if values.get('-SPEED-', 0) != 200:
                option_window['-SPEED-HINT-'].update("'Speed' setting won't affect the playback tempo")
            else:
                option_window['-SPEED-HINT-'].update("")

        elif event == '-BTN-TONY-ENV-':
            prefetched_tony_envs = {str(p): all_parts_env_buffer.get(p) for p in range(9)}
            if isinstance(prefetched_tony_envs, dict) and any(v is not None for v in prefetched_tony_envs.values()):
                apply_envelope_selection(dict(prefetched_tony_envs), "From Tony", option_window)
                print("[Option] Applied envelopes currently in use on Tony.")
            else:
                sg.popup_warning(
                    "No valid envelope data was received from Tony.",
                    title="From Tony",
                )

        elif event == '-BTN-JSON-ENV-':
            json_envs = current_json_data.get("envelopes")
            if isinstance(json_envs, dict):
                apply_envelope_selection(dict(json_envs), "From JSON", option_window)
                print("[Option] Selected envelopes from JSON")

        elif event == '-BTN-LOAD-ENV-':
            default_env = ""
            if selected_mid_path[0]:
                default_env = str(Path(selected_mid_path[0]).with_suffix('.env'))
            elif loaded_song_path:
                default_env = str(Path(loaded_song_path).with_suffix('.env'))

            env_file_str = sg.popup_get_file(
                "Select ENV File",
                default_path=default_env,
                file_types=(("Envelope Files", "*.env"), ("All Files", "*.*")),
                no_window=True
            )
            if env_file_str and Path(env_file_str).exists():
                try:
                    with open(env_file_str, 'r', encoding='utf-8') as f:
                        env_json = json.load(f)
                    loaded_envs = env_json.get("envelopes", env_json)
                    if isinstance(loaded_envs, dict):
                        apply_envelope_selection(loaded_envs, "Load .env", option_window)
                        print(f"[Option] Loaded envelopes from {env_file_str}")
                except Exception as e:
                    sg.popup_error(f"Failed to load ENV file:\n{e}")

        elif event == '-STEREO-':
            raw = values.get("-STEREO-", "").upper()
            counts = {"L": 0, "M": 0, "R": 0}
            valid_chars = []

            for ch in raw:
                if len(valid_chars) >= 9:
                    break
                if ch in counts and counts[ch] < 3:
                    counts[ch] += 1
                    valid_chars.append(ch)

            filtered = "".join(valid_chars)
            if filtered != values.get("-STEREO-", ""):
                option_window["-STEREO-"].update(filtered)

        elif isinstance(event, str) and event.startswith('-TITLE-'):
            text = values.get(event, "")
            filtered = "".join(ch for ch in text if 0x20 <= ord(ch) <= 0x7E)[:40]
            if filtered != text:
                option_window[event].update(filtered)
            raw_text = ""
            for i in range(4):
                raw_text += values.get(f'-TITLE-{i}-', "")
            if any(ord(c) > 0x5F for c in raw_text):
                option_window['-TITLE-HINT-'].update("Apple II cannot display lowercase letters")
            else:
                option_window['-TITLE-HINT-'].update("")

        elif event == '-CHK-VVCONVERT-':
            update_v2vconv_warning(bool(values.get('-CHK-VVCONVERT-', True)))
    
        elif event == '-BTN-CONVERT-ALF-':
            if not selected_mid_path[0]:
                sg.popup_error("Please select a MIDI file first.")
                continue

            mid_file_path = Path(selected_mid_path[0])
            json_path = mid_file_path.with_suffix('.json')

            if save_current_json(json_path, option_window, values):
                try:
                    output_alf = midi2alf.convert_midi_to_alf_file(
                        midi_path=str(mid_file_path),
                        config_path=str(json_path),
                        verbose=True
                    )
                    last_mid_path = str(mid_file_path)
                    exported_alf_path = str(output_alf)
                    sg.popup("Success", f"ALF file exported:\n{exported_alf_path}")
                    break
                except Exception as e:
                    sg.popup_error(f"Failed to convert MIDI to ALF:\n{e}")

    option_window.close()
    return exported_alf_path

# ==================== MAIN Window ===========================

def keybind_Organ(window):
    window.TKroot.unbind('<KeyPress>')
    window.TKroot.bind('<KeyPress>', lambda e: handle_note_on(e, window))
    window.TKroot.bind('<KeyRelease>', lambda e: handle_note_off(e, window))
    
def keybind_Envelope(window):
    window.TKroot.unbind('<KeyPress>')
    window.TKroot.unbind('<KeyRelease>')
    window.TKroot.bind('<KeyPress>', lambda e: handle_envelope_edit(e, window))

if __name__ == "__main__":

    # Load user presets from startup.ini
    load_user_presets()
    # Load TEC parameters from startup.ini
    load_tec_params()

    # GUI setup
    sg.theme('DarkAmber')
    sg.set_options(font=("Consolas", 12))
    default_text_color=sg.theme_text_color()

    # Temporary reference before window creation
    window = None

    UPPER_MAP, LOWER_MAP = make_keymaps(START_WITH_C)
    KEY_MAP = {**UPPER_MAP, **LOWER_MAP}

    param_columns = []
    GROUP_ID = 'PARAM_TARGET_GROUP'
    for key in PARAM_KEYS:
        col = [
            [sg.Text(f"[{key}]", font=('Consolas', 10, 'bold'))],
            [sg.Text(
                f"{params[key]:5d}",
                key=f'-VAL-{key}-',
                font=('Consolas', 12, 'bold'),
                background_color='#222',
                text_color=unknown_color,
                tooltip=PARAM_TOOLTIPS.get(key, key)
            )],
            [sg.Radio("Coarse", group_id=GROUP_ID, key=f'-RAD-COARSE-{key}-')],
            [sg.Radio("Fine", group_id=GROUP_ID, key=f'-RAD-FINE-{key}-')]
        ]
        param_columns.append(sg.Column(col, element_justification='l'))

    PART_GROUP_ID = 'PART_SELECT_GROUP'
    labels = [str(i) for i in range(9)]
    target_parts = [
        sg.Radio(label, group_id=PART_GROUP_ID, key=f'-RAD-PART-{key}-', default=(key == 0), enable_events=True)
        for key, label in enumerate(labels)
    ]
    noise_parts = [
        sg.Checkbox(label, key=f'-CHK-NOISE-{key}-', enable_events=True, disabled=False)
        for key, label in enumerate(labels)
    ]
    utone_parts = [
        sg.Checkbox(label, key=f'-CHK-UTONE-{key}-', enable_events=True, disabled=False)
        for key, label in enumerate(labels)
    ]

    user_preset_buttons = [
        sg.Button(user_presets_data[k]['label'], key=f'-USER-PRESET-{k}-', pad=(3, 0))
        for k in range(4)
    ]

    layout = [
        [
            sg.Button("Organ", key='-BTN-ORGAN-'),
            sg.Text(inactive_msg, key='-STATUS-TEXT-', size=(20, 1), font=('Consolas', 14, 'bold'), background_color='#111', text_color=inactive_color),
            sg.Push(),
            sg.Text(" Song File:"),
            sg.FilesBrowse(
                "Load",
                key='-FILE-LOAD-',
                file_types=(("Song Files (*.alf, *.ton)", "*.alf;*.ton"),("ALF Files", "*.alf"),("TON Files", "*.ton"),("All Files", "*.*")),
                target='-PATH-FLD-'
            ),
            sg.InputText("", key='-PATH-FLD-', visible=False, enable_events=True),
            sg.Button("Play", key='-FILE-PLAY-'),
            sg.Button("Pause", key='-FILE-PAUSE-'),
            sg.Button("MIDI", key='-BTN-MIDI-', tooltip="Convert MIDI file to ALF")
        ],
        [sg.HSeparator()],
        [sg.Text("Envelope settings:"), sg.Text("     Mouse wheel or Up/Down key to change the value", text_color=inactive_color)],
        [sg.Text("    Part ")] + target_parts + [
            sg.Push(),
            sg.Button("UL", key='-BTN-READ-FILE-', tooltip="Upload envelopes from an .env file"),
            sg.Button("DL", key='-BTN-SAVE-FILE-', tooltip="Download envelopes and save to an .env file")
        ],
        param_columns,
        [
            sg.Radio("🔒", group_id=GROUP_ID, key='-RAD-NONE-', pad=((10,0),0), default=True),
            sg.Push(),
            sg.Text("Coarseness:", size=(11, 1), pad=(0,(0,8))),
            sg.Combo(COARSENESS_CHOICE, default_value=DEFAULT_COARSENESS, key='-COARSENESS-', size=(5, 1), pad=(0,(0,8)), enable_events=True, readonly=True),
            sg.Push(),
            sg.Text("Right-click to save the user preset", pad=(0,(18,6)), text_color=inactive_color)
        ],
        [],
        [
            sg.Text("Presets:"),
            sg.Button("Piano", key='-PRESET-PIANO-'),
            sg.Button("Organ", key='-PRESET-ORGAN-'),
            sg.Button("Pad", key='-PRESET-PAD-'),
            sg.Push()
        ] + user_preset_buttons,

        [sg.HSeparator()],
        [sg.Text("Mixer settings:"), sg.Push(), sg.Text(use_setup_msg, key='-TXT-MIXER-SELECT-', text_color=inactive_color)],
        [sg.Text("  Noise Part")] + noise_parts + [sg.Push(), sg.Button("Setup", key='-BTN-TEC-')],
        [sg.Text("  uTone Part")] + utone_parts,

        [sg.HSeparator()],
        [sg.Text("Organ settings:"), sg.Text("   Upper keys: QWERTY... Lower keys: ZXCVB...", text_color=inactive_color)],
        [
            sg.Text("  Upper keys: Octave"),
            sg.Slider(key='-UPPER-OCTAVE-', size=(16, 12), pad=(5, (0, 12)), range=(0, 8), default_value=4, resolution=1, orientation='h', enable_events=True),
            sg.Text("Assign Part 0 to", key='-UPPER-KEYS-'),
            sg.Slider(key='-ALLOCATE-PARTS-', size=(12, 12), pad=(5, (0, 12)), range=(0, 7), default_value=4, resolution=1, orientation='h', enable_events=True)
        ],
        [
            sg.Text("  Lower keys: Octave"),
            sg.Slider(key='-LOWER-OCTAVE-', size=(16, 12), pad=(5, (0, 12)), range=(0, 8), default_value=3, resolution=1, orientation='h', enable_events=True),
            sg.Text("Assign Part 5 to 8", key='-LOWER-KEYS-'),
            sg.Push(),
            sg.Button("Quit", pad=(5, (0)))
        ]
    ]

    window = sg.Window("Tony's Organ", layout, finalize=True)

    # Check if midi2alf.py exists
    midi2alf_path = Path("midi2alf.py")
    if not midi2alf_path.exists():
        window['-BTN-MIDI-'].update(disabled=True)
        window['-BTN-MIDI-'].set_tooltip('MIDI files cannot be used because midi2alf.py was not found.')
    else:
        import midi2alf

    # Serial port initialization
    if not init_serial_connection():
        window.close()
        raise SystemExit

    # Put Tony into direct mode
    init_tony()
    do_fuzz_disable() # Always keep FUZZ disabled at first
    
    # Discard received data
    if ser and ser.is_open:
        ser.reset_input_buffer()

    # Start the receive thread
    stop_event = threading.Event()
    t = threading.Thread(target=safe_serial_reader, args=(ser, stop_event), daemon=True)
    t.start()

    # Query information for initial Part 0
    query_envelope(0)

    # Bind right-click event to user preset buttons
    for k in range(4):
        btn_elem = window[f'-USER-PRESET-{k}-']
        btn_elem.Widget.bind(
            '<Button-3>',
            lambda e, idx=k:
                # Do NOT call handle_user_preset_right_click directly here;
                # sg.popup_get_text() breaks the Tk event loop.
                window.write_event_value('-USERPRESET-RCLICK-', idx)
        )

    # Bind key and wheel events to TKroot
    keybind_Envelope(window)
    window.TKroot.bind('<MouseWheel>', lambda e: handle_scroll(e.delta, window))
    window.TKroot.bind('<Up>', lambda e: handle_scroll(1, window))
    window.TKroot.bind('<Down>', lambda e: handle_scroll(-1, window))
    # capture down key for Coarseness drop down
    combo_widget = window['-COARSENESS-'].Widget
    combo_widget.bind('<Down>', lambda e: on_combo_down(e, window))
    combo_widget.bind('<Return>', lambda e: (window.TKroot.focus_set(), None)[1])
 
    # ---------------- MAIN Event Loop --------------------
    while True:
        event, values = window.read()

        if event in (sg.WIN_CLOSED, 'Quit'):
            break

        elif event == '-BTN-ORGAN-':
            send_command("I:")
            do_enable_play(False, window)
            time.sleep(0.1)
            keybind_Organ(window)
            query_envelope(get_selected_part(window))

        elif event == '-BTN-TEC-':
            open_tec_window(window)

        elif event == '-PRESET-PIANO-':
            apply_preset(PRESETS['PIANO'], window)

        elif event == '-PRESET-ORGAN-':
            apply_preset(PRESETS['ORGAN'], window)

        elif event == '-PRESET-PAD-':
            apply_preset(PRESETS['PAD'], window)

        elif isinstance(event, str) and event.startswith('-USER-PRESET-'):
            idx = int(event.split('-')[3])
            apply_preset(user_presets_data[idx]['params'], window)

        elif event == '-BTN-SAVE-FILE-':
            save_all_envelopes_to_file(loaded_song_path, window)

        elif event == '-BTN-READ-FILE-':
            load_all_envelopes_from_file(loaded_song_path, window)

        elif event == '-BTN-MIDI-':
            # Query the latest envelopes for all parts
            all_parts_env_buffer.clear()
            query_all_envelopes() # prefetch all part envelope
            exported_alf = open_option_window(window, initial_mid_path=last_mid_path)
            if exported_alf:
                load_and_send_alf(exported_alf, window)

        elif event == '-PATH-FLD-': # When song file path assigned
            keybind_Envelope(window)
            load_songfile(values['-PATH-FLD-'], window)

        elif event == '-FILE-PLAY-':
            send_command("PL:")
            time.sleep(0.1)
            query_envelope(get_selected_part(window))

        elif event == '-FILE-PAUSE-':
            send_command("PA:")

        elif event == '-FILE-CLEAR-':
            send_command("I:")

        elif event == '-ALLOCATE-PARTS-':
            upper_channels = int(values['-ALLOCATE-PARTS-']) + 1
            lower_channels = NUM_CHANNELS - upper_channels
            print(f"upper {upper_channels}, lower {lower_channels}")
            if upper_channels == 1:
                window['-UPPER-KEYS-'].update("Assign Part 0   ")
            else:
                window['-UPPER-KEYS-'].update("Assign Part 0 to")
            if lower_channels == 1:
                window['-LOWER-KEYS-'].update("Assign Part 8   ")
            else:
                window['-LOWER-KEYS-'].update(f"Assign Part {upper_channels} to 8")

        elif event == '-UPPER-OCTAVE-':
            if values['-UPPER-OCTAVE-'] == 0:
                UPPER_MAP = make_keymaps(START_WITH_A)[0]
            else:
                UPPER_MAP = make_keymaps(START_WITH_C)[0]
            KEY_MAP = {**UPPER_MAP, **LOWER_MAP}

        elif event == '-LOWER-OCTAVE-':
            if values['-LOWER-OCTAVE-'] == 0:
                LOWER_MAP = make_keymaps(START_WITH_A)[1]
            else:
                LOWER_MAP = make_keymaps(START_WITH_C)[1]
            KEY_MAP = {**UPPER_MAP, **LOWER_MAP}

        elif event == '-COARSENESS-':
            coarse_step = values['-COARSENESS-']

        elif event == '-USERPRESET-RCLICK-':
            idx = values[event]
            handle_user_preset_right_click(idx, window)

        elif isinstance(event, str) and event.startswith('-CHK-NOISE-'):
            if values[event]:
                mixer_mode |= 1
            else:
                mixer_mode &= ~(1)
            parts = event.split('-')
            part_num = int(parts[3])
            set_mixer(part_num, window)

        elif isinstance(event, str) and event.startswith('-CHK-UTONE-'):
            if values[event]:
                mixer_mode |= 2
            else:
                mixer_mode &= ~(2)
            parts = event.split('-')
            part_num = int(parts[3])
            set_mixer(part_num, window)

        elif isinstance(event, str) and event.startswith('-RAD-PART-'):
            # When the part selection radio button is pressed
            selected_part = get_selected_part(window)
            set_all_param_color_unknown(window)
            query_envelope(selected_part)

    try:
        window.TKroot.unbind('<KeyPress>')
        window.TKroot.unbind('<KeyRelease>')
        window.TKroot.unbind('<MouseWheel>')
        window.TKroot.unbind('<Up>')
        window.TKroot.unbind('<Down>')
        combo_widget.unbind('<Down>')
        combo_widget.unbind('<Return>')
    except Exception:
        pass

    exit_tony()
    stop_event.set()
    window.close()

    if ser and ser.is_open:
        ser.close()