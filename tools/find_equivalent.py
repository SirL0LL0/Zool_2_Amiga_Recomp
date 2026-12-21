"""Finds instructions of one Zool 2 version in another by their disassembly with the addresses masked out.

    python tools/find_equivalent.py <from listing> <to listing> <address> [address...]

For each address (an instruction of <from>), the shortest window of instructions around it (from 2 before) that occurs
once in both listings gives the address in <to>.  Prints "from to instruction" or "from ? ..." when not unique.
"""
import re
import sys

HEX = re.compile(r"\$([0-9a-fA-F]+)")


def normalise(text):
    return HEX.sub(lambda m: "#" if int(m.group(1), 16) >= 0x400 else m.group(0), text.split(";")[0]).strip()


def listing(path):
    out = []
    for line in open(path):
        if len(line) > 28:
            try:
                out.append((int(line[:6], 16), normalise(line[27:]), line[27:].strip()))
            except ValueError:
                pass
    return out


def main():
    a, b = listing(sys.argv[1]), listing(sys.argv[2])
    pos_a = {x[0]: i for i, x in enumerate(a)}
    text_a = "\n".join(x[1] for x in a)
    text_b = "\n".join(x[1] for x in b)
    starts = []
    acc = 0
    for x in b:
        starts.append(acc)
        acc += len(x[1]) + 1
    for arg in sys.argv[3:]:
        addr = int(arg, 16)
        if addr not in pos_a:
            print("%06X not an instruction start" % addr)
            continue
        i = pos_a[addr]
        found = None
        for before in (2, 4, 0, 8):
            for n in range(3, 40):
                lo = max(0, i - before)
                key = "\n".join(x[1] for x in a[lo:i + n])
                ca = text_a.find(key)
                if ca < 0 or text_a.find(key, ca + 1) >= 0:
                    continue
                k = text_b.find(key)
                if k < 0:
                    break
                if text_b.find(key, k + 1) >= 0:
                    continue
                j = starts.index(k) if k in starts else None
                if j is not None:
                    found = b[j + (i - lo)]
                break
            if found:
                break
        if found:
            print("%06X %06X %s" % (addr, found[0], found[2]))
        else:
            print("%06X ? %s" % (addr, a[i][2]))


if __name__ == "__main__":
    main()
