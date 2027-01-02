# SPDX-License-Identifier: GPL-2.0-or-later
"""write multitone-dn2's desc.s: Multitone's descriptor (spec/identity.md 3.4), packed by its own conformance kit

    python3 -I mod.py MULTITONE_DIR MODDIR
"""
import pathlib
import sys

mt, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
sys.path.insert(0, str(mt / "conformance"))
from mtkit import identity as I  # noqa: E402

VERSION = "0.7.2"               # of the release this goes into
NUMBER = 7                      # in Multitone's registry (DWRK). mod.json has it too (MT_RX_NUMBER)
R = I.DeclaredRange
d = I.Descriptor(
    identity=I.Identity(NUMBER, I.pack_version(VERSION), "naturarum", "Digiwerk"),
    own_types=None,             # SAMPLER (5) and MULTI (6) lie in the block of dn2mk2: no numbers of its own yet
    types_run=frozenset(range(7)),
    opens=(I.Opens("naturarum", "Digiwerk", 0, I.pack_version(VERSION)),
           I.Opens("Elektron", "DN2", 0, I.pack_version("1.12"))),
    # what a build writes beside the OS's own store: guest-ok and the receiver Multitone's root and slots; this mod the stamps of saved projects (MTWS); sample-store the shared library
    # (DN2L, DN2X, DN2F), where its samples and its tables have entries like everybody's; wide-types 0.2 the two records of its machines (DN2W)
    ranges=(R(0x4D8000, 0x4D8000, "", "", "MTRO"), R(0x4DC000, 0x5D7FFF, "", "", "MTSL"), R(0x4D8001, 0x4D8082, "", "", "MTWS"), R(0x5D8000, 0x5EE7FF, "", "", "DN2W"),
            R(0x6F0000, 0x6F0700, "", "", "DN2X"),
            R(0x6FF800, 0x6FF80E, "", "", "DN2F"), R(0x700000, -1, "", "CEIL", "DN2L")))
blob = d.pack()
assert I.parse(blob) == d
(out / "desc.s").write_text(
    "| SPDX-License-Identifier: GPL-2.0-or-later\n| Multitone's descriptor (its spec/identity.md 3.4), written by mod.py\n"
    '\t.section .run, "ax"\n\t.balign 4\n\t.globl mtfw_desc\nmtfw_desc:\n'
    + "".join("\t.byte " + ",".join("0x%02x" % b for b in blob[i:i + 16]) + "\n" for i in range(0, len(blob), 16))
    + "\t.balign 4\n")
print("descriptor", len(blob), "bytes")
