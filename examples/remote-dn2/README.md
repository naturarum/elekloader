# remote-dn2: the Digitone's screen and keys on a computer

Over USB MIDI a computer reads the screen, presses the keys and turns the knobs, while the user has switched that on. It is the remote control of w0ts' firmware Wishes: the same
row in the same menu, the same messages, and the same things allowed.

**On a Digitone II** (2 January 2027) a script read the screen, pressed keys and turned a knob through a whole session in a test build of 0.7.2. Switching the row by hand, and that
everything is refused while it is off, has run in an emulator only.

## The setting

SETTINGS > SYSTEM > USB CONFIG > **REMOTE CONTROL**, the last row, with the box of the rows above it. YES switches it, a turn to the right is on, to the left off.

- **It comes off**, and stays as it was set over a power-off. (In Wishes it comes on.) A FACTORY RESET from the start-up menu switches it off.
- **Off**, a computer gets three answers: which build this is, a short state (the time, which keys are down, the tracks' machines), and ARM's stop and status. SCREEN, KEY and ARM's
  asking are refused with status 7. A key that the computer still holds is let go at once.
- **On**, any program on the computer that may use MIDI can read the screen and take the keys. The Digitone asks nothing.

It is bit 1 of Digiwerk's settings byte (0x405CE943; bit 0 is `arp-modes`' ARP OFS IN SCALE). A change writes the four bytes from 0x405CE940 through the OS's settings writer, as
`arp-modes` does: `D`, `W`, 1 and this byte.

## The keys

A program asks for a number (ARM) and sends it back; from then on it has the keys. **The whole screen is inverted for as long**, so the user sees it. The pictures the computer
reads are not. It ends 120 seconds after the program's last KEY or ARM, when the program says so, and when the setting is switched off. Every key that was sent is let go then, and no key is held
longer than the message said, 10 seconds at most. The user's own keys work all the time.

- **SETTINGS, and with FUNC everything but the page keys, the arrows, PLAY, STOP, PAGE and the knobs' push** (save, copy, clear and paste are among the rest) are refused, unless the program has asked for them
  too, with a 1 in ARM's last byte. That guards against a mistake in a program, not against a program.
- **Everything else does what the key does.** YES confirms whatever is on the screen: loading, overwriting, deleting, formatting the +Drive and an OS upgrade among them.
- The panel sends its keys by eights, always all eight at once, and the OS keeps only the last state. So when the user presses or lets go of any key in the same eight (keys 1 to 8, 9 to 16, ...
  of KEY below) as one that the computer is holding, the computer's key goes up.

## With `multitone-dn2` in the build

**Started from one of Multitone's slots, the row is one setting for every firmware in the slots that knows it**: switched on in Wishes, it is on in Digiwerk, and the other way round.
It is a sector of Multitone's own (0x4D80D0; `spec/remote-control.md` in the kit). Until somebody has used the row in one of them it is not set, and Digiwerk's own setting counts: off.
A turn of the row to the value it shows already sets it too. A FACTORY RESET makes it not set again, and Digiwerk's own off. Flashed as the OS, or without `multitone-dn2` in the build, only Digiwerk's own counts.

Its RESTART over USB is taken only while REMOTE CONTROL is on, as in Wishes (`rm_remote`, a word with a function's address, is what it asks). One that still waits when the setting is switched off
does not come. Everything else it does over USB, an install, an erase and unlocking among it, does not look at the setting, in Wishes neither: its README says so.

## Messages

`F0 00 20 3C 7D 01 <packed: u16 number, u8 command, arguments> F7`, answered with the same number, command | 0x80, a status and data. Seven bytes are packed into
eight: the top bits first, the first byte's in bit 6. Numbers are big-endian. USB only, not DIN.

| Command | Arguments | Answer |
|---|---|---|
| 33 INFO | | `DTB1`, u16 1, u16 0x0112, u32 which commands there are, 0, 128, 64, 8, name (16), u32 30, u8 setting on |
| 38 STATE | | u32 audio frames, u32 ticks, u32 30, u8 a program has the keys, u8 ARM's last byte, u16 seconds left, u64 keys held by the computer, u8 waiting, the panel's 7 bytes, the 16 tracks' machines, 32 of 0, u32 and u32 the addresses of the two frames, u8 the screen is inverted |
| 40 SCREEN | u8 1: the frame being drawn, 2: take a new one; u8 part 0 to 7, or 255 | part, 8, tries, u8 whole, u32 count, u32 FNV-1a of all 1,024 bytes, 128 bytes |
| 41 ARM | 0 ask; 1 `ARM!` u32 number u8 1 for SETTINGS and every key with FUNC too, else 0; 2 stop; 3 status | (0: u32 number) u8 a program has the keys, u8 that last byte, u32 120 |
| 42 KEY | u8 how many (16 at most), each: u8 1 press, 2 turn, 3 let go; u8 key 1 to 54 or knob 0 to 8; u16 in how many ms; u16 for how many ms, or steps | u8 taken, u8 places left |

Status: 0 good, 2 arguments or a command that is not here, 3 KEY without ARM, 4 refused, 5 the queue is full, 7 the setting is off. A screen byte is 8 pixels of a column: pixel (x, y), y from
the top, is bit y mod 8 of byte 8x + 7 - y / 8.

Of the test channel in Wishes this has what its command line tool needs for the screen and the keys. Its counters, trace, switches, memory reads and profiler are not here.

## Building

    python3 -m elekloader.sdk.build examples/remote-dn2 --stock STOCK.syx

It needs `core`. Nothing else in the build has to know of it: the row goes in behind `usb-multi`'s.

The files here are MIT (Copyright (c) 2026 w0ts).
