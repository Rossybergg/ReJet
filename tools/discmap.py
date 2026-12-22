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
    """The function's bytes with address-holding operands as None, and its address operands: (offset of the
    instruction, of the operand, the PAL address, the instruction's size if the operand is relative, else 0)."""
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
        branch = ins.bytes[0] in (0xE8, 0xE9) and ins.size == 5  # call/jmp rel32: the operand is relative
        for op in ins.operands:
            v = None
            if branch:
                if op.type == X86_OP_IMM and xbe.in_image(op.imm & 0xFFFFFFFF):
                    refs.append((o, 1, op.imm & 0xFFFFFFFF, 5))
                continue
            if op.type == X86_OP_IMM:
                v = op.imm & 0xFFFFFFFF
                off = ins.imm_offset
                width = ins.imm_size
            elif op.type == X86_OP_MEM and op.mem.base == 0:  # [addr] or [addr + reg*n] (a table)
                v = op.mem.disp & 0xFFFFFFFF
                off = ins.disp_offset
                width = ins.disp_size
            if v is not None and width == 4 and xbe.in_image(v):
                for i in range(off, off + 4):
                    out[o + i] = None
                refs.append((o, off, v, 0))
        if o + ins.size >= len(code):
            break
    return out, refs


def pattern(mask):
    return b"".join(b"." if b is None else re.escape(bytes([b])) for b in mask)


def same(mask, other):
    return len(other) >= len(mask) and all(b is None or b == other[i] for i, b in enumerate(mask))


class Map:
    """The mapping from one PAL XBE to another: functions (fmap, loose), data (dmap) and translate()."""

    def __init__(self, pal, oth, funcs, fmap, loose, dmap):
        self.pal, self.oth, self.fmap, self.loose, self.dmap = pal, oth, fmap, loose, dmap
        self.starts = sorted((va, s) for va, s, _ in funcs)
        self.keys = [s[0] for s in self.starts]

    def translate(self, v):
        """(address on the other disc, how) or (None, why not)."""
        if v in self.dmap and agreed(*self.dmap[v][1:]):
            return self.dmap[v][0], "named by code"
        i = bisect.bisect_right(self.keys, v) - 1
        if i >= 0:
            f, size = self.starts[i]
            if f <= v < f + size and f in self.fmap:
                if v - f < self.loose.get(f, size):
                    return self.fmap[f] + v - f, "in a matched function"
                return None, "in a function that changed before this point"
            if v == f + size and f in self.fmap and f not in self.loose:
                return self.fmap[f] + size, "the end of a matched function"
        b = bracketed(self.dmap, v)
        if b is not None:
            return b, "between data that moved together"
        # code outside the listed functions (an instruction in a library): the nearest matched function's shift,
        # if the 8 bytes there are the same on both discs and nowhere else near
        j = bisect.bisect_right(self.keys, v)
        near = [self.starts[k][0] for k in (j - 1, j) if 0 <= k < len(self.starts) and self.starts[k][0] in self.fmap]
        code = self.pal.read(v, 8)
        if near and len(code) == 8 and any(s[0] in (".text", "D3D", "DSOUND", "XPP", "XGRPH", "MMATRIX", "DOLBY") and
                                           s[1] <= v < s[1] + s[2] for s in self.pal.sections):
            f = min(near, key=lambda f: abs(f - v))
            here = v + self.fmap[f] - f
            if self.oth.read(here, 8) == code:
                return here, "code near a matched function"
        return None, "not found"


def build(pal_path, other_path):
    pal, oth = Xbe(pal_path), Xbe(other_path)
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
        for o, off, v, rel in refs:
            if o + off + 4 <= min(len(ocode), loose.get(va, size)):
                w = struct.unpack_from("<I", ocode, o + off)[0]
                if rel:
                    w = (ova + o + rel + w) & 0xFFFFFFFF
                votes[v][w] += 1
    dmap = {}
    for v, c in votes.items():
        w, n = c.most_common(1)[0]
        dmap[v] = (w, n, sum(c.values()))
    return Map(pal, oth, funcs, fmap, loose, dmap)


def main(argv):
    if len(argv) < 4:
        print(__doc__)
        return 2
    m = build(argv[1], argv[2])
    pal, fmap, loose, dmap = m.pal, m.fmap, m.loose, m.dmap
    with open(argv[3], "w", newline="") as f:
        wr = csv.writer(f)
        wr.writerow(["kind", "pal", "other", "votes"])
        for va in sorted(fmap):
            wr.writerow(["func", "0x%08X" % va, "0x%08X" % fmap[va], "loose:%d" % loose[va] if va in loose else ""])
        for v in sorted(dmap):
            w, n, t = dmap[v]
            wr.writerow(["data", "0x%08X" % v, "0x%08X" % w, "%d/%d" % (n, t)])
    print("functions: %d of %d matched (%d loosely)" % (len(fmap), len(m.starts), len(loose)))
    print("addresses through code: %d (%d with every vote agreeing)" %
          (len(dmap), sum(1 for w, n, t in dmap.values() if n == t)))
    if "--report" in argv:
        report(m)
    return 0


def agreed(n, total):
    """Votes for one address: all of them, or 95% of ten or more (a stray vote from a function that changed)."""
    return n == total or (n >= 10 and n * 20 >= total * 19)


def bracketed(dmap, v):
    """An address no code names directly (a field or table entry): its shift, if the nearest agreed addresses below
    and above it, within 0x1000, share one shift."""
    sure = sorted(k for k, (w, n, t) in dmap.items() if agreed(n, t))
    i = bisect.bisect_right(sure, v)
    if 0 < i < len(sure) and v - sure[i - 1] < 0x1000 and sure[i] - v < 0x1000:
        lo, hi = sure[i - 1], sure[i]
        if dmap[lo][0] - lo == dmap[hi][0] - hi:
            return v + dmap[lo][0] - lo
    return None


def report(m):
    """How many of the addresses the loader uses map (tools/loader/gen_disc_maps.py's list)."""
    sys.path.insert(0, os.path.join(ROOT, "tools", "loader"))
    from gen_disc_maps import used_addresses
    used = used_addresses()
    miss = [(v, m.translate(v)[1]) for v in sorted(used) if m.translate(v)[0] is None]
    print("loader addresses: %d of %d map" % (len(used) - len(miss), len(used)))
    for v, why in miss:
        print("  unmapped 0x%08X: %s" % (v, why))


if __name__ == "__main__":
    sys.exit(main(sys.argv))
