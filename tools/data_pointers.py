# ROM pointers that aren't written with labels in marble.s: immediates & data
# tables. Used by generate_patches.py, only needed when the ROM isn't at
# address 0. Each entry is a structure read as pointers by the game code, not a
# search for values that look like addresses

# 32-bit immediates (address of the instruction, the value is at +2)
IMMEDIATES = """
01058 01242 01c58 01c6e 032ea 03314 03424 03448 039cc 039f0 039f8 03a00 05bda 05be2 05bfc 05c04 05e22 05e2a
107ec 107f4 1090a 10912 10b54 10b5c 10b64 10b6c 10b74 10b80 10b88 10b90 10b98 10ba0 11ae8
12954 1299a 129f0 12a02 12a14 130b2 130c0 130cc 13102 13138 13186 131c8 13418 1358e 1359a 138d4 138e6 13a48 13a58
13f66 13f82 14042 14060 14d42 15064 1508c 151c6 151de 15518 15526 15534 15542 1554c 15578 15590 155ea 155f4 15602
1560c 1561c 15630 1563a 15a9a 16ede 16ff0 16ffc 173c4 173cc 173dc 173e4 184a4 19302 19322 19516 19528 19532 19576
19586 19596 195a6 195b6 195c0 195ce 195dc 195ea 195f8 19602 19b44 19c56 19d2a 19e02 1a258 1a424 1ad02 1ad22 1d072
1d2ba 1d2c8 1d2d6 1d2e0 25674 2567e 2570e 25bf2 25c1c 25d30 25da2 26050 260a0 260b6 260dc 26666 26b44 26c14 26c1c
26c96 26c9e 2840a 29f14 2ab48 2ab90 2ad28 2bcb4
"""

# tables of consecutive pointers: first, end (excluded), what
TABLES = [
	(0x10074, 0x10080, "cartridge header: names of the controls"), (0x10080, 0x10088, "cartridge header: checksum range"),
	(0x16658, 0x16688, "animations: pictures"), (0x1668C, 0x166BC, ""),
	(0x1D364, 0x1D36C, "demo inputs"),
	(0x1DEC0, 0x1DED8, "races: object lists"), (0x1DED8, 0x1DF18, "object scripts"),
	(0x1EA2A, 0x1EABA, "palettes"), (0x1EB16, 0x1EB2E, "races"), (0x1EEF0, 0x1EEF8, "texts"),
	(0x1EF1A, 0x1EF32, "races"), (0x1F15E, 0x1F18E, "race names"), (0x1F1B4, 0x1F1C8, ""),
	(0x20AE4, 0x20B34, "palettes"),
	(0x2257A, 0x22592, "races: enemy lists"), (0x22706, 0x2271E, "races"),
	(0x23C04, 0x23C2C, "texts"), (0x23CF6, 0x23D3A, "pictures"), (0x23D4A, 0x23D9A, "races & sequences"),
	(0x24262, 0x2427A, ""), (0x24292, 0x242C6, "texts"), (0x243E6, 0x24406, ""),
	(0x24AAE, 0x24AC6, "races"), (0x24C5E, 0x24C7A, ""),
	(0x2BE00, 0x2BE18, "races: map headers"),
]

# records of variable size (scripts, animations, texts): in these zones, the
# pointers are the only 32-bit values in the range given (checked one by one)
# first, end, lowest & highest value, bit 0 can be set (= mirrored picture)
ZONES = [
	(0x061A0, 0x07CA0, 0x061A0, 0x07D00, False, "BIOS texts (operator menus)"),
	(0x1D36C, 0x1DEC0, 0x20C14, 0x25000, False, "object scripts: animations"),
	(0x1D36C, 0x1DEC0, 0x1D400, 0x1DEA0, False, "object scripts: jumps"),
	(0x1D36C, 0x1DEC0, 0x16658, 0x16690, False, "object scripts: animations"),
	(0x1DF26, 0x1E0D2, 0x1D400, 0x1DEC0, False, "race object lists: scripts"),
	(0x20C14, 0x22552, 0x20C14, 0x25000, False, "animations"),
	(0x20C14, 0x22552, 0x29000, 0x29CCE, True, "animations: pictures"),
	(0x21152, 0x211CA, 0x1B900, 0x1BA00, False, "animations: second picture"),
	(0x22552, 0x22556, 0x22400, 0x22600, False, "animations"),
	(0x22592, 0x2260A, 0x2260A, 0x22706, False, "enemy lists"),
	(0x2271E, 0x2276E, 0x2276E, 0x22852, False, "enemy lists"),
	(0x22852, 0x22EC6, 0x22852, 0x23A00, False, "texts"),
	(0x23D9A, 0x23E22, 0x240C2, 0x24226, False, "lists"),
	(0x24E2A, 0x24E4A, 0x24E4A, 0x25200, False, "animation pictures"),
]

def data_pointers(rom):
	"""returns {ROM offset: comment}"""
	long = lambda o: int.from_bytes(rom[o:o + 4], "big")
	res = {}
	for a in IMMEDIATES.split():
		res[int(a, 16) + 2] = "immediate"
	for first, end, what in TABLES:
		for o in range(first, end, 4):
			res[o] = what or "table"
	for first, end, low, high, flag, what in ZONES:
		for o in range(first, end, 2):
			v = long(o)
			if low <= v < high and (flag or not v & 1):
				res[o] = what
	# map headers: 4 pointers, 0x1C & 0x20: tables, 0x26, 0x2A, then from
	# 0x2E the playfield columns until -1. The table of 0x20 ends at the one
	# of 0x1C (the pointers can be odd: bytes)
	for race in range(6):
		h = long(0x2BE00 + 4 * race)
		for o in (0, 4, 8, 0xC, 0x1C, 0x20, 0x26, 0x2A):
			res[h + o] = "map header"
		o = h + 0x2E
		while rom[o:o + 2] != b"\xff\xff":
			res[o] = "map rows"
			o += 4
		for o in range(long(h + 0x20), long(h + 0x1C), 4):
			res[o] = "map pieces"
	return res
