"""copies the converted tunes (vgm2mod output: mm2_NN_name.mod) to the data
directory as music_XX.mod, XX: the JSA sound command that starts the tune

usage: copy_music.py MODS_DIR [DATA_DIR...] (default: ../../data/64col and
../../data/32col: the AGA and ECS versions play the modules, CD32 plays CD
tracks)
"""
import os, sys, glob, shutil

# JSA command -> VGM rip track number (found by matching the YM2151 notes of
# the sound board program run for each command with the VGM rips)
MUSIC = {
    0x08: "02",  # practice
    0x0A: "05",  # beginner
    0x0C: "06",  # intermediate
    0x0E: "07",  # aerial
    0x10: "08",  # aerial 2
    0x14: "09",  # silly
    0x18: "10",  # ultimate
    0x1b: "12",  # highscore
    0x3f: "13",  # game over

}
# no VGM rip: 0x04 (short jingle), 0x20 (long tune). Track 02 "credit" is
# command 0x50, a sound effect

def doit(src,data):
    biggest = 0
    for code, track in sorted(MUSIC.items()):
        files = glob.glob(os.path.join(src, "mm1_%s_*.mod" % track))
        if not files:
            print("missing: track %s (command %02x)" % (track, code))
            continue
        dst = data
        dst.mkdir(exist_ok=True,parents=True)
        out = dst  / ("music_%02x.mod" % code)
        shutil.copy(files[0], out)
        biggest = max(biggest, os.path.getsize(out))
        print("%s -> %s" % (os.path.basename(files[0]), os.path.basename(out)))
    print("biggest module: %d bytes (MAX_MODULE_SIZE in amiga.68k: 0x30000 = %d)" % (biggest, 0x30000))
    if biggest > 0x30000:
        print("*** too big for the buffer: raise MAX_MODULE_SIZE")
