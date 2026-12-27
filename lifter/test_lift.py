"""test_lift.py : _lift on this computer against the packages it stands in for (needs lz4 and numpy, and _lift built, see app/NOTES.md)"""
import os
import random
import struct
import sys

import lz4.block
import _lift

random.seed(5)
for n in range(600):
    kind = n % 3
    data = (os.urandom(random.randrange(3000)) if kind == 0 else bytes(random.choices(b"abc ", k=random.randrange(9000))) if kind == 1 else
            bytes([n % 256]) * random.randrange(70000))
    packed = lz4.block.compress(data, store_size=False)
    assert _lift.decompress(packed, len(data)) == data
    for bad in (packed[:-1], packed[:len(packed) // 2], os.urandom(len(packed))):   # an error or some bytes, never a crash
        try:
            assert len(_lift.decompress(bad, len(data))) == len(data)
        except ValueError:
            pass
sys.path[:0] = [os.path.join(sys.argv[1], "nx2")]
import adr_entries
for n in range(60):
    words = [random.choice((0x10000000, 0x90000000, 0x91000000, 0xB0000000, 0x30000000)) | random.getrandbits(24) & random.choice((0xFFFFFF, 0x3FF, 0xFFF))
             for _ in range(5000)]
    image = b"\0" * 4096 + struct.pack("<5000I", *words)
    base = 0x80000000
    meta = {"base": base, "modules": [{"segments": [{"name": ".text", "addr": base + 4096, "size": 12000}, {"name": ".data", "addr": base, "size": 4096},
                                                     {"name": ".text", "addr": base + 17000 // 4 * 4, "size": 7000}]}]}
    spans = sorted((base + 4096 + 4 * a, base + 4096 + 4 * (a + random.randrange(1, 90))) for a in (random.randrange(5000) for _ in range(random.choice((0, 5, 90)))))
    texts = [(s["addr"], s["addr"] + s["size"]) for s in meta["modules"][0]["segments"] if s["name"] == ".text"]
    want = adr_entries.code_address_refs(image, meta, spans=spans)
    assert set(_lift.code_addresses(image, base, texts, spans, 4)) == want, n
print("all the same; the last search found", len(want))
