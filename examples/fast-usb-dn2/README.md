# fast-usb-dn2: samples over USB blocks instead of SysEx

**On by itself once it is in the build. On a unit it has run in one test build, driven by a script, not yet with the page** ("What is tested" below). Needs the `sample-store` beside it, the one
with `fastusb.c`.

With this mod the Digitone can show up as USB MIDI plus one USB channel for raw data. The Sample Library page then sends a
sample's frames over that with WebUSB instead of in SysEx messages. It does so by itself. Without WebUSB (Safari, Firefox),
without this mod and after any error it sends SysEx, without a question. Measured on a unit with a script instead of the page: 10 MB in
4.1 seconds, 2.4 MB a second, against 0.16 as SysEx.

**Why it is on by itself.** Nobody has to know about it or find a setting, and it never stands in the way: any refusal or error
means SysEx, as before. What it costs is the moment without MIDI below, and that is the reason to leave the mod out.

**One click, once a browser.** A browser gives a page a USB device only after the user has clicked and chosen it. So the page has
a button, "Allow fast USB": the Digitone leaves the USB for a moment, the browser's window opens, choose the Digitone and press
Connect there. Until then samples go by SysEx. After that the button is gone and nothing is asked again.

**The first sample takes the Digitone off the USB and back.** That is a moment without its MIDI ports, for every program that uses
them, a DAW too; some have to open the port again. It happens again when the Digitone goes back to its own mode. While USB audio or
Overbridge streams the switch is refused, and samples go by SysEx.

## What it does

1. Before the first sample the page asks for the fast mode (SysEx message 44). The Digitone leaves the USB for a
   moment and comes back with it.
2. PUT opens the sample, as always. Message 45 says that its frames come over the channel.
3. They come in blocks of 64 KiB, each with a header and two sums. The mod checks them and hands each block to
   `sample-store`'s loader, which writes it as it writes a WRITE's piece.
4. END, as always: count, sum and CRC, then the entry, the journal and the shared library.

When something goes wrong (cable, page closed, a damaged block, a card error) the sample stays open with the blocks that are
whole, and the page goes on from there with WRITE. It then stays with SysEx until the Digitone is connected again.

The mode in USB CONFIG is never changed. The Digitone goes back to it when nothing has been sent for
20 seconds, when the page is closed, when the cable is pulled, when a mode is chosen by hand, at power-off, and three minutes after
the last time somebody asked for the mode's state (message 44, READ). The page asks once a minute from the switch there to the
switch back, also while it sends by SysEx and while the browser's window is open. WRITE and STATUS do not count.

**Leaving the USB.** The OS takes a USB mode down while the controller may still have something to send, and then waits for the controller
without a limit. On a Digitone II with another firmware that uses this same code we measured what that can do (31 December 2026): of 71 restarts
that left the USB with its endpoints still on, 9 left the Digitone without USB until its power was cut; of 39 that emptied the endpoints and
switched them off first, none did, and the next one without that failed again. Why it happens is not known. So this mod empties the endpoints
and switches them off before every switch of its own, and seven places in the OS's USB code do the same for the OS's own ways out: a cable
pulled, the computer asleep, a mode chosen by hand. They are in `mod.json`, and `kit/usbleave.S` explains each. No wait there is longer than a
few milliseconds. Measured on Digiwerk on 1 January 2027: the OS's restart and this mod's own switches, without a loss. Not measured: the cable
pulled, the computer asleep, a mode chosen by hand.

**When nothing moves.** A transfer whose computer is silent for 10 seconds ends. The time a whole block waits for the mod's own task does not
count: that task is below the screen's, and a screen that draws without a pause keeps it waiting. 0.7.2's screensaver did so on a unit, for up to
12 seconds. If the task does not run for 60 seconds the transfer ends too, so nothing can hold the mode for good.

**If the USB controller does not let go of the channel** after a transfer that broke off, the mod stops waiting after a millisecond and takes
no more blocks. Samples by SysEx go on. A moment later the Digitone leaves the USB and comes back, with the controller reset, at most three
times in a row; after that the channel can be used again.

When the button has to be pressed a second time ("Choose the Digitone") and nobody does for two minutes, it goes back too.

Two pages at once: only the page that switched the Digitone sends it back. The other one uses the mode while it is there; when the
first has the channel open, it sends by SysEx.

## In the build, and leaving it out

This folder in the list of mods is all it takes (dn2-cfw: `scripts/fu_build.py` makes the mods, `FU01` in `scripts/pack_build.py` is 0.7.2 with it).

To leave it out, take this one mod off the list. Nothing else changes: `sample-store` imports its names weakly, answers messages
44 and 45 as it answers any message it does not know, and does what it did before. It keeps 1.6 KB of code that then never runs.

The six files in `kit/` are copies from Multitone's firmware kit (`kit/csrc/mtusb` at commit cb613ab), not changed. Nothing else of Multitone is needed, and nothing of Multitone has to be on
the Digitone.

## What it takes

| | |
|---|---|
| Code | 7.4 KB here, 1.6 KB more in `sample-store` |
| RAM | 0.5 KB, and 140 KB of buffers at 0x47120000 to 0x47143000. **Keep that range free**: it is in `sample-store`'s region, and nothing else may be put there |
| Unpacking gap | 6,947 bytes left with all mods of 0.7.2 and this one; 10,373 in 0.7.2 itself. `elekloader.patch` prints it ("min gap") |
| The OS's receive buffer | 99,372 bytes left; 105,230 in 0.7.2 itself |
| OS | eleven places in the USB code (`mod.json`), `ev_tick`, one task made at the first transfer |

## What to try on a unit

1. "Allow fast USB" in Chrome, on a Mac and on Windows: the browser's window lists the Digitone, and after a restart of the browser
   nothing is asked again. The switch there and back: MIDI works before, during and after.
2. A short and a long sample over the channel; play both; the page's reading back says they are right.
3. Pull the cable in the middle of a long sample; connect again; the page goes on or starts over.
4. Close the page in the middle; after three minutes at most the Digitone is in its own USB mode again.
5. Turn knobs and play the sequencer while a long sample comes: no late notes, no stuck screen.
6. USB audio or Overbridge running: no switch, and samples go by SysEx.

## The brick checker

`tools/brickcheck` refuses a build with this mod: check 7 finds the word 0x04020002, which looks like a command for the flash chip's bus. Here it is
data: four bytes in the middle of the USB interface's descriptor (`OURS` in `kit/usbxfer.c`: interface number 2, no alternate, two endpoints). The other checks do not mind it.

## Not known yet

- How the browser clears a stalled endpoint.
- What it costs while the sequencer runs.
- The USB ID, 0x1935:0x5758, is the kit's prototype. It has Elektron's vendor number and should change before a release.
  A free one, 0x1209:0x5758, is requested from pid.codes (their pull request 1523). Once it is granted, `XF_VID` in the kit's
  `usbxfer.c` and `IDS` in the page's `drivefast.js` change together, and every browser asks once more.
- Reading samples back over the channel is not there.

## What is tested, and what is not

Tested in an emulator or in Node (dn2-cfw):

- `scripts/fu_build.py`, then `scripts/fast_unit.py`: the mod's real code with `sample-store`'s. The switch and its lease, whole
  samples, a screen that leaves the mod's task no time, damaged blocks, a cable pulled after every step, the +Drive refusing, a controller that does not let go, the OS's own ways out of a mode with such a
  controller (0.7.2's never come back), a power cut, and a build without the mod.
- `tools/patcher/web/test_drivefast.mjs`: the page against a stand-in for the Digitone. There and back, every way to fail, the button,
  two pages at once.
- `tools/patcher/web/test_drivefast_unit.mjs`: the page's code against the mod's.

Tested on a Digitone II on 1 January 2027, by a script in place of the page, with a test build that also had Multitone's restart and still had the kit's
earlier limit of 10 seconds: 51 samples of 144 KB and three of 10 MB, read back whole; the switch there and back; 72 restarts, 39 of them out of the fast mode.

Not tested: everything under "Not known yet", a real browser with a real Digitone, and the sound engine playing meanwhile.

## Whose it is

These files are GPL-2.0-or-later. The USB code is from [Multitone](https://github.com/w0ts/multitone), `kit/csrc/mtusb`, used
under its MIT option (`kit/LICENSE.kit`). Questions: an issue there, or w0ts.
