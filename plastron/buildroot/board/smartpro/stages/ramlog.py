#!/usr/bin/env python3
"""The RAM-log card's kernel log, for scripts/build-smartpro-stages.sh --ramlog
and for reading what the card brings back.

    ramlog.py map SYSTEM.MAP KERNEL.CONFIG KERNEL_ADDR > zy-ramlog-map.txt
    ramlog.py read zy-ramlog-map.txt zy-ram-N.bin
    ramlog.py lanes zy-ram-N.bin

map: where the kernel (4.9, no KASLR) keeps its log, as physical addresses
for a kernel booted at KERNEL_ADDR (_text there, booti's own place for it):
the range U-Boot writes back after a reset (base and size, whole pages,
from log_buf's pointer to the end of __log_buf), and each symbol's offset in
it.

read: the records of the 4.9 kernel's log buffer (struct printk_log: u64
ts_nsec, u16 len, text_len, dict_len, u8 facility, flags and level; 4-byte
aligned on arm64) from log_first_idx to log_next_idx, or every record that
looks whole when the indexes don't; with the share of the buffer that still
holds one of U-Boot's test patterns, which a kernel never wrote.

lanes: for zy-ram-2.bin and zy-ram-3.bin, the dumps of the two reset tests,
what each byte of a word (the DRAM's byte lanes, 0 to 3) kept of the pattern
in each quarter of the range (boot-marks.py --ramlog): the share of bytes
kept whole, and of bits that went from 1 to 0 and from 0 to 1.
"""
import re
import struct
import sys

SYMS = ("_text", "log_buf", "log_buf_len", "log_first_idx", "log_next_idx",
        "log_first_seq", "log_next_seq", "__log_buf")
# boot-marks.py's patterns, a quarter of the range each
PATTERNS = (0x00000000, 0xFFFFFFFF, 0x5A17C0DE, 0xA5E83F21)


def cmd_map(system_map, config, kernel_addr):
    addr = {}
    for line in open(system_map):
        v, _, name = line.split()
        if name in SYMS:
            addr[name] = int(v, 16)
    missing = [s for s in SYMS if s not in addr]
    if missing:
        sys.exit(f"ramlog.py: no {missing} in {system_map}")
    cfg = open(config).read()
    if "# CONFIG_RANDOMIZE_BASE is not set" not in cfg and "CONFIG_RANDOMIZE_BASE" in cfg:
        sys.exit("ramlog.py: the kernel moves itself (CONFIG_RANDOMIZE_BASE)")
    shift = int(re.search(r"^CONFIG_LOG_BUF_SHIFT=(\d+)$", cfg, re.M).group(1))
    phys = {n: kernel_addr + a - addr["_text"] for n, a in addr.items()}
    lo = min(phys[n] for n in SYMS[1:]) & ~0xFFF
    hi = (phys["__log_buf"] + (1 << shift) + 0xFFF) & ~0xFFF
    print(f"base=0x{lo:x}")
    print(f"size=0x{hi - lo:x}")
    print(f"log_buf_len_bytes=0x{1 << shift:x}")
    for n in SYMS[1:]:
        print(f"{n}=0x{phys[n] - lo:x}")


def records(buf, first, nxt):
    """(ts, level, text) from first to nxt, wrapping at a zero length"""
    i, out, seen = first, [], 0
    while seen < len(buf) and len(out) < 100000:
        if i == nxt and out:
            break
        if i + 16 > len(buf):
            i = 0
            continue
        ts, ln, tl, dl, fac, fl = struct.unpack_from("<QHHHBB", buf, i)
        if ln == 0:
            if i == 0:
                break
            i = 0
            continue
        if ln < 16 + tl + dl or i + ln > len(buf):
            return None
        out.append((ts, fl >> 5, buf[i + 16:i + 16 + tl]))
        i += ln
        seen += ln
        if i == nxt:
            break
    return out


def scan(buf):
    """Every record that looks whole, wherever the indexes say nothing"""
    out, i = [], 0
    while i + 16 <= len(buf):
        ts, ln, tl, dl, fac, fl = struct.unpack_from("<QHHHBB", buf, i)
        ok = (ln and ln % 4 == 0 and 16 + tl + dl <= ln <= 16 + tl + dl + 7
              and i + ln <= len(buf) and ts < 10**15)
        text = buf[i + 16:i + 16 + tl] if ok else b""
        if ok and tl and all(32 <= c < 127 or c in (9,) for c in text):
            out.append((ts, fl >> 5, text))
            i += ln
        else:
            i += 4
    return out


def cmd_read(map_file, dump):
    m = dict(line.strip().split("=", 1) for line in open(map_file) if "=" in line)
    data = open(dump, "rb").read()
    off = {k: int(v, 16) for k, v in m.items()}
    start, length = off["__log_buf"], off["log_buf_len_bytes"]
    buf = data[start:start + length]
    first = struct.unpack_from("<I", data, off["log_first_idx"])[0]
    nxt = struct.unpack_from("<I", data, off["log_next_idx"])[0]
    seq = struct.unpack_from("<QQ", data, off["log_first_seq"])
    nseq = struct.unpack_from("<Q", data, off["log_next_seq"])[0]
    pats = {struct.pack("<I", p) for p in PATTERNS[1:]}
    pat = sum(1 for i in range(0, len(buf) - 3, 4) if buf[i:i + 4] in pats)
    zero = sum(1 for i in range(0, len(buf) - 3, 4) if buf[i:i + 4] == b"\0\0\0\0")
    print(f"# {dump}: log_first_idx 0x{first:x}, log_next_idx 0x{nxt:x}, "
          f"first seq {seq[0]}, next seq {nseq}")
    print(f"# the buffer's words: {100 * pat * 4 // max(len(buf), 1)}% U-Boot's test "
          f"patterns, {100 * zero * 4 // max(len(buf), 1)}% zero")
    recs = records(buf, first, nxt) if first < len(buf) and nxt < len(buf) else None
    if not recs:
        print("# the indexes lead nowhere whole: every record that looks whole instead")
        recs = scan(buf)
    for ts, level, text in recs:
        print(f"<{level}>[{ts // 10**9:5d}.{ts % 10**9 // 1000:06d}] "
              + text.decode("utf-8", "replace"))


def cmd_lanes(dump):
    data = open(dump, "rb").read()
    quarter = len(data) // len(PATTERNS)
    print(f"# {dump}: per quarter and byte lane, bytes kept whole, bits 1->0, bits 0->1")
    for q, p in enumerate(PATTERNS):
        part = data[q * quarter:(q + 1) * quarter]
        want = struct.pack("<I", p)
        row = []
        for lane in range(4):
            got = part[lane::4]
            w = want[lane]
            same = sum(1 for b in got if b == w)
            fell = sum(bin(w & ~b & 0xFF).count("1") for b in got)
            rose = sum(bin(b & ~w & 0xFF).count("1") for b in got)
            ones = bin(w).count("1") * len(got) or 1
            zeros = (8 - bin(w).count("1")) * len(got) or 1
            row.append(f"lane {lane}: {100 * same / len(got):5.1f}% "
                       f"{100 * fell / ones:5.1f}% {100 * rose / zeros:5.1f}%")
        print(f"0x{p:08x}  " + "  ".join(row))


def main():
    if sys.argv[1:2] == ["map"] and len(sys.argv) == 5:
        cmd_map(sys.argv[2], sys.argv[3], int(sys.argv[4], 16))
    elif sys.argv[1:2] == ["read"] and len(sys.argv) == 4:
        cmd_read(sys.argv[2], sys.argv[3])
    elif sys.argv[1:2] == ["lanes"] and len(sys.argv) == 3:
        cmd_lanes(sys.argv[2])
    else:
        sys.exit(__doc__)


main()
