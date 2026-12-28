"""
Marble Madness (set marble, rev 6, System 1 BIOS TTL rev 2): makes src/marble.s
from the MAME program ROMs.

IRA-like source (same conventions as gauntlet.s / marble_madness_2.s):
every value that is an address is written with a label (lb_xxxxx: ROM,
EXT_xxxxxx: hardware/RAM), every other value is written as a number.
generate_patches.py builds the relocation tables from the labels ONLY, so
this file is the reference: to add/remove a relocation, edit the .s (and
don't run this script again once it's been edited by hand).

Program layout (ghw.py): BIOS 0-7FFF, cartridge 10000-2FFFF (code + data),
slapstic 80000-87FFF (4 data banks of 8K, linear here).
Holes: 8000-FFFF, 30000-7FFFF.

How an address is recognized (no value based heuristic):
- code: recursive trace from the vectors & the cartridge jump table,
  completed with the instructions executed in arcsim (exec.txt) and the
  targets of the indirect jumps seen in arcsim (ind.txt), plus switch tables
- absolute long operands: addresses, always
- immediates: MOVEA.L #x, LEA x.L, PEA x.L and every immediate in the
  hardware/RAM range are addresses. Other immediates in the ROM range
  (MOVE.L #x...) are numbers, except IMM_ADDRESSES (reviewed by hand)
- data: DATA_POINTERS (reviewed by hand). The long reads logged by arcsim
  (-ptrlog) are only candidates: see data_pointer_candidates.txt

needs tools/harness/dislib.so (Musashi disassembler): make -C harness dislib.so
usage: disassemble.py [exec.txt [ind.txt [ptr.txt]]], default: the files of
tools/trace (logged by arcsim, 12 random games merged)
"""
from disassembly_comments import COMMENTS
import ctypes, os, re, sys
this_dir = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, this_dir)
import ghw

rom = ghw.load_program()
L = ctypes.CDLL(os.path.join(this_dir, "harness", "dislib.so"))
L.dl_load(rom, len(rom))
_b = ctypes.create_string_buffer(256)
def w(a): return rom[a] << 8 | rom[a + 1]
def l(a): return w(a) << 16 | w(a + 2)
def dis(a):
    n = L.dl_dis(a, _b)
    return n, _b.value.decode()

def incode(a): return 0x100 <= a < 0x8000 or 0x10000 <= a < 0x30000      # code can be there
def inrom(a): return 0x100 <= a < 0x8000 or 0x10000 <= a < 0x30000 or 0x80000 <= a < 0x88000
HW_RANGES = [(0x400000, 0x402000),     # program RAM (stack 0x401F00)
                     (0xA00000, 0xA04000),     # playfield, motion objects, alphanumerics
             (0xB00000, 0xB00800),     # palette
             (0x800000, 0x800002), (0x820000, 0x820002), (0x840000, 0x840002), (0x860000, 0x860002),
             (0x880000, 0x880002), (0x8A0000, 0x8A0002), (0x8C0000, 0x8C0002),
             (0xF00000, 0xF00400),     # EEPROM
             (0xF20000, 0xF20008), (0xF40000, 0xF40020), (0xF60000, 0xF60004),
             (0xF80000, 0xF80002), (0xFC0000, 0xFC0002), (0xFE0000, 0xFE0002)]
def is_hw(v): return any(s <= v <= e for s, e in HW_RANGES)       # end accepted ("end" pointers)

# data in the middle of the code (tables read by PC relative / LEA)
DATA_IN_CODE = []
def in_data(v): return any(s <= v < e for s, e in DATA_IN_CODE)

# MOVE.L #x / ADDI.L #x with a ROM address (reviewed one by one)
IMM_ADDRESSES = set()
# MOVEA.L/LEA/PEA with a value that is NOT an address
IMM_NUMBERS = {
    0x126A6,    # CMPI.L #$00800000,D0: difference of 2 heights (16.16 fixed point: 128.0)
    0x2A91A,    # MOVE.L #$00F00000,$C(A2): coordinate (16.16 fixed point: 240.0), not the EEPROM
}
# pointers in data: (address, number of consecutive longs), reviewed by hand.
# Mostly pointers to RAM/hardware: the ones to the ROM are in data_pointers.py.
# Every run of longs of the data areas with a RAM/hardware value was looked
# at: 4 tables, read by code that dereferences the values:
# - 0x1EFF6: pointers to the object structures (90), 0x24AC6: 4 more
# - 0x20534: palette addresses of the 195 entries of a palette set
#   (lb_26b2a), followed by the ones of the animations (0x20840, lb_26b88)
# - 0x24694: palette addresses (192)
# the isolated values left are pairs of words of the maps (0x2BEE0-0x2FE9C,
# slapstic banks) or immediates
# BIOS: same as Road Blasters (table 0x1D8, menu pointers 0x7932, text
# records with a string in RAM)
DATA_POINTERS = [(0x001D8, 7), (0x00C0A, 48),   # 0xC0A: records of the ROM/RAM test messages
                  (0x07932, 8),
                 (0x1EFF6, 90), (0x24AC6, 4),      # objects (marbles, enemies...) in the program RAM
                 (0x20534, 262), (0x24694, 192)] + \
    [(a, 1) for a in (0x061A8, 0x061D8, 0x061FC, 0x0637C, 0x06388, 0x06496, 0x06682, 0x0668E, 0x0669A, 0x066C4,
                      0x066EE, 0x074CC, 0x074F4, 0x07514, 0x07558, 0x07598)]

###########################################################################
# code trace
###########################################################################
BCC = r"(b(hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le|ra|sr)|db\w+|jsr|jmp)(\.\w)?$"
def trace(seeds):
    code, switches = {}, {}
    todo = [(a, 0) for a in seeds]
    while todo:
        a, parent = todo.pop()
        while incode(a) and a not in code and not a & 1 and not in_data(a):
            if not L.dl_valid(a):
                raise Exception("illegal instruction at %05x (from %05x)" % (a, parent))
            n, t = dis(a)
            code[a] = (n, t)
            mn = t.split()[0]
            if re.match(BCC, mn):
                m = re.search(r"\$([0-9a-f]+)(\.[lw])?$", t)
                if m and "(" not in t:
                    todo.append((int(m.group(1), 16), a))
            if t.startswith("jmp     ($2,PC"):
                base = p = a + 4
                end, tab = 0x30000, []
                while p < end:
                    o = w(p)
                    tg = base + (o - 0x10000 if o & 0x8000 else o)
                    if tg & 1 or not incode(tg) or tg <= a:
                        break
                    end = min(end, tg)
                    tab.append(tg)
                    p += 2
                switches[a] = (base, tab)
                todo += [(x, a) for x in tab]
            # BIOS hardware tests (no RAM => no stack): the return address is in
            # a register: LEA lb_x.L,An / BRA routine, which ends with JMP (An)
            m = re.match(r"lea\s+\$([0-9a-f]+)\.l, A[4-6]", t)
            if m and dis(a + n)[1].split()[0].split(".")[0] in ("bra", "jmp"):
                todo.append((int(m.group(1), 16), a))
            if mn in ("jmp", "bra", "rts", "rte", "rtr", "stop"):
                break
            a += n
    return code, switches

seeds = {l(4 * i) for i in range(1, 64)}
for a in range(0x10000, 0x10060, 2):          # cartridge entry table (JMP xxxxxx.L)
    if w(a) == 0x4EF9:
        seeds.add(a)
for a in range(0x100, 0x8000, 2):             # BIOS jump table
    if w(a) == 0x4EF9 and a < 0x300:
        seeds.add(a)
args = sys.argv[1:] or [os.path.join(this_dir, "trace", n) for n in ("exec.txt", "ind.txt", "ptr.txt")]
if args:
    seeds |= {int(x.split()[0], 16) for x in open(args[0])}
if len(args) > 1:
    seeds |= {int(x.split()[1], 16) for x in open(args[1])}
# routines that nothing calls, found by reading the data left between routines
seeds |= {0x00BF2, 0x01E3E, 0x1286E, 0x28E00, 0x28FDE, 0x2FF10, 0x2FF5E, 0x2FF7C, 0x2FF9A}
code, switches = trace({s for s in seeds if incode(s)})

###########################################################################
# data pointers
###########################################################################
iscode = bytearray(ghw.PROGRAM_SIZE)
for a, (n, t) in code.items():
    iscode[a:a + n] = b"\1" * n
for a, (base, tab) in switches.items():
    iscode[base:base + 2 * len(tab)] = b"\2" * (2 * len(tab))
pointers = {}
def add_pointer(a):
    v = l(a)
    if iscode[a] or iscode[a + 2]:
        raise Exception("data pointer %05x is in code" % a)
    if not (is_hw(v) or inrom(v)):
        raise Exception("data pointer %05x: %x is not an address" % (a, v))
    pointers[a] = v
for a, n in DATA_POINTERS:
    for i in range(n):
        add_pointer(a + 4 * i)
for a in pointers:
    if a + 2 in pointers:
        raise Exception("overlapping pointers at %05x" % a)

# candidates (runtime long reads, outside the code): to review, NOT used
if len(args) > 2:
    with open(os.path.join(this_dir, "data_pointer_candidates.txt"), "w") as f:
        f.write("# long reads of address-like values outside the code (arcsim -ptrlog): address value pc\n")
        f.write("# NOT relocated: review them (structure by structure) and add them to DATA_POINTERS\n")
        n = 0
        for x in open(args[2]):
            a, v, pc = (int(y, 16) for y in x.split())
            if a & 1 or iscode[a] or iscode[a + 2] or a in pointers:
                continue
            f.write("%05x %06x %05x%s\n" % (a, v, pc, "  RAM/HW" if is_hw(v) else ""))
            n += 1
    print("%d data pointer candidates" % n)

###########################################################################
# output
###########################################################################
labels, ext = set(), {}
def name(v):
    if is_hw(v):
        n = "EXT_%06x" % v
        ext[n] = v
        return n
    labels.add(v)
    return "lb_%05x" % v

review = []
out = {}        # address -> (size, text)
for a, (n, t) in sorted(code.items()):
    mn, _, ops = t.partition(" ")
    ops = ops.strip().split(";")[0].strip()
    imm_addr = mn in ("movea.l",) or a in IMM_ADDRESSES
    def abs_l(m):
        v = int(m.group(1), 16)
        if a not in IMM_NUMBERS and (is_hw(v) or inrom(v)):
            return name(v)
        return "$%x.L" % v
    def imm(m):
        v = int(m.group(1), 16)
        if a not in IMM_NUMBERS and mn.endswith(".l") and (is_hw(v) or (imm_addr and inrom(v))):
            return "#" + name(v)
        if mn.endswith(".l") and inrom(v) and v >= 0x400:
            review.append("%05x\t%s" % (a, t))
        return "#$%x" % v
    ops = re.sub(r"(?<![#-])\$([0-9a-f]+)\.l", abs_l, ops)
    ops = re.sub(r"#\$([0-9a-f]+)", imm, ops)
    if re.match(BCC, mn) and "(" not in ops:
        ops = re.sub(r"\$([0-9a-f]+)$", lambda m: name(int(m.group(1), 16)), ops)
    ops = re.sub(r"\(-\$([0-9a-f]+),", r"-$\1(", ops)
    ops = re.sub(r"\(\$([0-9a-f]+),", r"$\1(", ops)
    ops = ops.replace(", ", ",")
    out[a] = (n, "%s\t%s" % (mn.upper(), re.sub(r"\b([dap])(\d|c)\b", lambda m: m.group(0).upper(), ops)) if ops else mn.upper())
for a, v in pointers.items():
    out[a] = (4, "DC.L\t%s" % name(v))
for a, (base, tab) in switches.items():
    for i, tg in enumerate(tab):
        labels.add(tg)
        out[base + 2 * i] = (2, "DC.W\tlb_%05x-lb_%05x" % (tg, base))
    labels.add(base)

def printable(b): return 0x20 <= b < 0x7F and b not in (0x22, 0x27, 0x3B)   # no ; (comment char for the parser)
lines = []
inner = set()
def data(s, e):
    a = s
    while a < e:
        cut = next((x for x in range(a + 1, e) if x in labels), e)
        if a in labels:
            lines.append("lb_%05x:" % a)
        while a < cut:
            p = a
            while p < cut and printable(rom[p]):
                p += 1
            if p - a >= 4:
                lines.append('\tDC.B\t"%s"\t\t;%05x' % (rom[a:p].decode(), a))
                a = p
                continue
            q = a + 1
            run = min(cut, a + 16)
            while q < run and not all(printable(b) for b in rom[q:q + 4]):
                q += 1
            chunk = rom[a:q]
            if a & 1 or len(chunk) & 1:
                if not a & 1 and len(chunk) > 1:
                    chunk = chunk[:-1]
                    lines.append("\tDC.W\t%s\t\t;%05x" % (",".join("$%04x" % (chunk[i] << 8 | chunk[i + 1]) for i in range(0, len(chunk), 2)), a))
                else:
                    chunk = chunk[:1]
                    lines.append("\tDC.B\t$%02x\t\t;%05x" % (chunk[0], a))
            else:
                lines.append("\tDC.W\t%s\t\t;%05x" % (",".join("$%04x" % (chunk[i] << 8 | chunk[i + 1]) for i in range(0, len(chunk), 2)), a))
            a += len(chunk)

def section(s, e):
    a = s
    lines.append("\n\tORG\t$%05x\n" % s)
    while a < e:
        if a in COMMENTS:
            lines.append("; " + COMMENTS[a])
        if a in out:
            n, t = out[a]
            if a in labels:
                lines.append("lb_%05x:" % a)
            lines.append("\t%s\t\t;%05x: %s" % (t, a, rom[a:a + n].hex()))
            for x in range(a + 1, a + n):
                if x in labels:
                    inner.add(x)
            a += n
        else:
            b = a
            while b < e and b not in out:
                b += 1
            data(a, b)
            a = b
section(0x00000, 0x08000)
section(0x10000, 0x30000)
section(0x80000, 0x88000)
hdr = ["; Marble Madness (Atari Games 1984, rev 6) + Atari System 1 BIOS (TTL rev 2)",
       "; BIOS 136032.205/206, cartridge 136033-623..628, 229, 630 (10000-2FFFF),",
       "; 107/108 (slapstic 137412-103: 4 banks of 8K at 80000,82000,84000,86000, linear here)",
       "; made by tools/disassemble.py, addresses = labels, see generate_patches.py", ""]
hdr += ["%s\tEQU\t$%x" % (n, v) for n, v in sorted(ext.items())] + ["lb_%05x\tEQU\t$%05x" % (v, v) for v in sorted(inner)]
src = os.path.join(this_dir, os.pardir, "src", "marble.s")
open(src, "w").write("\n".join(hdr + lines) + "\n")
with open(os.path.join(this_dir, "immediates_review.txt"), "w") as f:
    f.write("# sized .L immediates in the ROM range written as numbers (not relocated): review\n")
    f.write("\n".join(sorted(set(review))) + "\n")
print("%d instructions (%d bytes), %d switches, %d data pointers, %d labels, %d hardware/RAM symbols, %d immediates to review" % (
    len(code), sum(n for n, t in code.values()), len(switches), len(pointers), len(labels), len(ext), len(set(review))))
