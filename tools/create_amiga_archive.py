import subprocess,os,glob,shutil,pathlib

progdir = pathlib.Path(os.path.abspath(os.path.join(os.path.dirname(__file__),os.pardir)))

gamename = "marble"

# directory where everything is built
datadir = progdir / "data"
datadir.mkdir(exist_ok=True,parents=True)

# data/palettes_N.bin: assets/amiga/make_palettes.py: in the repository, not
# rebuilt here

# JOTD path for cranker, adapt to whatever your path is :)
os.environ["PATH"] += os.pathsep+r"K:\progs\cli"

cmd_prefix = ["make","-f",str(progdir / "makefile.am")]

subprocess.check_call(cmd_prefix+["clean"],cwd=progdir / "src")

subprocess.check_call(cmd_prefix+["RELEASE_BUILD=1"],cwd=progdir / "src")
# create archive

outdir = progdir / "dist" / "MarbleMadness"

if os.path.exists(outdir):
    shutil.rmtree(outdir)

outdir.mkdir(exist_ok=True,parents=True)

for file in ["README.md","MarbleMadness.slave","MarbleMadness_cd32.slave"]:
    shutil.copy(progdir / file,outdir)

for info in (progdir / "assets" / "amiga").glob("*.info"):
    shutil.copy(info,outdir)

dataout = outdir / "data"

dataout.mkdir(exist_ok=True,parents=True)

for sourcefile in datadir.glob("*"):
    if sourcefile.is_file() and all(not sourcefile.match(p) for p in ("136033.*","136032.*","marble.zip","atarisy1.zip","highscores")):
        # (ROMs: not needed, see make_data.py)
        destfile = dataout / sourcefile.name
        # packing mods is inefficient, packing small palette files creates silent unpacking bugs
        pack_data = not sourcefile.name.endswith(".mod") and not sourcefile.name.startswith("palettes_")
        # -= RNC ProPackED v1.8 [by Lab 313] (01/26/2021) =-
        with sourcefile.open("rb") as f:
            header = f.read(3).decode(errors="ignore")
        if header=="RNC" or not pack_data:
            # already packed/do not pack
            print(f"Copying {destfile}...")
            shutil.copy(sourcefile,destfile)
        else:
            cmd = ["propack","p",str(sourcefile),str(destfile)]
            print(f"Packing {destfile}...")
            p = subprocess.run(cmd,check=False,stdout=subprocess.DEVNULL)
            if p.returncode:
                print(f"failed packing {destfile}")
                shutil.copy(sourcefile,destfile)

subprocess.run(cmd_prefix+["clean"],cwd=os.path.join(progdir,"src"))

arcname = progdir / f"MarbleMadness_HD.lha"
arcname.unlink(missing_ok=True)
cmd = ["lha","-r","a",arcname,"*"]

subprocess.run(cmd,cwd=outdir.parent,check=True)
