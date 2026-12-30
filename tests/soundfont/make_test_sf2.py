#!/usr/bin/env python3
"""Writes a tiny SoundFont whose presets are looped sine waves of different pitches.

Note 60 of each preset sounds at 44100 / period Hz, so a test can tell from the
rendered audio which preset a synthesizer picked. No sampled material is used.
"""
import math
import struct
import sys

# (bank, program, period in samples at 44.1 kHz)
PRESETS = [
    (0, 0, 100), (0, 1, 80), (0, 48, 60), (8, 48, 50),
    (128, 0, 40), (128, 8, 30),
]


def chunk(tag, body):
    return tag + struct.pack("<I", len(body)) + body + (b"\0" if len(body) & 1 else b"")


def name(text):
    return text.encode("ascii").ljust(20, b"\0")


def soundfont(wide=None, zones=500):
    """wide: index of a preset with `zones` zones, each of an instrument with as many."""
    smpl = b""
    shdr = phdr = pbag = pgen = inst = ibag = igen = b""
    bags = 0
    for i, (bank, program, period) in enumerate(PRESETS):
        copies = zones if i == wide else 1
        start = len(smpl) // 2
        count = period * 20
        smpl += b"".join(struct.pack("<h", round(12000 * math.sin(2 * math.pi * n / period)))
                         for n in range(count)) + b"\0\0" * 46
        shdr += name(f"s{i}") + struct.pack("<IIIIIBbHH", start, start + count, start + period * 2,
                                            start + period * 18, 44100, 60, 0, 0, 1)
        phdr += name(f"p{bank}-{program}") + struct.pack("<HHHIII", program, bank, bags, 0, 0, 0)
        inst += name(f"i{i}") + struct.pack("<H", bags)
        for bag in range(bags, bags + copies):
            pbag += struct.pack("<HH", bag, 0)
            pgen += struct.pack("<HH", 41, i)          # instrument
            ibag += struct.pack("<HH", bag * 2, 0)
            igen += struct.pack("<HHHH", 54, 1, 53, i) # loop, sampleID
        bags += copies
    n = bags
    phdr += name("EOP") + struct.pack("<HHHIII", 0, 0, n, 0, 0, 0)
    pbag += struct.pack("<HH", n, 0)
    pgen += struct.pack("<HH", 0, 0)
    inst += name("EOI") + struct.pack("<H", n)
    ibag += struct.pack("<HH", n * 2, 0)
    igen += struct.pack("<HH", 0, 0)
    shdr += name("EOS") + struct.pack("<IIIIIBbHH", 0, 0, 0, 0, 0, 0, 0, 0, 0)
    mods = b"\0" * 10
    info = b"INFO" + chunk(b"ifil", struct.pack("<HH", 2, 1)) + chunk(b"isng", b"EMU8000\0") \
        + chunk(b"INAM", b"MPX68K test\0")
    pdta = b"pdta" + b"".join(chunk(t, b) for t, b in [
        (b"phdr", phdr), (b"pbag", pbag), (b"pmod", mods), (b"pgen", pgen), (b"inst", inst),
        (b"ibag", ibag), (b"imod", mods), (b"igen", igen), (b"shdr", shdr)])
    body = b"sfbk" + chunk(b"LIST", info) + chunk(b"LIST", b"sdta" + chunk(b"smpl", smpl)) + chunk(b"LIST", pdta)
    return chunk(b"RIFF", body)


if __name__ == "__main__":
    with open(sys.argv[1], "wb") as out:
        out.write(soundfont())
    with open(sys.argv[1] + ".wide", "wb") as out:
        out.write(soundfont(wide=1))
