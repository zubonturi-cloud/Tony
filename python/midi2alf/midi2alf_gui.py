"""
    midi2alf_gui.py - Standalone GUI for MIDI -> ALF Converter (for Apple II / Thonny)
    Version 1.0
    Copyright (c) 2026 Masato Negishi (MIT License)

    Required libraries:
        - mido (required by midi2alf.py)
        - FreeSimpleGUI

    Usage:
        Place this file in the same folder as midi2alf.py and run it.
"""

import io
import json
from contextlib import redirect_stdout
from pathlib import Path
import FreeSimpleGUI as sg

import midi2alf

# Colors and constants
known_color = '#0f0'
active_color = '#0ff'
inactive_color = '#808080'

TARGET_CHOICES = ["MC16", "MC1"]
DEFAULT_TARGET = "MC16"

SPEED_CHOICES = [150, 200, 224, 255]
DEFAULT_SPEED = 200
ENV_HINT_TEXT = "Edit JSON directly (leave {} or omit parts/keys to use midi2alf defaults)"


def format_envelopes_json(envelopes_dict):
    """Format an envelopes dictionary as pretty-printed JSON text."""
    if not envelopes_dict:
        return "{}"
    return json.dumps(envelopes_dict, indent=4, ensure_ascii=False)


def build_default_envelopes_json():
    """Return pretty-printed JSON text containing default envelopes for all 9 parts."""
    defaults = {
        str(p): dict(midi2alf.HARDCODED_DEFAULTS["envelope"])
        for p in range(midi2alf.MAX_PARTS)
    }
    return json.dumps(defaults, indent=4, ensure_ascii=False)


def sanitize_stereo_string(raw_text, target_model):
    """
    Sanitize stereo routing string according to target model:
    - Up to 9 PSG letters ('L', 'M', 'R'), max 3 occurrences per PSG.
    - For 'MC1', an optional '*' may follow a letter (at most one '*' per PSG).
    - For 'MC16', '*' is stripped.
    """
    raw = (raw_text or "").upper()
    counts = {"L": 0, "M": 0, "R": 0}
    starred = {"L": False, "M": False, "R": False}
    result = []
    last_psg = None

    for ch in raw:
        if ch in counts:
            if sum(counts.values()) >= 9:
                break
            if counts[ch] < 3:
                counts[ch] += 1
                result.append(ch)
                last_psg = ch
        elif ch == "*" and target_model == "MC1" and last_psg is not None:
            if not starred[last_psg]:
                starred[last_psg] = True
                result.append("*")
                last_psg = None

    return "".join(result)


def parse_envelopes_json(raw_text):
    """
    Parse the Multiline JSON text into an envelopes dictionary.
    Empty or whitespace-only text returns {}.
    Raises ValueError with a clear message on invalid JSON or structure.
    """
    text = (raw_text or "").strip()
    if not text:
        return {}

    try:
        parsed = json.loads(text)
    except json.JSONDecodeError as e:
        raise ValueError(f"Invalid JSON in Envelopes:\n{e}")

    if not isinstance(parsed, dict):
        raise ValueError("Envelopes JSON must be a JSON object ({ ... }).")

    # Allow pasting either {"envelopes": {...}} or the inner {"0": {...}} directly
    if "envelopes" in parsed and isinstance(parsed["envelopes"], dict) and len(parsed) == 1:
        parsed = parsed["envelopes"]

    for part_key, part_val in parsed.items():
        if not str(part_key).isdigit():
            raise ValueError(f"Invalid part key '{part_key}': keys must be part numbers ('0'-'8').")
        if part_val is None:
            continue
        if not isinstance(part_val, dict):
            raise ValueError(f"Part '{part_key}' must be a JSON object or null.")
        for param_name, param_val in part_val.items():
            if param_val is None:
                continue
            try:
                int(param_val)
            except (TypeError, ValueError):
                raise ValueError(f"Part '{part_key}' -> '{param_name}' must be an integer or null.")

    return parsed


def main():
    sg.theme('DarkAmber')
    sg.set_options(font=("Consolas", 12))

    selected_mid_path = [None]
    current_json_data = {}

    def update_target_ui(target_val, window_elem, current_stereo=None):
        """Update hints and sanitize stereo string when target model changes."""
        if target_val == "MC1":
            window_elem['-STEREO-HINT-'].update("for Parts 0-8 (L/M/R,optional one * each)")
            window_elem['-TARGET-HINT-'].update("Assign channels 0->1->2 ('*' reserves ch2)")
        else:
            window_elem['-STEREO-HINT-'].update("for Parts 0 through 8, from left to right")
            window_elem['-TARGET-HINT-'].update("Assign channels 2->1->0 (ch 0 used last)")

        if current_stereo is not None:
            cleaned = sanitize_stereo_string(current_stereo, target_val)
            if cleaned != current_stereo:
                window_elem['-STEREO-'].update(cleaned)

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

    def load_config_for_mid(mid_path_str, window_elem):
        """Load or create [filename].json for the selected MIDI and populate UI fields."""
        nonlocal current_json_data

        mid_path = Path(mid_path_str)
        json_path = mid_path.with_suffix('.json')
        existed_before = json_path.exists()

        try:
            current_json_data = midi2alf.load_or_create_config(json_path, mid_path)

            # Title (4 lines)
            title_dict = current_json_data.get("title", {})
            for i in range(4):
                line_text = str(title_dict.get(str(i), "")).rstrip()
                window_elem[f'-TITLE-{i}-'].update(line_text)

            # Target model
            target_val = str(current_json_data.get("target", DEFAULT_TARGET)).upper()
            if target_val not in TARGET_CHOICES:
                target_val = DEFAULT_TARGET
            window_elem['-TARGET-'].update(value=target_val)

            # Stereo
            stereo_val = sanitize_stereo_string(current_json_data.get("stereo", "LMRLMRLMR"), target_val)
            window_elem['-STEREO-'].update(stereo_val)
            update_target_ui(target_val, window_elem)

            # Top-level transpose (quarter-tone / 50-cent steps)
            transpose_val = current_json_data.get("transpose", 0)
            window_elem['-TRANSPOSE-'].update(transpose_val)
            update_transpose_hint(transpose_val, window_elem)

            # Speed
            speed_val = current_json_data.get("speed", DEFAULT_SPEED)
            if speed_val not in SPEED_CHOICES:
                speed_val = DEFAULT_SPEED
            window_elem['-SPEED-'].update(value=speed_val)
            if speed_val != 200:
                window_elem['-SPEED-HINT-'].update("'Speed' setting won't affect the playback tempo")
            else:
                window_elem['-SPEED-HINT-'].update("")

            # Export options
            exp_opt = current_json_data.get("export_options", {})
            window_elem['-CHK-VVCONVERT-'].update(exp_opt.get("velocity_volume", True))
            window_elem['-SPIN-GAMMA-'].update(exp_opt.get("velocity_gamma", 1.0))

            # Envelopes: if an existing JSON already has envelopes, load them; otherwise start empty ({})
            has_json_env = existed_before and isinstance(current_json_data.get("envelopes"), dict)
            window_elem['-BTN-JSON-ENV-'].update(disabled=not has_json_env)
            if has_json_env:
                window_elem['-ENV-JSON-'].update(format_envelopes_json(current_json_data["envelopes"]))
            else:
                window_elem['-ENV-JSON-'].update("{}")

            window_elem['-BTN-CONVERT-ALF-'].update(disabled=False)
        except Exception as e:
            sg.popup_error(f"Failed to load configuration:\n{e}")

    def save_current_json(json_path, win_values):
        """Validate envelope JSON and save all settings into [filename].json."""
        try:
            envelopes_dict = parse_envelopes_json(win_values.get('-ENV-JSON-', "{}"))
        except ValueError as e:
            sg.popup_error(str(e))
            return False

        try:
            title_dict = {}
            for i in range(4):
                raw_text = win_values.get(f'-TITLE-{i}-', "")
                filtered_text = "".join(ch for ch in raw_text if 0x20 <= ord(ch) <= 0x7E)[:40]
                title_dict[str(i)] = filtered_text.ljust(40)

            target_val = str(win_values.get('-TARGET-', DEFAULT_TARGET)).upper()
            if target_val not in TARGET_CHOICES:
                target_val = DEFAULT_TARGET

            stereo_text = sanitize_stereo_string(win_values.get('-STEREO-', "LMRLMRLMR"), target_val)
            if not stereo_text:
                stereo_text = "LMRLMRLMR"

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

            updated_data = dict(current_json_data) if isinstance(current_json_data, dict) else {}
            updated_data["title"] = title_dict
            updated_data["target"] = target_val
            updated_data["stereo"] = stereo_text
            updated_data["transpose"] = transpose_val
            updated_data["speed"] = speed_val
            updated_data["envelopes"] = envelopes_dict

            exp_opt = dict(updated_data.get("export_options", {}))
            exp_opt.pop("transpose", None)
            exp_opt["velocity_volume"] = bool(win_values.get('-CHK-VVCONVERT-', True))
            exp_opt["velocity_gamma"] = gamma_val
            exp_opt["ton"] = False
            updated_data["export_options"] = exp_opt

            with open(json_path, 'w', encoding='utf-8') as f:
                json.dump(updated_data, f, indent=4, ensure_ascii=False)

            current_json_data.clear()
            current_json_data.update(updated_data)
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

    layout = [
        # MIDI file selection
        [
            sg.Text("MIDI File:", size=(11, 1), font=("Consolas", 11, "bold")),
            sg.Text(
                "",
                key="-MID-PATH-",
                size=(50, 2),
                pad=((5, 5), 5),
                font=("Consolas", 11),
                background_color="#705e52"
            ),
            sg.Button("Select MID...", key="-BROWSE-MID-")
        ],

        [sg.HSeparator()],

        # Editable Envelopes JSON section
        [
            sg.Text("Envelopes (JSON):", font=('Consolas', 11, 'bold')),
            sg.Push(),
            sg.Button("Defaults", key='-BTN-DEFAULT-ENV-', tooltip="Fill with default values for Parts 0-8"),
            sg.Button("Clear", key='-BTN-CLEAR-ENV-', tooltip="Reset to empty {} (use midi2alf defaults)"),
            sg.Button("From JSON", key='-BTN-JSON-ENV-', disabled=True, tooltip="Reload envelopes from the MIDI's .json file")
        ],
        [
            sg.Multiline(
                "{}",
                key='-ENV-JSON-',
                size=(78, 9),
                font=('Consolas', 11),
                background_color="#222"
            ),
        ],
        [sg.Text(ENV_HINT_TEXT, key='-ENV-HINT-', text_color=inactive_color)],

        [sg.HSeparator()],

        # Stereo, Target model & Transpose settings
        [
            sg.Text("Stereo settings:", size=(16, 1), font=('Consolas', 11, 'bold')),
            sg.InputText("LMRLMRLMR", key='-STEREO-', size=(13, 1), enable_events=True, tooltip="PSG routing per part: L, M, R (and '*' for MC1)"),
            sg.Text("for Parts 0 through 8, from left to right", key='-STEREO-HINT-', text_color=inactive_color)
        ],
        [
            sg.Text("Target model:", size=(16, 1), font=('Consolas', 11, 'bold')),
            sg.Combo(TARGET_CHOICES, default_value=DEFAULT_TARGET, key='-TARGET-', size=(6, 1), enable_events=True, readonly=True, tooltip="ALF ENTRY channel assignment model"),
            sg.Text("Assign channels 2->1->0 (ch 0 used last)", key='-TARGET-HINT-', text_color=inactive_color)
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

        [sg.Text("Export Options:", font=('Consolas', 11, 'bold'))],
        [
            sg.Checkbox("Convert MIDI Velocity to ALF Volume,", key='-CHK-VVCONVERT-', pad=((38, 0), 4), default=True),
            sg.Text("with Gamma:"),
            sg.Spin(key='-SPIN-GAMMA-', values=gamma_values, initial_value=1.00, size=(6, 1), background_color="#705e52"),
        ],
        [
            sg.Button("Convert to ALF", key='-BTN-CONVERT-ALF-', disabled=True, tooltip="Save JSON settings and convert MIDI to ALF"),
            sg.Push(),
            sg.Button("Quit", key='-BTN-QUIT-')
        ],
    ]

    window = sg.Window("MIDI to ALF Converter", layout, finalize=True)

    while True:
        event, values = window.read()

        if event in (sg.WIN_CLOSED, '-BTN-QUIT-'):
            break

        elif event == '-BROWSE-MID-':
            mid_path_str = sg.popup_get_file(
                "Select MID...",
                file_types=(("MIDI Files", "*.mid"), ("All Files", "*.*")),
                no_window=True,
            )
            if mid_path_str and Path(mid_path_str).exists():
                window['-MID-PATH-'].update(mid_path_str)
                selected_mid_path[0] = mid_path_str
                load_config_for_mid(mid_path_str, window)

        elif event == '-BTN-DEFAULT-ENV-':
            window['-ENV-JSON-'].update(build_default_envelopes_json())

        elif event == '-BTN-CLEAR-ENV-':
            window['-ENV-JSON-'].update("{}")

        elif event == '-BTN-JSON-ENV-':
            json_envs = current_json_data.get("envelopes")
            if isinstance(json_envs, dict):
                window['-ENV-JSON-'].update(format_envelopes_json(json_envs))

        elif event == '-TARGET-':
            target_val = values.get('-TARGET-', DEFAULT_TARGET)
            update_target_ui(target_val, window, current_stereo=values.get('-STEREO-', ""))

        elif event == '-STEREO-':
            target_val = values.get('-TARGET-', DEFAULT_TARGET)
            raw = values.get("-STEREO-", "")
            filtered = sanitize_stereo_string(raw, target_val)
            if filtered != raw:
                window["-STEREO-"].update(filtered)

        elif event == '-TRANSPOSE-':
            update_transpose_hint(values.get('-TRANSPOSE-', 0), window)

        elif event == '-SPEED-':
            if values.get('-SPEED-', 0) != 200:
                window['-SPEED-HINT-'].update("'Speed' setting won't affect the playback tempo")
            else:
                window['-SPEED-HINT-'].update("")

        elif isinstance(event, str) and event.startswith('-TITLE-'):
            text = values.get(event, "")
            filtered = "".join(ch for ch in text if 0x20 <= ord(ch) <= 0x7E)[:40]
            if filtered != text:
                window[event].update(filtered)
            raw_text = ""
            for i in range(4):
                raw_text += values.get(f'-TITLE-{i}-', "")
            if any(ord(c) > 0x5F for c in raw_text):
                window['-TITLE-HINT-'].update("Apple II cannot display lowercase letters")
            else:
                window['-TITLE-HINT-'].update("")

        elif event == '-BTN-CONVERT-ALF-':
            if not selected_mid_path[0]:
                sg.popup_error("Please select a MIDI file first.")
                continue

            mid_file_path = Path(selected_mid_path[0])
            json_path = mid_file_path.with_suffix('.json')

            if save_current_json(json_path, values):
                window['-BTN-JSON-ENV-'].update(disabled=False)
                try:
                    log_buf = io.StringIO()
                    with redirect_stdout(log_buf):
                        output_alf = midi2alf.convert_midi_to_alf_file(
                            midi_path=str(mid_file_path),
                            config_path=str(json_path),
                            verbose=True,
                            ton=False
                        )
                    log_text = log_buf.getvalue().strip()
                    msg = f"ALF file exported:\n{output_alf}"
                    if log_text:
                        msg += f"\n\n{log_text}"
                    sg.popup("Success", msg)
                except Exception as e:
                    sg.popup_error(f"Failed to convert MIDI to ALF:\n{e}")

    window.close()


if __name__ == "__main__":
    main()