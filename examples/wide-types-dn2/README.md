# wide-types-dn2

SAMPLER and MULTI under numbers that no other firmware uses, read beside Digiwerk's 5 and 6. Digitone II OS 1.12, for Digiwerk's builds.

A stored sound names its machine in one byte, and several firmwares use 5 and 6 for machines of their own. Multitone's *wide types* give each
firmware a range: the byte is 0x80 or more, and a small record of the sound says which firmware's machine it is (`spec/envelope.md` 3.1 in
[w0ts/multitone](https://github.com/w0ts/multitone)). Digiwerk's are owner 7, machine 0 (SAMPLER) and machine 1 (MULTI).

**What it does.** One hook in the OS's sound loader (0x400DD412), so for projects, kits, presets, the pool and sounds sent as SysEx. A new number becomes 5 or 6 in
memory, and everything after that is as before.

- **Saving is unchanged:** it writes 5 and 6. A track that came in with a new number keeps its machine and is saved with the old one.
  SAVE KIT and SAVE PATTERN rewrite only their part of a project; the rest keeps its new numbers until SAVE PROJECT.
- **A preset record that comes in by SysEx** with a new number is put on the +Drive with the old one (0x4012EF58, in the OS's routine that writes it).
- Fields that another firmware put in the same record are not kept by that save; without this mod they are not kept either.
- A wide type that is not Digiwerk's, or whose record is not found, is FM TONE, as without this mod. A save makes that permanent.
- A record with nothing but the type needs no +Drive: its link is always the same and is known here. Any other is read from its place on the +Drive
  (0x5D8000 to 0x5EE7FF). This mod writes nothing there.

**Going back to 0.7.2** with a project that wide-types 0.2 saved: open it here, SAVE PROJECT, for each project; then load the saved one in 0.7.2. The working project that
comes up at power-on can still have new numbers.

**Files.** `types.c` and `hooks.s` are ours. `kit/` holds seven files of Multitone's firmware kit (cb613ab), unchanged, under its MIT option (`kit/LICENSE.kit`).

**Tests.** dn2-cfw's `scripts/wide_unit.py`, in the emulator. On a Digitone II (2 January 2027) a SAMPLER and a MULTI
with the new numbers in the working project opened as they were; they had no samples in their slots.
