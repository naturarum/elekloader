| SPDX-License-Identifier: GPL-2.0-or-later
| build-name (Digitone II OS 1.12): the build's own name and its release, for the mods that show or tell it. They used to come from the
| container's version field; since Digiwerk runs from Multitone's slots that field says 1.12, as Elektron's does. dn2-cfw's
| scripts/pack_build.py writes the words into mod.json's defsym for each build; as they stand here the name is empty, and whoever asks
| for it goes on as before (the header's field, boot-mark's own number).
	.section .run, "ax"
	.balign 4
	.globl dw_build, dw_release
dw_build:	.long NAME0, 0          | four characters, then 0
dw_release:	.long REL0, REL1, 0     | up to eight, then 0
