"""A dis68k listing with symbol names: labels before their address, names after absolute operands.

    python tools/annotate.py build/aga_dis.txt build/aga_symbols.txt > build/aga_annotated.txt
"""
import re
import sys

names = {}
for line in open(sys.argv[2]):
    a, n = line.split()
    names.setdefault(int(a, 16), []).append(n)

HEX = re.compile(r"\$([0-9a-fA-F]+)")
for line in open(sys.argv[1]):
    line = line.rstrip("\n")
    if len(line) > 6:
        try:
            a = int(line[:6], 16)
        except ValueError:
            print(line)
            continue
        for n in names.get(a, []):
            print("%s:" % n)
        refs = [names[int(x, 16)][0] for x in HEX.findall(line[27:]) if int(x, 16) in names and int(x, 16) >= 0x400]
        if refs:
            line += "   ; " + " ".join(refs)
    print(line)
