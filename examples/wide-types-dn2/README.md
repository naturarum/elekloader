# wide-types-dn2

SAMPLER and MULTI stored under numbers that no other firmware uses, instead of Digiwerk's 5 and 6, which are still read. Digitone II OS 1.12, for Digiwerk's builds.

**Not in a release before one with wide-types 0.1 is out.** 0.1 reads these numbers and does not write them. In a Digiwerk without it (0.7.2 and older)
the SAMPLER and MULTI tracks stored by this mod are FM TONE, and a save there makes that permanent. That goes for the working project too, also if nobody pressed SAVE, for
copies on another Digitone and for sounds and kits sent as SysEx. The way back: with 0.1, open each project and SAVE PROJECT; then load the saved one in the older Digiwerk.

A stored sound names its machine in one byte, and several firmwares use 5 and 6 for machines of their own. Multitone's *wide types* give each
firmware a range: the byte is 0x80 or more, and a small record of the sound says which firmware's machine it is (`spec/envelope.md` 3.1 in
[w0ts/multitone](https://github.com/w0ts/multitone)). Digiwerk's are owner 7, machine 0 (SAMPLER) and machine 1 (MULTI).

**What it does**

- **Loading** (0x400DD412, in the OS's sound loader): a new number becomes 5 or 6 in memory, and everything after that is as before. So do the old ones.
- **Saving** (0x400DD8B8, in the OS's sound saver): 5 and 6 become the new number and a 14-byte link to the record, in seven words that the OS leaves zero. So
  for projects, their kits and pool, the working project, and sounds and kits sent as SysEx.
- **Presets and kits saved on their own keep 5 and 6:** sample-store keeps the sample's own marks in the same seven words, and they must travel with
  the sound.
  A preset record that comes in by SysEx with a new number is put on the +Drive with the old one (0x4012EF58).
- **The two records** are put on the +Drive once, for other firmwares to look up: two sectors in 0x5D8000 to 0x5EE7FF, soon after a sound was saved with one of our machines
  or loaded with a new number. Digiwerk does not need them, so a project from another Digitone keeps its machines, as long as no other firmware added fields to those sounds.
- Fields that another firmware put in a sound's record are not kept by a save; without this mod they are not kept either.
- A wide type that is not Digiwerk's, or whose record is not found, is FM TONE, as without this mod. A save makes that permanent.

**Files.** `types.c` and `hooks.s` are ours. `kit/` holds seven files of Multitone's firmware kit (cb613ab), unchanged, under its MIT option (`kit/LICENSE.kit`).

**Tests.** dn2-cfw's `scripts/wide_unit.py`, in the emulator. On a Digitone II (2 January 2027) a SAMPLER and a MULTI
with the new numbers in the working project opened as they were; they had no samples in their slots.
