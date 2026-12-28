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
    0x16: "10",  # silly 2
    0x18: "11",  # ultimate
    0x1b: "12",  # highscore
    0x3f: "13",  # game over
    0x1a: "14",  # congratulations

}
# no VGM rip: 0x04 (short jingle), 0x20 (long tune). Track 02 "credit" is
# command 0x50, a sound effect

def doit(src,data):
    biggest = 0
    rval = {}
    for code, track in sorted(MUSIC.items()):

        files = list(src.glob(f"mm1_{track}_*.mod"))
        if not files:
            print(f"missing: track {track} (command {code:02x})")
            continue
        if len( files)>1:
            print(f"duplicate: track {track}")
            continue
        dst = data
        dst.mkdir(exist_ok=True,parents=True)
        #name = ("music_%02x.mod" % code)

        mod = files[0]
        out = dst  / mod.name
        rval[code] = mod.name
        shutil.copy(mod, out)
        biggest = max(biggest, os.path.getsize(out))
        print("%s -> %s" % (mod.name, os.path.basename(out)))
    print("biggest module: %d bytes (MAX_MODULE_SIZE in amiga.68k: 0x30000 = %d)" % (biggest, 0x30000))
    if biggest > 0x30000:
        print("*** too big for the buffer: raise MAX_MODULE_SIZE")
    return rval