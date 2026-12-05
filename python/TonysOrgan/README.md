# Tony's Organ (`TonysOrgan.py`)

Support software for using the **Tony** synthesizer board over USB Serial port with `FreeSimpleGUI`. It lets you play notes from your computer keyboard, experiment with envelope and mixer/TEC settings, upload/download part envelopes via `.env` files, and convert MIDI files into `.alf` (and optionally `.ton`) files using `midi2alf.py`.

Version 1.0 — Copyright (c) 2026 Masato Negishi

---

## Key Features

* **Direct Mode & Song Playback**
  * Switches Tony into `[DIRECT MODE]` on startup and restores normal Monitor modes on exit.
  * **Load**: Reads `.alf` files and sends them to Tony's song buffer.
  * **Play / Pause**: Controls playback of the loaded song data.
  * **Organ**: Switches back to direct organ mode and disables song playback controls until a song is loaded.
* **Envelope Editing & Presets**
  * Adjust `ATTACK`, `VOLUME`, `DECAY`, `SUSTAIN`, `RELEASE`, and `GAP` per part (0–8) using **Coarse** (200) or **Fine** (1) step selection with the mouse wheel or `Up`/`Down` arrow keys. (You can adjust the degree of coarseness in the "Coarseness" box.)
  * Apply built-in presets (**Piano**, **Organ**, **Pad**) or save/load up to 4 custom user presets in `startup.ini` (right-click a user preset button to rename and save current parameters).
  * Keyboard Shortcuts (Effective only when Organ mode is OFF):
    - `1`–`9`: Select Part 0–8
    - `A`, `V`, `D`, `S`, `R`, `G`: Select **Coarse** step mode for Attack, Volume, Decay, Sustain, Release, or Gap
    - `F`: Toggle between **Coarse** and **Fine** step mode for the currently selected parameter
    - `C`: Open the **Coarseness** dropdown menu (use `Up`/`Down` to select and `Enter` to confirm)
* **Envelope Files (`.env`)**
  * **DL**: Download: Queries all parts (`0`–`8`) from Tony and saves the envelope settings to a `.env` file (JSON structure containing `"envelopes"`).
  * **UL**: Upload: Loads envelopes from a `.env` file and sends them to Tony.
* **MIDI to ALF Conversion Modal (`MIDI`)**
  * Requires `midi2alf.py` in the same directory (if missing, the `MIDI` button is disabled).
  * Always starts with **no envelope source selected** , shows `Select envelope source to enable conversion`, and keeps **Convert to ALF** disabled until an envelope source is chosen.
  * Select a `.mid` file and edit conversion settings stored in `[filename].json`:
    * **Envelopes for Conversion** (`From Tony`, `Load .env`, `From JSON`): Query live envelopes from Tony, load an `.env` file, or use envelopes stored in the MIDI's JSON (when present), displaying the active source label next to the heading.
    * **Stereo**: 9-character part routing string (`L`, `M`, `R`).
    * **Transpose (quarter tone)**: Quarter-tone / 50-cent shift (`-128` to `127`, stored as top-level `transpose` in JSON).
    * **Suggested Speed**: Tick timing selector (`150`, `200`, `224`, `255`; default `200`). Changing `Suggested Speed` adjusts tick resolution and the suggested speed value in the ALF data without changing the playback tempo.
    * **Title**: Up to 4 lines of ASCII text (40 characters max per line).
    * **Export Options**: Toggle velocity-to-volume conversion (`Convert MIDI Velocity to ALF Volume`) with `Gamma`, and toggle `.ton` output generation (`Use TON format`).
  * Exit actions:
    * **Convert to ALF**: Saves the JSON settings, converts the MIDI file via `midi2alf.convert_midi_to_alf_file()`, and loads/sends the resulting `.alf` data just like **Load**.
    * **Cancel**: Closes the modal without converting or changing loaded song state.
* **Mixer & TEC Settings (`Setup`)**
  * Toggle `Noise Part` and `uTone Part` checkboxes per part.
  * Open **TEC Parameters** (`Setup`) to configure 12 entries (`#00`–`#11`) of noise period (`0`–`31`) and division ratio (`0`–`4095`), toggle `FUZZ` (`Enable` / `Disable`), and save to `startup.ini`.
  * Note: For `TEC` parameters, `#00` corresponds to `A`, `#01` to `A#`, and so on (octave settings are ignored). Setting an octave slider to `0` starts the keyboard mapping at `A` to make testing `TEC` alignment easier.
* **Computer Keyboard Mapping**
  * Upper row (`1`–`0`, `q`–`p`) and lower row (`a`–`;`, `z`–`/`) play notes across parts `0`–`8`, configurable via `Upper keys: Octave`, `Lower keys: Octave`, and `Assign Part 0 to ...` sliders.

---

## Requirements

* Python 3.x
* `pyserial` (`serial`, `serial.tools.list_ports`)
* `FreeSimpleGUI`
* `midi2alf.py` (placed in the same folder as `TonysOrgan.py`)
* `alf2ton.py` (placed in the same folder as `TonysOrgan.py`)
---

## Typical Workflow

1. Connect **Tony** via USB and launch `TonysOrgan.py` (`python TonysOrgan.py`). Confirm or select the serial port if prompted.
2. Tweaking part envelopes? Adjust parameters on the main screen, or use **DL** to save `.env` / **UL** to upload `.env`.
3. Click **MIDI**, choose a `.mid` file, select an envelope source (`From Tony`, `Load .env`, or `From JSON`), adjust stereo, transpose, speed, title, and export options as needed, then click **Convert to ALF** to build and send the `.alf` to Tony.
4. Click **Play** to audition the song, or play directly with the computer keyboard.

---

## License

 MIT License