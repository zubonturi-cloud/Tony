"""
    alf2ton.py - ALF (ENTRY compatible) <-> TON (Tony compressed format) converter
    Version 1.0
    Copyright (c) 2026 Masato Negishi (MIT License)

    Conversions performed by `midi2alf` tend to result in large ALF files, partly because they do not utilize
    ALF’s subroutine functionality and because MIDI velocity values ​​are converted into volume commands.

    Since the 'Tony' has a song buffer size limit (TONY_BUFFER_SIZE), large files may fail to play.
    This tool compresses file size by taking advantage of Tony's shorthand instruction extensions.

    Standard .alf files use fixed 3-byte instructions for every command. Tony's sound engine introduces
    extended command 0xD1, allowing variable-length pitch and rest commands to save duration bytes.
    Files optimized with this command use the .ton extension.

    Note: .ton files cannot be played on standard .alf players, but they can be losslessly converted
    back into standard .alf files.

    Format Details:
    .alf : Every instruction is 3 bytes (cmd, param_lo, param_hi).
    .ton : Variable-length pitch and rest commands using TEC command 0xD1 (short-hand).
            Not compatible with standard ENTRY or hardware PERFORM routines.
    
    .ton Rules (State tracked per part/track):
        length        : Current command length for notes/rests. Initial value: 3.
        last_duration : Duration of the previous note/rest. Undefined until the first note/rest is parsed.
                        Shared between pitch commands and rests.
        D1 n          : If n in (1..3), switches length to n. Invalid values are ignored.
                        D1 itself is always 3 bytes (D1, n, 0).
        Only pitch commands (0x00..0xBF) and rests (0xC0) obey `length`. All other commands remain 3 bytes.
            length=3 : cmd, param_lo, param_hi    duration = param
            length=2 : cmd, param_lo              duration = (last_duration & 0xFF00) | param_lo
            length=1 : cmd                        duration = last_duration
        File layout (Header & Footer) is identical to .alf.
        Subroutines (CALL/RETURN) are NOT supported in .ton files.

    Usage:
        - Run directly -> File picker dialog opens to select an .alf or .ton file.
        - As a module:
            import alf2ton
            ton_bytes = alf2ton.alf_to_ton(alf_bytes)   # .alf -> .ton
            alf_bytes = alf2ton.ton_to_alf(ton_bytes)   # .ton -> .alf
"""

from pathlib import Path

FOOTER_SIZE = 1 + 160            # Suggested speed (1 byte) + Title (160 bytes)
TONY_BUFFER_SIZE = 0x7000        # Tony song_buffer size limit (matches MID2ALF SONG_BUFFER_SIZE)

CMD_SHORTHAND = 0xD1             # TEC: Note/Rest shorthand length modifier
CMD_CALL = 0xC9
CMD_RETURN = 0xCA
NOTE_MAX = 0xC0                  # 0x00..0xBF = Notes, 0xC0 = Rest


class FormatError(ValueError):
    """Raised when a file cannot be converted or is corrupted."""


# ============ File Structure Layout Reader ============

def _read_layout(data):
    """
    Reads header and footer layout to determine part boundaries.
    Returns: (numpart, starts(header order), uniq(sorted start offsets),
              ends(start->end map), header_len, body_end)
    """
    if len(data) < 1 + FOOTER_SIZE:
        raise FormatError("File is too short.")
    numpart = data[0]
    if numpart < 1:
        raise FormatError("Invalid file: Number of parts is 0.")
    header_len = 1 + 2 * numpart
    if len(data) < header_len + FOOTER_SIZE:
        raise FormatError("File is too short (Header overlaps with Footer).")

    starts = [data[1 + 2 * i] | (data[2 + 2 * i] << 8) for i in range(numpart)]
    body_end = len(data) - FOOTER_SIZE

    if min(starts) != header_len:
        raise FormatError(
            "Parts do not begin immediately after the header. "
            "Files containing subroutines cannot be converted to .ton "
            "(First part at offset %d, expected %d)."
            % (min(starts), header_len))
    if max(starts) >= body_end:
        raise FormatError("Part start offset exceeds file boundaries.")

    uniq = sorted(set(starts))
    ends = {}
    for i, s in enumerate(uniq):
        ends[s] = uniq[i + 1] if i + 1 < len(uniq) else body_end
    return numpart, starts, uniq, ends, header_len, body_end


def _rebuild(data, layout, convert, acc=None):
    """Converts each part using convert() and rebuilds data with updated header offsets."""
    numpart, starts, uniq, ends, header_len, body_end = layout
    streams = {s: convert(data[s:ends[s]], "Part (at offset %d)" % s, acc) for s in uniq}

    new_start = {}
    body = bytearray()
    pos = header_len
    for s in uniq:
        new_start[s] = pos
        body += streams[s]
        pos += len(streams[s])
    if pos > 0xFFFF:
        raise FormatError("Part offset exceeds 16-bit limit (%d)." % pos)

    header = bytearray([numpart])
    for s in starts:
        header += new_start[s].to_bytes(2, "little")
    return bytes(header) + bytes(body) + data[body_end:]


# ============ .alf -> .ton ============

def _choose_modes(durs):
    """
    Selects optimal instruction lengths (1, 2, or 3 bytes) for each note/rest to minimize size.

    Uses Dynamic Programming to calculate the optimal shorthand mode switches.
    """
    n = len(durs)
    if n == 0:
        return []
    INF = float("inf")
    cost = [[INF] * 4 for _ in range(n)]     # cost[k][m] = cumulative bytes at index k using mode m
    back = [[0] * 4 for _ in range(n)]
    for k in range(n):
        for m in (3, 2, 1):
            if m == 2 and not (k > 0 and (durs[k] >> 8) == (durs[k - 1] >> 8)):
                continue
            if m == 1 and not (k > 0 and durs[k] == durs[k - 1]):
                continue
            if k == 0:                        # Default mode at start is 3
                cost[0][m] = m + (0 if m == 3 else 3)
                back[0][m] = 3
                continue
            best, bp = INF, 0
            for mp in (3, 2, 1):
                c = cost[k - 1][mp]
                if c == INF:
                    continue
                c += m + (0 if mp == m else 3)
                if c < best:
                    best, bp = c, mp
            cost[k][m] = best
            back[k][m] = bp
    m = min((3, 2, 1), key=lambda x: cost[n - 1][x])
    modes = [0] * n
    for k in range(n - 1, -1, -1):
        modes[k] = m
        m = back[k][m]
    return modes


def _pack_part(stream, label, acc=None):
    if len(stream) % 3:
        raise FormatError("%s: Part length is not a multiple of 3 (%d bytes)." % (label, len(stream)))
    items = []
    durs = []
    for i in range(0, len(stream), 3):
        cmd, lo, hi = stream[i], stream[i + 1], stream[i + 2]
        if cmd in (CMD_CALL, CMD_RETURN):
            raise FormatError("%s: Contains subroutines (CALL/RETURN), which are unsupported in .ton format." % label)
        if cmd == CMD_SHORTHAND:
            raise FormatError("%s: Already contains D1 shorthand commands." % label)
        if cmd <= NOTE_MAX:
            d = lo | (hi << 8)
            items.append((True, cmd, d))
            durs.append(d)
        else:
            items.append((False, cmd, lo, hi))

    modes = _choose_modes(durs)
    out = bytearray()
    mode = 3
    k = 0
    d1_count = 0
    for it in items:
        if not it[0]:
            out += bytes((it[1], it[2], it[3]))
            continue
        m = modes[k]
        k += 1
        if m != mode:
            out += bytes((CMD_SHORTHAND, m, 0))
            mode = m
            d1_count += 1
        cmd, d = it[1], it[2]
        if m == 3:
            out += bytes((cmd, d & 0xFF, d >> 8))
        elif m == 2:
            out += bytes((cmd, d & 0xFF))
        else:
            out += bytes((cmd,))

    if acc is not None:
        acc["notes"] = acc.get("notes", 0) + len(durs)
        acc["d1"] = acc.get("d1", 0) + d1_count
        for m in (1, 2, 3):
            key = "mode%d" % m
            acc[key] = acc.get(key, 0) + modes.count(m)
    return bytes(out)


def alf_to_ton(data, verify=True, stats=None):
    """
    Converts .alf byte sequence into .ton byte sequence.
    If verify=True, verifies round-trip conversion accuracy.
    """
    data = bytes(data)
    layout = _read_layout(data)
    acc = {}
    ton = _rebuild(data, layout, _pack_part, acc)
    if verify and ton_to_alf(ton) != data:
        raise AssertionError("Round-trip conversion failed to match original data (Converter bug).")
    if stats is not None:
        stats.update(acc)
        stats["alf_size"] = len(data)
        stats["ton_size"] = len(ton)
    return ton


# ============ .ton -> .alf ============

def _unpack_part(stream, label, acc=None):
    out = bytearray()
    n = len(stream)
    pos = 0
    length = 3
    last = None                              # last_duration (undefined)
    while pos < n:
        cmd = stream[pos]
        if cmd <= NOTE_MAX:
            if length == 3:
                if pos + 3 > n:
                    raise FormatError("%s: Unexpected EOF in note/rest command." % label)
                dur = stream[pos + 1] | (stream[pos + 2] << 8)
                pos += 3
            else:
                if last is None:
                    raise FormatError("%s: Shorthand note/rest used before last_duration is defined." % label)
                if length == 2:
                    if pos + 2 > n:
                        raise FormatError("%s: Unexpected EOF in note/rest command." % label)
                    dur = (last & 0xFF00) | stream[pos + 1]
                    pos += 2
                else:
                    dur = last
                    pos += 1
            last = dur
            out += bytes((cmd, dur & 0xFF, dur >> 8))
            continue

        if pos + 3 > n:
            raise FormatError("%s: Unexpected EOF in command stream." % label)
        lo, hi = stream[pos + 1], stream[pos + 2]
        pos += 3
        if cmd == CMD_SHORTHAND:
            if (lo | (hi << 8)) in (1, 2, 3):   # Ignore values outside 1..3
                length = lo | (hi << 8)
            continue                             # Exclude D1 instruction from output
        if cmd in (CMD_CALL, CMD_RETURN):
            raise FormatError("%s: Subroutines (CALL/RETURN) are not allowed in .ton files." % label)
        out += bytes((cmd, lo, hi))
    return bytes(out)


def ton_to_alf(data):
    """Expands .ton byte sequence into 3-byte fixed-length .alf byte sequence."""
    data = bytes(data)
    layout = _read_layout(data)
    return _rebuild(data, layout, _unpack_part)


# ============ Size Inspection ============

def part_sizes(data):
    """Returns a list of byte sizes for each part (common for .alf / .ton)."""
    layout = _read_layout(bytes(data))
    numpart, starts, uniq, ends, _, _ = layout
    return [ends[s] - s for s in starts]


def check_size(data, buffer_size=TONY_BUFFER_SIZE, label=".ton"):
    """Displays a warning if data exceeds buffer_size limit."""
    if len(data) <= buffer_size:
        return True
    print("Warning: %s file size (%d bytes) exceeds Tony's song_buffer limit (%d bytes) by %d bytes."
          % (label, len(data), buffer_size, len(data) - buffer_size))
    try:
        print("  Part sizes (bytes): "
              + ", ".join("%d:%d" % (i, s) for i, s in enumerate(part_sizes(data))))
    except FormatError:
        pass
    return False


def describe(stats):
    """Formats stats dictionary into a single descriptive string."""
    a, t = stats["alf_size"], stats["ton_size"]
    return ("%d -> %d bytes (Reduced by %d bytes, %.1f%%) / %d Notes & Rests "
            "(Mode 3:%d, Mode 2:%d, Mode 1:%d, D1 commands:%d)"
            % (a, t, a - t, (a - t) * 100.0 / a, stats["notes"],
               stats["mode3"], stats["mode2"], stats["mode1"], stats["d1"]))


# ============ File I/O Operations ============

def convert_file(path, buffer_size=TONY_BUFFER_SIZE, verbose=True):
    """
    Converts .alf -> .ton or .ton -> <name>_expanded.alf.
    Returns: Path object of the generated file.
    """
    path = Path(path)
    suffix = path.suffix.lower()
    if suffix not in (".alf", ".ton"):
        raise FormatError("File extension is neither .alf nor .ton: %s" % path.name)
    data = path.read_bytes()
    if suffix == ".alf":
        stats = {}
        out = alf_to_ton(data, stats=stats)
        out_path = path.with_suffix(".ton")
        out_path.write_bytes(out)
        if verbose:
            print("Exported: %s" % out_path)
            print("  " + describe(stats))
        check_size(out, buffer_size, ".ton")
    elif suffix == ".ton":
        out = ton_to_alf(data)
        out_path = path.with_name(path.stem + "_expanded.alf")
        out_path.write_bytes(out)
        if verbose:
            print("Exported: %s (%d -> %d bytes)" % (out_path, len(data), len(out)))
    return out_path


def main():
    from tkinter import Tk, filedialog
    root = Tk()
    root.withdraw()
    root.attributes("-topmost", True)
    path = filedialog.askopenfilename(
        title="Select ALF or TON file to convert",
        filetypes=[("ALF / TON", "*.alf *.ton"), ("All Files", "*.*")])
    root.destroy()

    if not path:
        print("No file selected. Exiting.")
        return
    try:
        convert_file(path)
    except FormatError as e:
        print("Conversion failed: %s" % e)


if __name__ == "__main__":
    main()