# Timestamper Tool (ALF Lyric Synchronizer)

**Timestamper Tool** is a Python GUI application designed to create `.tlc` (Tony Lyric) files for displaying synchronized lyrics during song playback on the **Tony** synthesizer board via a USB serial connection.

Version 1.0 — Copyright (c) 2026 Masato Negishi

---

## Features

* **Two-Stage Workflow:**
  * **Text Edit Mode:** Edit raw lyrics and automatically validate against the 40-character-per-line hardware display limit.
  * **Time Stamp Mode:** Capture real-time playback tick positions from Tony using the `Space` bar as the song plays.
* **Precision Retiming:** Click any word or timestamp tag to re-record its timing, or fine-tune individual tick values using the `Up` / `Down` arrow keys.
* **Integrated Transport Controls:** Play, Pause, Fast-Forward (`>>`), and adjust playback tempo directly from the PC interface.
* **Live Synchronization Testing:** Saving automatically generates the `.tlc` file and transmits it to Tony so you can immediately verify lyric timing.
* **Auto-Port Detection:** Automatically saves your selected serial port to `startup.ini` for future sessions.

---

## Requirements

* **Python 3.8+**
* **Required Python Packages:**
  * `FreeSimpleGUI` (`5.2.0.post1` or compatible)
  * `pyserial`

Install dependencies via pip:
```bash
pip install FreeSimpleGUI pyserial
```

---

## Preparation

1. **Prepare Lyrics (`.txt`):**
   Create a plain ASCII `.txt` file containing the lyrics for your song. Ensure that **no single line exceeds 40 characters**.
2. **Prepare Song Data (`.alf`):**
   Ensure the corresponding `.alf` song file is either:
   * Located in the **same directory** with the **same base filename** as your lyrics file (e.g., `song01.txt` and `song01.alf`), **OR**
   * Already loaded and active on the Tony synthesizer board.
3. **Hardware Connection:**
   Connect your Tony synthesizer board to your PC via USB before launching the application.

---

## Usage Guide

1. **Launch the Application:**
   ```bash
   python Timestamper.py
   ```
   If prompted, select the COM/Serial port connected to Tony. The tool will automatically switch Tony into `DIRECT` mode.

2. **Load Lyrics:**
   * Click **Load** and select your `.txt` (new project) or `.tlc` (existing project) file.
   * If a matching `.alf` file is found locally and isn't already loaded on Tony, it will be uploaded automatically.

3. **Edit & Validate Lyrics (Text Edit Mode):**
   * Review or edit your lyrics in the left pane.
   * Set the **Time Lag** offset if needed (default: `-75` ticks, used to compensate for human reaction delay).
   * Click **Save** to validate line lengths (max 40 chars) and transition to **Time Stamp Mode**.

4. **Record Timestamps (Time Stamp Mode):**
   * Click **Play** to start song playback on Tony.
   * Press the **`Space`** bar in rhythm with each word or blank line (`♪`) as it is sung.
   * Recorded segments turn **turquoise**, and the active target word is highlighted in **orange**.

5. **Fine-Tune & Save:**
   * **Re-record a section:** Click any word in the left pane (or any `<tick>` / `[tick]` tag in the right pane) to move the cursor there, then press `Space` during playback to overwrite.
   * **Nudge timing:** Select a timestamp and use the **`↑`** / **`↓`** buttons (or keyboard Up/Down arrow keys) to adjust the tick value by $\pm 1$.
   * Click **Save** at any time to write the `.tlc` file to disk and upload it to Tony for live karaoke playback testing.
   * Click **Reset** to clear all recorded timestamps and return to Text Edit Mode.

---

## File Format Reference (`.tlc`)

* `T<offset>`: Optional header line specifying global tick lag compensation (e.g., `T-75`).
* `<tick>`: Absolute tick timestamp placed at the beginning of a line.
* `[tick]`: Absolute tick timestamp placed before subsequent words within a line.

## License

 MIT License