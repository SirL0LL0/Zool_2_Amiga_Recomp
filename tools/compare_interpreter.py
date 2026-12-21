"""The translated C against Musashi: same media, same inputs, same frame; the memory is compared.

    python ../../../tools/compare_interpreter.py <disk or cue> <frames> ["<AMIGA_INGRESSI inputs>"]

Run from a test folder under build/cmake (with SDL2.dll).  Zool2Recomp.exe runs twice (native and Z2_INTERPRET=1)
and the bytes that differ are printed, skipping the stack areas ($0000-$FFFF on AGA/CD32, below the game's stack on
ECS).  If some differ, AMIGA_DUMP=from:to finds the first frame where they do; usually it is self-modifying code
(an immediate to list in game/immediates_<v>.txt).  The interpreter adds addresses to game/discovered_<v>.toml: the
files are put back as they were.
"""
import glob
import os
import subprocess
import sys

EXE = os.path.join("..", "Zool2Recomp.exe")


def run(media, frames, inputs, interpret):
    env = dict(os.environ, AMIGA_QUADRI=str(frames), AMIGA_INGRESSI=inputs, AMIGA_FORMATO="0")
    env.pop("AMIGA_SCATTA", None)
    if interpret:
        env["Z2_INTERPRET"] = "1"
    subprocess.run([EXE, media], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return open("memoria_fine.bin", "rb").read()


def main():
    media, frames = sys.argv[1], int(sys.argv[2])
    inputs = sys.argv[3] if len(sys.argv) > 3 else ""
    discovered = glob.glob(os.path.join("..", "..", "..", "game", "discovered_*.toml"))
    saved = {f: open(f, "rb").read() for f in discovered}
    try:
        a = run(media, frames, inputs, False)
        b = run(media, frames, inputs, True)
    finally:
        for f, d in saved.items():
            open(f, "wb").write(d)
    start = 0x10000 if len(a) > 0x100000 else 0x80000
    diff = [i for i in range(start, min(len(a), len(b))) if a[i] != b[i]]
    print("%d bytes differ" % len(diff), " ".join("$%06X" % x for x in diff[:40]))
    return 1 if diff else 0


if __name__ == "__main__":
    sys.exit(main())
