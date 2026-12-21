"""Zool 2 symbols: the CD32 executable `zool2` carries its symbol table; the AGA (and ECS) code is the same source.
This tool reads the CD32 symbols and finds each code symbol in another version by comparing disassembly with the
addresses masked out (sequences of N instructions that occur once in both).

    python tools/z2_symbols.py <zool2 executable> <cd32 disassembly> <other disassembly> <out.txt> [cd32]

<zool2 executable> is the file from the CD (data track), the disassemblies come from dis68k over the memory images
(build/cd32_mem.bin, build/aga_mem.bin: code hunk ranges).  Output: "address name" lines, sorted.  With "cd32" as
last argument the CD32 symbols themselves are written (relocated as in build/cd32_mem.bin).
"""
import re
import struct
import sys

N = 6                       # instructions per signature
CD32_HUNKS = [0x10000, 0x3E000, 0x71000, 0x180000]   # game/z2_media.c layout of zool2


def cd32_symbols(path):
    d = open(path, "rb").read()
    L = lambda o: struct.unpack(">I", d[o:o + 4])[0]
    o = 4
    while L(o):
        o += 4 + 4 * L(o)
    o += 4
    first, last = L(o + 4), L(o + 8)
    o += 12 + 4 * (last - first + 1)
    hunk = -1
    syms = []
    while o < len(d):
        t = L(o) & 0x3FFFFFFF
        o += 4
        if t in (0x3E9, 0x3EA, 0x3EB):
            hunk += 1
            n = L(o)
            o += 4 + (0 if t == 0x3EB else 4 * n)
        elif t == 0x3EC:
            while True:
                c = L(o)
                o += 4
                if not c:
                    break
                o += 4 + 4 * c
        elif t == 0x3F0:
            while True:
                n = L(o)
                o += 4
                if not n:
                    break
                name = d[o:o + 4 * n].rstrip(b"\0").decode("latin-1")
                o += 4 * n
                syms.append((CD32_HUNKS[hunk] + L(o), name, hunk))
                o += 4
        elif t == 0x3F1:
            o += 4 + 4 * L(o)
        elif t == 0x3F2:
            pass
        else:
            break
    return syms


HEX = re.compile(r"\$[0-9a-fA-F]+")


def normalise(text):
    def mask(m):
        return "#" if int(m.group(0)[1:], 16) >= 0x400 else m.group(0)
    return HEX.sub(mask, text.split(";")[0]).strip()


def listing(path):
    out = []
    for line in open(path):
        p = line.rstrip("\n")
        if len(p) < 28:
            continue
        out.append((int(p[:6], 16), normalise(p[27:])))
    return out


def signatures(lst):
    idx = {}
    for i in range(len(lst) - N):
        key = "|".join(x[1] for x in lst[i:i + N])
        idx.setdefault(key, []).append(lst[i][0])
    return idx


def main():
    exe, cd_dis, other_dis, out = sys.argv[1:5]
    syms = cd32_symbols(exe)
    if len(sys.argv) > 5 and sys.argv[5] == "cd32":
        with open(out, "w") as f:
            for a, n, h in sorted(syms):
                f.write("%06X %s\n" % (a, n))
        print("%d symbols" % len(syms))
        return
    cd = listing(cd_dis)
    other = listing(other_dis)
    pos = {a: i for i, (a, _) in enumerate(cd)}
    sig_other = signatures(other)
    sig_cd = signatures(cd)
    found = []
    for a, name, hunk in syms:
        if a not in pos:
            continue
        i = pos[a]
        key = "|".join(x[1] for x in cd[i:i + N])
        if len(sig_cd.get(key, [])) == 1 and len(sig_other.get(key, [])) == 1:
            found.append((sig_other[key][0], name))
    # the others: same distance from the previous symbol found, if the instructions there match
    mapped = {name: a for a, name in found}
    by_addr = {a: n for a, n in other}
    last = None
    for a, name, hunk in sorted(syms):
        if a not in pos:
            continue
        if name in mapped:
            last = (a, mapped[name])
            continue
        if not last:
            continue
        guess = last[1] + (a - last[0])
        i = pos[a]
        if all(by_addr.get(guess + (cd[i + k][0] - a)) == cd[i + k][1] for k in range(min(3, len(cd) - i))):
            found.append((guess, name))
            mapped[name] = guess
            last = (a, guess)
    # data symbols: absolute operands of the same instruction in both versions, inside mapped code symbols
    cd_text = {}
    for line in open(cd_dis):
        if len(line) > 28:
            cd_text[int(line[:6], 16)] = line[27:].split(";")[0].strip()
    other_text = {}
    other_seq = [a for a, _ in other]
    for line in open(other_dis):
        if len(line) > 28:
            other_text[int(line[:6], 16)] = line[27:].split(";")[0].strip()
    other_pos = {a: i for i, a in enumerate(other_seq)}
    votes = {}
    code_found = sorted((cda, mapped[n]) for cda, n, h in syms if n in mapped and cda in pos)
    for k, (cda, oa) in enumerate(code_found):
        end = code_found[k + 1][0] if k + 1 < len(code_found) else cda + 0x400
        i, j = pos[cda], other_pos.get(oa)
        if j is None:
            continue
        while i < len(cd) and j < len(other_seq) and cd[i][0] < end and cd[i][1] == other[j][1]:
            na = [int(x, 16) for x in re.findall(r"\$([0-9a-fA-F]+)", cd_text[cd[i][0]])]
            nb = [int(x, 16) for x in re.findall(r"\$([0-9a-fA-F]+)", other_text[other[j][0]])]
            for x, y in zip(na, nb):
                if x >= 0x10000 and y >= 0x10000:
                    votes.setdefault(x, {}).setdefault(y, 0)
                    votes[x][y] += 1
            i += 1
            j += 1
    datamap = {x: max(v, key=v.get) for x, v in votes.items()}
    for a, name, hunk in syms:
        if name not in mapped and a in datamap:
            found.append((datamap[a], name))
    print("%d data symbols found" % sum(1 for a, n, h in syms if n not in mapped and a in datamap))
    with open(out + ".map", "w") as f:
        for x in sorted(datamap):
            f.write("%06X %06X\n" % (x, datamap[x]))
    with open(out, "w") as f:
        for a, n in sorted(found):
            f.write("%06X %s\n" % (a, n))
    print("%d code symbols of %d found" % (len(found), sum(1 for s in syms if s[0] in pos)))


if __name__ == "__main__":
    main()
