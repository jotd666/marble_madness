"""
pictures of the motion objects, from the program ROM (used by export_bobs.py)

the arcade objects are 8 pixels wide columns, 1 to 16 tiles high. The game
draws pictures made of several columns. A picture is:
- same height for all the columns:
  .b number of columns, .b 0, .b height-1 (tiles), .b y, then 1 word per column (code)
- else: $FFFF, .b number of columns, .b 0, then for each column:
  .b height-1, .b y (signed, pixels), .w code
y: bottom of the column, from the bottom to the top
bit 0 of a pointer to a picture: mirrored
"""
import collections
import data_pointers

FIRST, LAST = 0x29000, 0x29CCE
Column = collections.namedtuple("Column", "code height y")		# height in tiles, y: top, in pixels, down

def signed(b): return b - 256 if b > 127 else b

def load_pictures(rom):
	"""returns {ROM address: [Column...]}"""
	w = lambda a: rom[a] << 8 | rom[a + 1]
	pointers = [int.from_bytes(rom[o:o + 4], "big") for o in data_pointers.data_pointers(rom)]
	res = {}
	for a in sorted({p & ~1 for p in pointers if FIRST <= p < LAST}):
		if w(a) == 0xFFFF:
			res[a] = [Column(w(p + 2), rom[p] + 1, -signed(rom[p + 1]) - 8 * (rom[p] + 1)) for p in range(a + 4, a + 4 + 4 * rom[a + 2], 4)]
		else:
			res[a] = [Column(w(p), rom[a + 2] + 1, -signed(rom[a + 3]) - 8 * (rom[a + 2] + 1)) for p in range(a + 4, a + 4 + 2 * rom[a], 2)]
	return res

def words(x, width):
	"""words per line of the blit of an object at this x position"""
	return ((x & 15) + width + 15) // 16
