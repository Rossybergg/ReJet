"""Map our PAL disc's addresses to another disc's (the US one first), from the two XBEs alone.

Our own analysis of discs the user owns (CLAUDE.md: no outside symbols). Each PAL function in config/functions.csv is
found in the other XBE by its code bytes, with everything that holds an address (absolute operands inside the image,
call/jump targets) masked out. A function found once is a match; several candidates are settled by the shift of the
matched functions around it. Then matched functions are disassembled side by side: where the PAL code uses an
absolute address (data, a jump table, a function pointer), the other code at the same place uses its counterpart,
which maps data addresses by vote.

Usage:
    python tools/discmap.py <pal.xbe> <other.xbe> <out.csv> [--report]

out.csv: kind,pal,other,votes (kind = func or data). --report also says how many of the addresses the loader uses
(loader/core/xdk_addrs.gen.h and the hex literals in loader/core) map, and lists the ones that don't.
"""
import bisect
import collections
import csv
import os
import re
import struct
import sys

from capstone import CS_ARCH_X86, CS_MODE_32, Cs
from capstone.x86 import X86_OP_IMM, X86_OP_MEM

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PREFIX = 24  # masked bytes searched for (then the whole function is compared)
LOOSE = 12  # second pass: masked bytes that must agree at a function's start
NEAR = 0x100  # second pass: how far from the neighbours' shift it may be


class Xbe:
    def __init__(self, path):
        self.data = open(path, "rb").read()
        d = self.data
        self.base = struct.unpack_from("<I", d, 0x104)[0]
        self.size = struct.unpack_from("<I", d, 0x10C)[0]
        n, at = struct.unpack_from("<II", d, 0x11C)
        self.sections = []
        for i in range(n):
            _, va, vs, ra, rs, nm = struct.unpack_from("<IIIIII", d, at - self.base + i * 56)
            name = d[nm - self.base:d.index(b"\0", nm - self.base)].decode()
            self.sections.append((name, va, vs, ra, rs))

    def section(self, name):
        for s in self.sections:
            if s[0] == name:
                return s
        return None

    def read(self, va, n):
        for _, sva, vs, ra, rs in self.sections:
            if sva <= va < sva + min(vs, rs):
                o = ra + va - sva
                return self.data[o:o + min(n, sva + rs - va)]
        return b""

    def in_image(self, v):
        return self.base <= v < self.base + self.size


def masked(xbe, va, size, md):
    """The function's bytes with address-holding operands as None, and its (offset, pal value) address operands."""
    code = xbe.read(va, size)
    out = list(code)
    refs = []
    for ins in md.disasm(code, va):
        o = ins.address - va
        if ins.mnemonic in ("call", "jmp") or ins.mnemonic.startswith("j") or ins.mnemonic.startswith("loop"):
            if ins.size >= 5 or ins.mnemonic.startswith("j"):
                # relative targets: mask the displacement (its last 4 or 1 bytes)
                k = 4 if ins.size >= 5 else 1
                for i in range(ins.size - k, ins.size):
                    out[o + i] = None
        for op in ins.operands:
            v = None
            if op.type == X86_OP_IMM:
                v = op.imm & 0xFFFFFFFF
                off = ins.imm_offset
                width = ins.imm_size
            elif op.type == X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0:
                v = op.mem.disp & 0xFFFFFFFF
                off = ins.disp_offset
                width = ins.disp_size
            if v is not None and width == 4 and xbe.in_image(v):
                for i in range(off, off + 4):
                    out[o + i] = None
                refs.append((o, off, v))
        if o + ins.size >= len(code):
            break
    return out, refs


def pattern(mask):
    return b"".join(b"." if b is None else re.escape(bytes([b])) for b in mask)


def same(mask, other):
    return len(other) >= len(mask) and all(b is None or b == other[i] for i, b in enumerate(mask))


def main(argv):
    if len(argv) < 4:
        print(__doc__)
        return 2
    pal, oth = Xbe(argv[1]), Xbe(argv[2])
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True
    funcs = []
    with open(os.path.join(ROOT, "config", "functions.csv")) as f:
        for r in csv.DictReader(f):
            if r["section"] in ("D3D", "DSOUND", "XPP", "XGRPH", "MMATRIX", "DOLBY", ".text"):
                funcs.append((int(r["address"], 16), int(r["size"]), r["section"]))
    # Library sections are the same libraries: their shift is the section's (checked below like any other)
    blobs = {s[0]: (s[1], oth.read(s[1], s[2])) for s in oth.sections}
    found = {}  # pal -> list of candidates
    masks = {}
    for va, size, sec in funcs:
        if size < 8:
            continue  # too short to tell apart: left to the second pass
        mask, refs = masked(pal, va, size, md)
        masks[va] = (mask, refs)
        start, blob = blobs.get(sec, (None, None))
        if blob is None:
            continue
        pat = re.compile(pattern(mask[:PREFIX]), re.S)
        cands = []
        for m in pat.finditer(blob):
            if same(mask, blob[m.start():m.start() + len(mask)]):
                cands.append(start + m.start())
            if len(cands) > 16:
                break
        found[va] = cands
    # Unique matches first, then settle the others by the nearest unique match's shift
    uniq = sorted((va, c[0]) for va, c in found.items() if len(c) == 1)
    keys = [u[0] for u in uniq]
    fmap = dict(uniq)
    for va, c in found.items():
        if len(c) > 1 and keys:
            i = bisect.bisect_left(keys, va)
            near = [uniq[j] for j in (i - 1, i) if 0 <= j < len(uniq)]
            shift = min(near, key=lambda u: abs(u[0] - va))
            want = va + shift[1] - shift[0]
            best = min(c, key=lambda x: abs(x - want))
            if abs(best - want) < 0x400:
                fmap[va] = best
    # Second pass, for functions that changed between the discs (or are too short to be told apart): where the
    # nearest matched function's shift predicts, the start must agree (the masked bytes up to LOOSE) within NEAR.
    # These are only trusted up to the first byte that differs (loose[pal] = that offset).
    loose = {}
    uniq = sorted(fmap.items())
    keys = [u[0] for u in uniq]
    for va, size, sec in funcs:
        if va in fmap or sec not in blobs:
            continue
        if va not in masks:
            masks[va] = masked(pal, va, size, md)
        mask = masks[va][0]
        i = bisect.bisect_left(keys, va)
        near = [uniq[j] for j in (i - 1, i) if 0 <= j < len(uniq)]
        if not near:
            continue
        shift = min(near, key=lambda u: abs(u[0] - va))
        want = va + shift[1] - shift[0]
        start, blob = blobs[sec]
        best = None
        for d in sorted(range(-NEAR, NEAR + 1), key=abs):
            o = want + d - start
            if 0 <= o and same(mask[:LOOSE], blob[o:o + LOOSE]):
                best = want + d
                break
        if best is None:
            continue
        o = best - start
        agree = 0
        while agree < len(mask) and o + agree < len(blob) and (mask[agree] is None or mask[agree] == blob[o + agree]):
            agree += 1
        fmap[va] = best
        loose[va] = agree
    # Data (and code pointers) through the operands of matched functions
    votes = collections.defaultdict(collections.Counter)
    for va, ova in fmap.items():
        mask, refs = masks[va]
        size = len(mask)
        ocode = oth.read(ova, size)
        for o, off, v in refs:
            if o + off + 4 <= min(len(ocode), loose.get(va, size)):
                votes[v][struct.unpack_from("<I", ocode, o + off)[0]] += 1
    dmap = {}
    for v, c in votes.items():
        w, n = c.most_common(1)[0]
        dmap[v] = (w, n, sum(c.values()))
    with open(argv[3], "w", newline="") as f:
        wr = csv.writer(f)
        wr.writerow(["kind", "pal", "other", "votes"])
        for va in sorted(fmap):
            wr.writerow(["func", "0x%08X" % va, "0x%08X" % fmap[va], "loose:%d" % loose[va] if va in loose else ""])
        for v in sorted(dmap):
            w, n, t = dmap[v]
            wr.writerow(["data", "0x%08X" % v, "0x%08X" % w, "%d/%d" % (n, t)])
    print("functions: %d of %d matched (%d loosely)" % (len(fmap), len(funcs), len(loose)))
    print("addresses through code: %d (%d with every vote agreeing)" %
          (len(dmap), sum(1 for w, n, t in dmap.values() if n == t)))
    if "--report" in argv:
        report(pal, fmap, dmap, funcs, loose)
    return 0


def bracketed(dmap, v):
    """An address no code names directly (a field or table entry): its shift, if the nearest agreed addresses below
    and above it, within 0x1000, share one shift."""
    sure = sorted(k for k, (w, n, t) in dmap.items() if n == t)
    i = bisect.bisect_right(sure, v)
    if 0 < i < len(sure) and v - sure[i - 1] < 0x1000 and sure[i] - v < 0x1000:
        lo, hi = sure[i - 1], sure[i]
        if dmap[lo][0] - lo == dmap[hi][0] - hi:
            return v + dmap[lo][0] - lo
    return None


def report(pal, fmap, dmap, funcs, loose):
    """How many of the addresses the loader uses map: inside a matched function (same offset), or a mapped address."""
    used = set()
    for line in open(os.path.join(ROOT, "loader", "core", "xdk_addrs.gen.h")):
        m = re.search(r"0x([0-9A-Fa-f]{8})u", line)
        if m:
            used.add(int(m.group(1), 16))
    for dirpath, _, files in os.walk(os.path.join(ROOT, "loader", "core")):
        for fn in files:
            if fn.endswith((".c", ".h")) and ".gen." not in fn:
                for m in re.finditer(r"\b0x([0-9A-Fa-f]{5,8})u?\b", open(os.path.join(dirpath, fn), errors="replace").read()):
                    v = int(m.group(1), 16)
                    if 0x11000 <= v < pal.base + pal.size:
                        used.add(v)
    starts = sorted((va, s) for va, s, _ in funcs)
    keys = [s[0] for s in starts]
    ok, miss = 0, []
    for v in sorted(used):
        if v in dmap and dmap[v][1] == dmap[v][2]:
            ok += 1
            continue
        i = bisect.bisect_right(keys, v) - 1
        f = starts[i][0] if i >= 0 else None
        if f is not None and f <= v < f + starts[i][1] and f in fmap and v - f < loose.get(f, starts[i][1]):
            ok += 1
            continue
        if bracketed(dmap, v) is not None:
            ok += 1
            continue
        miss.append(v)
    print("loader addresses: %d of %d map" % (ok, len(used)))
    for v in miss:
        print("  unmapped 0x%08X" % v)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
