"""Marble Madness arcade hardware helpers: program ROM (MAME set marble, rev 6 + System 1 BIOS)"""
import os
this_dir = os.path.dirname(os.path.abspath(__file__))
ROMDIR = os.environ.get("MARBLE_ROMDIR", os.path.join(this_dir, os.pardir, "assets", "roms"))

# file high, file low, address
PROGRAM_ROMS = [("136032.205.l13", "136032.206.l12", 0x00000),     # BIOS, TTL motherboard rev 2 (set atarisy1)
                ("136033.623", "136033.624", 0x10000),
                ("136033.625", "136033.626", 0x18000),
                ("136033.627", "136033.628", 0x20000),
                ("136033.229", "136033.630", 0x28000),
                ("136033.107", "136033.108", 0x80000)]     # slapstic: 4 banks of 8K, linear
PROGRAM_SIZE = 0x88000

def load(name):
    with open(os.path.join(ROMDIR, name), "rb") as f:
        return f.read()

def load_program():
    rom = bytearray(b"\xff" * PROGRAM_SIZE)
    for hi, lo, addr in PROGRAM_ROMS:
        h, l = load(hi), load(lo)
        rom[addr:addr + 2 * len(h):2] = h
        rom[addr + 1:addr + 1 + 2 * len(l):2] = l
    return bytes(rom)

if __name__ == "__main__":
    import sys
    open(sys.argv[1], "wb").write(load_program())
