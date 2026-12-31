# multitone-dn2: Digiwerk in a Multitone slot

[Multitone](https://github.com/w0ts/multitone) keeps several firmwares on one Digitone II and starts the one you pick.
0.7.2 already runs from one of its slots and reports a good start (`guest-ok-dn2`). This mod adds what is missing: the
build says what it is, Multitone's page can talk to it while it runs, and a project of another firmware does not open unasked.

**On a Digitone II** (1 January 2027) a test build of 0.7.2 with this mod and fast USB started from a slot of Multitone 1.3.0 and was restarted over USB 72 times.
The USB came back every time. On 2 January 2027 a later test build met a project that Wishes had saved: both questions came, it opened read-only, and SAVE onto it
was refused, also after a restart. Everything else below has run in an emulator only.

## What it does

- Carries Multitone's descriptor (`desc.s`): name, version, the machines it runs, the parts of the +Drive it writes.
- Answers Multitone's page over USB (`F0 00 20 3C 7D 03`): which firmware runs, which slot, pick another one, install
  into a slot, lock projects, restart. Before a restart it writes the working project, as a power-off does. When the
  +Drive refuses that, it does not restart.
- A restart waits for `guest-ok`. Multitone counts a start that was never reported as failed. So a restart that is asked for in the first
  half minute happens once the start has been reported. If the sound engine has stopped, it never happens: use the power switch.
- A restart waits for a SAVE that is under way, and for the save the OS makes by itself some time later. After 5 seconds of that the request is
  dropped: ask again.

- Asks before a project of another firmware opens (`project.c`; the code and the texts are the kit's):
  - A LOAD from a slot: "MADE WITH WISHES 2.2 / OPEN READ-ONLY? Y/N". NO, or a window that closes without an answer, opens nothing and writes nothing. YES opens it, and that slot is
    write-protected, after a power-off too: SAVE is refused, SAVE AS to another slot works.
  - The working project at power-on: it is held and the OS starts with an empty one. "LOAD A PROJECT / START NEW (DROPS IT)" decides. Until then the
    power-off write is off. The OS itself writes its empty project into its temp area (0x50000).
- Stamps the projects saved here, so that the other firmwares ask too.

**Why.** Saved by Digiwerk, a project of Wishes loses its machines above 6 (they become 0), 14 bytes of every sound and what Wishes keeps in the
kits' bytes 0x28B0 to 0x29FF, where Digiwerk has its slots. So such a project opens read-only.

**What it writes to the +Drive.** By itself: the stamps, one sector for the working project, one for each project slot and one for the OS's temporary project (0x4D8001 to 0x4D8082), with
or without Multitone on the unit. The projects are written by the OS's own code, as before. Only when the page asks: Multitone's record of the picked slot (0x4D8000), a log of
installs and removals (0x4D80E0), a request to erase (0x4D80F0; Multitone carries it out at the next power-on, not this mod, and nobody is asked on the device), the slots with their
notes (0x4DC000 to 0x5D7FFF), the OS's bitmap of what is write-protected (0x800, by the OS's own code), and before a restart the working project.

**What the question does not catch:** a project without a stamp, one whose stamp or first sector cannot be read in four tries, a SAVE AS onto another
firmware's slot, and a single sound or kit. After a power-off only the slot of the working project is read-only again. An old stamp can make it ask about your own
working project (the stamp names the place, not the project).

Flashed, without Multitone, it answers the page too, and restarts at once.

## Building

    git submodule update --init examples/multitone-dn2/multitone
    python3 -m elekloader.sdk.build examples/multitone-dn2 --stock STOCK.syx

It needs `core` and `guest-ok`. For a new release, change `VERSION` in `mod.py` and write `desc.s` again:
`python3 -I mod.py multitone .` in this folder.

The files in `multitone/` are Multitone's, used unchanged under their MIT licence; the files here are GPL-2.0-or-later. `member.c` compiles
them as one unit, so that what Digiwerk never calls is left out.

## Open

1. **The number.** Multitone's registry keeps 7 (`DWRK`) for Digiwerk. It is a proposal until Digiwerk's author agrees.
2. **Machine numbers.** SAMPLER (5) and MULTI (6) are other machines in dn2mk2 and Wishes. The descriptor says that Digiwerk runs 0 to 6 and
   has no numbers of its own.
3. **Who may do all this.** Any program on the computer can ask over USB for an install, an erase, an unlock or a restart (`MT_RX_REMOTE=0` in `mod.json` refuses
   the restart only). Other firmwares have a setting for the restart.
4. **A pick in the moment of the report.** `guest-ok` and a pick from the page both change 0x4D8000. If they meet, one of the two can be lost. By reading, not seen.
