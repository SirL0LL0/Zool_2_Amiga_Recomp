"""The original disks: from IPF image (CAPS/SPS) to sectors, and AmigaDOS files.

    python tools/floppy.py estrai originals/ build/floppy     # adf and dati/, with the checks
    python tools/floppy.py elenco originali/Disk1.ipf

IPF format: CAPS/INFO/IMGE/DATA records, big-endian. For each track an IMGE and
a DATA with the block descriptors (32 bytes) and the elements (sync/data/gap/raw):
sync and raw are already MFM cells, data and gap are bytes to encode. Here we only
read: the clock bits are left at zero, the Amiga decoder masks them anyway.
"""
import os
import struct
import sys
import zlib

BLOCCO = 512
N_BLOCCHI = 1760  # 80 cylinders, 2 sides, 11 sectors


def leggi_ipf(percorso):
    """{(cylinder, side): [blocks]}, a block is a bytes of MFM cells."""
    d = open(percorso, "rb").read()
    if d[:4] != b"CAPS":
        raise ValueError("%s: not an IPF" % percorso)
    p = 0
    per_chiave = {}
    tracce = {}
    while p < len(d):
        tipo, lung, crc = struct.unpack(">4sII", d[p:p + 12])
        if tipo == b"DATA":
            dimensione, bit, crc_dati, chiave = struct.unpack(">IIII", d[p + 12:p + 28])
            corpo = d[p + 28:p + 28 + dimensione]
            if zlib.crc32(corpo) != crc_dati:
                raise ValueError("%s: wrong CRC in the data of key %d" % (percorso, chiave))
            cil, lato, n = per_chiave[chiave]
            tracce[(cil, lato)] = blocchi_traccia(corpo, n)
            p += 28 + dimensione
            continue
        if tipo == b"IMGE":
            v = struct.unpack(">14I", d[p + 12:p + 12 + 56])
            per_chiave[v[13]] = (v[0], v[1], v[10])
        p += lung
    return tracce


MFM = [0] * 256
for _b in range(256):
    _m = 0
    for _i in range(8):
        if _b >> _i & 1:
            _m |= 1 << (_i * 2)
    MFM[_b] = _m


def blocchi_traccia(corpo, n):
    blocchi = []
    for i in range(n):
        bits, gap, _a, _b, _enc, flag, _g, off = struct.unpack(">8I", corpo[i * 32:i * 32 + 32])
        fuori = bytearray()
        q = off
        while q < len(corpo):
            testa = corpo[q]
            q += 1
            if testa == 0:
                break
            tipo = testa & 0x1F
            n_lung = testa >> 5
            lung = int.from_bytes(corpo[q:q + n_lung], "big")
            q += n_lung
            if flag & 4:  # length in bits
                lung = (lung + 7) // 8
            dati = corpo[q:q + lung]
            q += lung
            if tipo in (1, 4):  # sync, raw: already MFM
                fuori += dati
            elif tipo in (2, 3):  # data, gap
                for b in dati:
                    m = MFM[b]
                    fuori.append(m >> 8)
                    fuori.append(m & 255)
            else:
                raise ValueError("IPF element of type %d" % tipo)
        blocchi.append(bytes(fuori))
    return blocchi


def dispari_pari(b, off, n):
    """n bytes decoded from 2n bytes of cells (first the odd bits, then the even ones)."""
    fuori = bytearray(n)
    for i in range(n):
        fuori[i] = ((b[off + i] & 0x55) << 1) | (b[off + n + i] & 0x55)
    return bytes(fuori)


def somma(b, off, n):
    s = 0
    for i in range(0, n, 4):
        s ^= int.from_bytes(b[off + i:off + i + 4], "big")
    return s & 0x55555555


def settori_traccia(blocchi):
    """{sector: 512 bytes} and the list of problems, with AmigaDOS's checks."""
    trovati = {}
    problemi = []
    for b in blocchi:
        i = 0
        while True:
            i = b.find(b"\x44\x89\x44\x89", i)
            if i < 0:
                break
            q = i + 4
            if q + 1080 > len(b):
                problemi.append("truncated sector")
                break
            info = dispari_pari(b, q, 4)
            somma_testa = int.from_bytes(dispari_pari(b, q + 40, 4), "big")
            somma_dati = int.from_bytes(dispari_pari(b, q + 48, 4), "big")
            if info[0] != 0xFF:
                problemi.append("formato %02X" % info[0])
            if somma(b, q, 40) != somma_testa:
                problemi.append("header checksum of sector %d" % info[2])
            elif somma(b, q + 56, 1024) != somma_dati:
                problemi.append("data checksum of sector %d" % info[2])
            else:
                trovati[info[2]] = (info[1], dispari_pari(b, q + 56, 512))
            i = q + 1080
    return trovati, problemi


def adf_da_ipf(percorso):
    tracce = leggi_ipf(percorso)
    adf = bytearray(N_BLOCCHI * BLOCCO)
    problemi = []
    for cil in range(80):
        for lato in range(2):
            t = cil * 2 + lato
            trovati, pr = settori_traccia(tracce.get((cil, lato), []))
            for x in pr:
                problemi.append("track %d: %s" % (t, x))
            for s in range(11):
                if s not in trovati:
                    problemi.append("track %d: sector %d missing" % (t, s))
                    continue
                if trovati[s][0] != t:
                    problemi.append("track %d: sector %d says track %d" % (t, s, trovati[s][0]))
                adf[(t * 11 + s) * BLOCCO:(t * 11 + s + 1) * BLOCCO] = trovati[s][1]
    return bytes(adf), problemi


def l32(adf, blocco, off):
    return int.from_bytes(adf[blocco * BLOCCO + off:blocco * BLOCCO + off + 4], "big")


def s32(adf, blocco, off):
    return int.from_bytes(adf[blocco * BLOCCO + off:blocco * BLOCCO + off + 4], "big", signed=True)


def nome_dos(adf, blocco):
    b = adf[blocco * BLOCCO:(blocco + 1) * BLOCCO]
    return b[BLOCCO - 80 + 1:BLOCCO - 80 + 1 + b[BLOCCO - 80]].decode("latin-1")


def somma_blocco(adf, blocco, off_somma=20):
    s = 0
    for i in range(0, BLOCCO, 4):
        if i != off_somma:
            s += l32(adf, blocco, i)
    return (-s) & 0xFFFFFFFF


def leggi_file(adf, testa, ffs):
    """The data of a file, following the list of blocks as AmigaDOS does."""
    dim = l32(adf, testa, BLOCCO - 188)
    fuori = bytearray()
    ext = testa
    while ext:
        n = l32(adf, ext, 8)
        for k in range(n):
            blocco = l32(adf, ext, BLOCCO - 204 - k * 4)
            if ffs:
                fuori += adf[blocco * BLOCCO:(blocco + 1) * BLOCCO]
            else:
                if l32(adf, blocco, 0) != 8:
                    raise ValueError("data block %d of the wrong type" % blocco)
                if somma_blocco(adf, blocco) != l32(adf, blocco, 20):
                    raise ValueError("checksum of data block %d" % blocco)
                utili = l32(adf, blocco, 12)
                fuori += adf[blocco * BLOCCO + 24:blocco * BLOCCO + 24 + utili]
        ext = l32(adf, ext, BLOCCO - 8)
    if len(fuori) < dim:
        raise ValueError("short file: %d of %d" % (len(fuori), dim))
    return bytes(fuori[:dim])


def elenca(adf, blocco=880, prefisso=""):
    """(path, header block or None for directories) on the whole disk."""
    voci = []
    for k in range(72):
        v = l32(adf, blocco, 24 + k * 4)
        while v:
            nome = nome_dos(adf, v)
            if s32(adf, v, BLOCCO - 4) == 2:
                voci.append((prefisso + nome, None))
                voci += elenca(adf, v, prefisso + nome + "/")
            else:
                voci.append((prefisso + nome, v))
            v = l32(adf, v, BLOCCO - 16)
    return voci


def disco(adf):
    """The volume's name and whether it is FFS; None if it is not an AmigaDOS disk."""
    if adf[:3] != b"DOS":
        return None
    if l32(adf, 880, 0) != 2 or l32(adf, 880, BLOCCO - 4) != 1:
        return None
    return nome_dos(adf, 880), bool(adf[3] & 1)


def estrai(cartella_ipf, destinazione):
    """The adfs and, in <destination>/dati, the files of all the disks: the game asks for
    them by volume name, the port looks for them in one place."""
    dati = os.path.join(destinazione, "dati")
    os.makedirs(dati, exist_ok=True)
    errori = 0
    for f in sorted(os.listdir(cartella_ipf)):
        if not f.lower().endswith(".ipf"):
            continue
        adf, problemi = adf_da_ipf(os.path.join(cartella_ipf, f))
        n = f[:-4]
        with open(os.path.join(destinazione, n + ".adf"), "wb") as u:
            u.write(adf)
        for x in problemi[:20]:
            print("  ", x)
        errori += len(problemi)
        d = disco(adf)
        print("%s: %d problems, volume %s" % (f, len(problemi), d))
        if not d:
            continue
        for percorso, testa in elenca(adf):
            if testa is None or "/" in percorso:   # only s/startup-sequence in directories
                continue
            with open(os.path.join(dati, percorso), "wb") as u:
                u.write(leggi_file(adf, testa, d[1]))
    return errori


def main():
    if sys.argv[1] == "estrai":
        sys.exit(1 if estrai(sys.argv[2], sys.argv[3]) else 0)
    if sys.argv[1] == "elenco":
        adf, problemi = adf_da_ipf(sys.argv[2])
        print(disco(adf), "problems:", len(problemi), problemi[:10])
        for p, t in elenca(adf):
            print("%8s  %s" % (l32(adf, t, BLOCCO - 188) if t else "<dir>", p))


if __name__ == "__main__":
    main()
