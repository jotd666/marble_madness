import subprocess,os,struct,glob,tempfile,pathlib
import shutil
import copy_music


this_dir = pathlib.Path(__file__).absolute().parent

data_dir = this_dir / ".." / ".." / "data"


src_dir = this_dir / ".." / ".." / "src" / "amiga"


gamename = "marble_madness_2"
sox = "sox"
sound_dir_master = this_dir / ".." / "sound"
sample_dir = sound_dir_master / "sfx"
tunes_dir = sound_dir_master / "tunes"

# default channel = 3, default priority = 40
# put below some exceptions
sound_settings_dict = {
0x31 : {"priority":50},   # eerie
0x35 : {"priority":50},   # tunnel
0x36 : {"priority":50},   # tunnel
0x53 : {"priority":50},   # bonus
0x3C : {"priority":50},   # harps
0x3D : {"priority":50},   #
0x3E : {"priority":50},   #

}
sound_settings_dict = {i: {'channel': 2, 'loops': True, "sample_rate":4000}
    for i in (0x39, 0x47, 0x49, 0x4B, 0x4D, 0x4F, 0x51)}

def convert(low_memory=False):
    if not shutil.which("sox"):
        raise Exception("sox command not in path, please install it")
    # BTW convert wav to mp3: ffmpeg -i input.wav -codec:a libmp3lame -b:a 330k output.mp3
    out_dir = pathlib.Path(src_dir)
    out_dir.mkdir(exist_ok=True)
    outfile = out_dir/"sounds.68k"
    sndfile = out_dir/"sound_entries.68k"

    hq_sample_rate = 5000 if low_memory else 11025  #{"aga":18004,"ecs":12000,"ocs":11025}[mode]
    lq_sample_rate = hq_sample_rate//2 # if aga_mode else 8000


    loop_channel = 2

    EMPTY_SND = "EMPTY_SND"

    dummy_sounds = {

    }
    if low_memory:
        # unimportant, and not so important big sounds
        dummy_sounds.update({
        })


    sound_dict = {}
    sfx_list = set()
    snd_chan = 0
    offset = 0
    for sd,offset in ((sample_dir,0),):
        # scan directory for speech
        for f in sd.glob("*.wav"):

            sound_name = f.stem
            parts = sound_name.rsplit("_",maxsplit=1)

            if len(parts)>1:
                try:
                    index = int(parts[1],16)
                    index += offset
                    if index not in dummy_sounds:



                        sfx_list.add(index)
                        # auto-declare according to name suffix
                        entry = f"{sound_name}_SND"
                        # fix channel to avoid overlap
                        extra_info = sound_settings_dict.get(index) or dict()

                        sfx_sample_rate = extra_info.get("sample_rate",lq_sample_rate)


                        sound_dict[entry] = {"directory":sd,"channel":extra_info.get("channel",3),  # default: not auto!
                        "priority":extra_info.get("priority",40),"index":index,"sample_rate":sfx_sample_rate,
                        "loops":extra_info.get("loops",False)}
                        snd_chan  = (snd_chan + 1) % 2
                except ValueError:
                    pass



    music_vol = 50


    music_dict = {
"PRACTICE_SND" : {"index":0x08,"pattern":0,"volume":music_vol},
"BEGINNER_SND" : {"index":0x0A,"pattern":0,"volume":music_vol},
"AERIAL_SND" : {"index":0x0E,"pattern":0,"volume":music_vol},
"AERIAL2_SND" : {"index":0x10,"pattern":0,"volume":music_vol},
"HIGH_SCORE_SND" : {"index":0x1b,"pattern":0,"volume":music_vol},
"GAME_OVER_SND" : {"index":0x3F,"pattern":0,"volume":music_vol},
"ULTIMATE_SND" : {"index":0x18,"pattern":0,"volume":music_vol},
"SILLY_SND" : {"index":0x14,"pattern":0,"volume":music_vol},
}


    sound_dict.update(music_dict)



    with open(os.path.join(src_dir,"..","sounds.inc"),"w") as f:
        for k,v in sorted(sound_dict.items(),key = lambda x:x[1]["index"]):
            f.write(f"\t.equ\t{k.upper()},  0x{v['index']:x}\n")

    max_sound = 0x100  # max(x["index"] for x in sound_dict.values())+1
    sound_table = [""]*max_sound
    sound_table_set_1 = ["\t.long\t0,0"]*max_sound

    for d in dummy_sounds:
        sound_table_set_1[d] = "\t.word\t3,0,0,0   | valid but muted"



    snd_header = rf"""
    # sound tables
    #
    # the "sound_table" table has 8 bytes per entry
    # first word: 0: no entry, 1: sample, 2: pattern from music module
    # second word: 0 except for music module: pattern number
    # longword: sample data pointer if sample, 0 if no entry and
    # 2 words: 0/1 noloop/loop followed by duration in ticks
    #
    # SOUND_ENTRY macro defines a ptplayer-compatible structure, with added the number
    # of ticks (PAL) giving the duration of the sample (offset 0xA)
    FXFREQBASE = 3579564

        .macro    SOUND_ENTRY    sound_name,size,channel,soundfreq,volume,priority,ticks
    \sound_name\()_sound:
        .long    \sound_name\()_raw
        .word   \size
        .word   FXFREQBASE/\soundfreq,\volume
        .byte    \channel
        .byte    \priority
        .word    \ticks
        .endm

    """

    def write_asm(contents,fw):
        n=0
        for c in contents:
            if n%16 == 0:
                fw.write("\n\t.byte\t0x{:x}".format(c))
            else:
                fw.write(",0x{:x}".format(c))
            n += 1
        fw.write("\n")


    raw_file = os.path.join(tempfile.gettempdir(),"out.raw")
    with open(sndfile,"w") as fst,open(outfile,"w") as fw:
        fst.write(snd_header)

        fw.write("\t.section\t.datachip\n")



        for wav_file,details in sound_dict.items():
            wav_name = os.path.basename(wav_file).lower()[:-4]
            if details.get("channel") is not None:
                fw.write("\t.global\t{}_raw\n".format(wav_name))


        # write the table index => module (there are several modules now)


        for wav_entry,details in sound_dict.items():
            sound_index = details["index"]

            channel = details.get("channel")
            if channel is None:

                same_as = details.get("same_as")
                if same_as is None:
                    # if music loops, ticks are set to 1 so sound orders only can happen once (else music is started 50 times per second!!)

                    sound_table_set_1[sound_index] = "\t.word\t{},{},{}\n\t.byte\t{},{}".format(2,details["pattern"],0,details["volume"],int(details.get("loops",0)))
                else:
                    # aliased sound: reuse sample for a different sound index
                    wav_entry = same_as
                    details = sound_dict[same_as]
                    wav_name = wav_entry.lower()[:-4]
                    wav = os.path.splitext(wav_name)[0]
                    sound_table_set_1[sound_index] = f"\t.word\t1,{int(details.get('loops',0))}\n\t.long\t{wav}_sound"
            else:
                wav_name = wav_entry.lower()[:-4]
                wav_file = details["directory"] / f"{wav_name}.wav"

                def get_sox_cmd(sr,output):
                    return [sox,"--volume","3.0",wav_file,"--channels","1","-D","--bits","8","-r",str(sr),"--encoding","signed-integer",output]

                used_sampling_rate = details["sample_rate"]
                used_priority = details.get("priority",1)

                cmd = get_sox_cmd(used_sampling_rate,raw_file)

                subprocess.check_call(cmd)
                with open(raw_file,"rb") as f:
                    contents = f.read()

                # compute max amplitude so we can feed the sound chip with an amped sound sample
                # and reduce the replay volume. this gives better sound quality than replaying at max volume
                # (thanks no9 for the tip!)
                signed_data = [x if x < 128 else x-256 for x in contents]
                maxsigned = max(signed_data)
                minsigned = min(signed_data)

                amp_ratio = max(maxsigned,abs(minsigned))/32

                print(f"amp_ratio: {amp_ratio}")

                wav = os.path.splitext(wav_name)[0]
                if amp_ratio > 1:
                    print(f"{wav}: volume peaked {amp_ratio}")
                    amp_ratio = 1

                sound_table[sound_index] = "    SOUND_ENTRY {},{},{},{},{},{},{}\n".format(wav,len(signed_data)//2,channel,
                            used_sampling_rate,int(64*amp_ratio),used_priority,0)
                sound_table_set_1[sound_index] = f"\t.word\t1,{int(details.get('loops',0))}\n\t.long\t{wav}_sound"

                if amp_ratio > 0:
                    maxed_contents = [int(x/amp_ratio) for x in signed_data]
                else:
                    maxed_contents = signed_data



                signed_contents = bytes([x if x >= 0 else 256+x for x in maxed_contents])
                # pre-pad with 0W, used by ptplayer for idling

                contents = signed_contents
                # align on 16-bit
                if len(contents)%2:
                    contents += b'\x00'
                # pre-pad with 0W, used by ptplayer for idling
                if contents[0] != b'\x00' and contents[1] != b'\x00':
                    # add zeroes
                    contents = b'\x00\x00' + contents

                fw.write("{}_raw:   | {} bytes".format(wav,len(contents)))

                if len(contents)>65530:
                    raise Exception(f"Sound {wav_entry} is too long")
                write_asm(contents,fw)



        fw.write("\t.align\t8\n")


        fst.writelines(sound_table)
        fst.write("\n\t.global\t{0}\n\n{0}:\n".format("sound_table"))
        for i,st in enumerate(sound_table_set_1):
            fst.write(st)
            fst.write(f" | 0x{i:02x}\n")




    rval = copy_music.doit(sound_dir_master / "tunes", data_dir)
    return rval

rval = convert()

##rval = {8: 'mm1_02_practice.mod', 10: 'mm1_05_beginner.mod', 12: 'mm1_06_intermediate.mod', 14: 'mm1_07_aerial_1.mod', 16: 'mm1_08_aerial_2.mod', 20: 'mm1_09_silly.mod', 24: 'mm1_10_ultimate.mod', 27: 'mm1_12_high_score.mod', 63: 'mm1_13_game_over.mod'}
##stop_commands = {9,0xB,0xD,0x12,0x11,0x17,0x19,0}
##
##tunes = [0]*0x40
##for s in stop_commands:
##    tunes[s] = -1
##for key,name in rval.items():
##    tunes[key] = name.replace(".mod","_name")
##
##for i,t in enumerate(tunes):
##    print(f"\t.long\t{t}  | 0x{i:02x}")
##
##for t in tunes:
##    if isinstance(t,str):
##        s = t.replace("_name",".mod")
##        print(f'{t}:\n\t.asciz\t"{s}"')




