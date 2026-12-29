Zeal60
======

`keyboards/wilba_tech/zeal60` is a QMK keymap for the ZealPC Zeal60. QMK and the compiler are pinned in `flake.lock`.

```
nix build
```

`nix run .#flash` builds it, waits for the bootloader and flashes the board.

The firmware is `result/zeal60.hex`. `via-backup-2026-12-22.json` is the layout read off the board before the first flash.

The keys are dark apart from the ripples. A held key keeps sending them. Holding A or ; lights the keys on that layer: cyan moves the cursor, pink is media, white is lights and mode switches. Ripples are red in game mode, and the Caps Word key is white while it is on. This all belongs to the desktop ripple effect.

Two more effects follow it, both with the same layer and Caps Word lights. Each key press adds a live cell, and the board goes dark 20 seconds after the last one.

- Creeps: three colors that eat each other. Pink eats cyan, cyan eats blue, blue eats pink. A creep with no prey beside it for 8 ticks starves, and one that just ate waits 3 ticks before attacking.
- Conway: the original Game of Life rules in one color. The edges wrap, and a pressed key stays alive for 4 ticks.

Hold A or ; and press Z for lights on/off, X for the next effect, C and V for dimmer and brighter.

VIA's own Zeal60 definition is for the old lighting. Load `keyboards/wilba_tech/zeal60/via.json` in VIA's Design tab for the lighting controls.

`nix run .#color-sync` copies the Caelestia colors to the board. `nixosModules.default` runs it at login and lets the logged-in user reach the board without sudo.

The same command collects key counts, once an hour, into `~/.local/state/zeal60/key-counts.json`: presses per key (row,column) on layers 0 and 1, and how often each home row key was held as a modifier or layer. Only totals are kept there, and game mode is not counted. The board hands counts over at most once an hour, so nothing can poll them to read what is typed. Unplugging the board loses the counts since the last hand-over.

The hand-over also fills one small file per day in `~/.local/state/zeal60/timing/`, for tuning the keys that do one thing on tap and another on hold:

- How long each one is tapped, how far it overlaps the next key, and how long it is held before the next key, in steps of 32 ms.
- How often a pair of keys is followed by Backspace or Ctrl+Z.
- Misfires, with exact timings: a pair typed as letters and then repeated as a shortcut, or the reverse, within 4 seconds. Each names the two keys and the day, nothing around them. The board keeps the first 14 each hour and counts the rest.

VIA edits live on the board only; copy them into `keymap.c` to keep them. Flashing a build from a different day resets the board to `keymap.c`. Two builds from the same day do not.

`nix flake check` runs the built firmware in a simulator with a fake key matrix, light chips and USB host. It fails if a key press is missed, takes over 9 ms to reach the computer, or goes unread for over 3 ms. It also fails if the lights are still on when the board goes to sleep, or if a home row or left Shift chord types the wrong thing. It also plays a few misfires and checks the log that comes back.

To compare two builds, run each through `nix run .#rig -- FIRMWARE.elf keys 1 - OUT.log` and diff the logs: they hold every report sent for each key and 150 chords. The `type` scenario with a file name in place of `-` saves a cycle profile, which `bench/profile.py` breaks down by function inside `nix develop`.

The rest of this repo is the older Let's Split firmware.

Keeb
======

This readme and most of the code are from https://github.com/ahtn/tmk_keyboard/

Split keyboard firmware for Arduino Pro Micro or other ATmega32u4
based boards.

## Build Guide

A build guide for putting together the Keeb can be found here: [An Overly Verbose Guide to Building a Let's Split Keyboard](https://github.com/nicinabox/lets-split-guide)

There is additional information there about flashing and adding RGB underglow.

A build guide for putting together the sockets version can be found here: *Guide will be made and linked here when the PCBs have been received and tested*

## First Time Setup

Download or clone the `qmk_firmware` repo and navigate to its top level directory. Download and add this repo to 'qmk_firmware/keyboards/'. Once your build environment is setup, you'll be able to generate the default .hex using:

```
$ make keeb/custom:custom:flash
```

You will see a lot of output and if everything worked correctly you will see a completion message.

For more information on customizing keymaps, take a look at the primary documentation for [Customizing Your Keymap](/docs/faq_keymap.md) in the main readme.md.

Features
--------

For the full Quantum Mechanical Keyboard feature list, see [the parent readme.md](/readme.md).

Some features supported by the firmware:

* Either half can connect to the computer via USB, or both halves can be used
  independently.
* You only need 3 wires to connect the two halves. Two for VCC and GND and one
  for serial communication.
* Optional support for I2C connection between the two halves if for some
  reason you require a faster connection between the two halves. Note this
  requires an extra wire between halves and pull-up resistors on the data lines.

Required Hardware
-----------------

Apart from diodes and key switches for the keyboard matrix in each half, you
will need:

* 2 Arduino Pro Micros. You can find these on AliExpress for ≈3.50USD each.
* 2 TRRS sockets and 1 TRRS cable, or 2 TRS sockets and 1 TRS cable

Alternatively, you can use any sort of cable and socket that has at least 3
wires. If you want to use I2C to communicate between halves, you will need a
cable with at least 4 wires and 2x 4.7kΩ pull-up resistors

Optional Hardware
-----------------

A speaker can be hooked-up to either side to the `5` (`C6`) pin and `GND`, and turned on via `AUDIO_ENABLE`.

Wiring
------

The 3 wires of the TRS/TRRS cable need to connect GND, VCC, and digital pin 3 (i.e.
PD0 on the ATmega32u4) between the two Pro Micros.

Next, wire your key matrix to any of the remaining 17 IO pins of the pro micro
and modify the `matrix.c` accordingly.

The wiring for serial:

![serial wiring](https://i.imgur.com/C3D1GAQ.png)

The wiring for i2c:

![i2c wiring](https://i.imgur.com/Hbzhc6E.png)

The pull-up resistors may be placed on either half. It is also possible
to use 4 resistors and have the pull-ups in both halves, but this is
unnecessary in simple use cases.

You can change your configuration between serial and i2c by modifying your `config.h` file.

Notes on Software Configuration
-------------------------------

Configuring the firmware is similar to any other QMK project. One thing
to note is that `MATRIX_ROWS` in `config.h` is the total number of rows between
the two halves, i.e. if your split keyboard has 4 rows in each half, then use
`MATRIX_ROWS=8`.

Also, the current implementation assumes a maximum of 8 columns, but it would
not be very difficult to adapt it to support more if required.

Flashing
-------
From the top level `qmk_firmware` directory run `make KEYBOARD:KEYMAP:avrdude` for automatic serial port resolution and flashing.
Example: `make keeb/custom:custom:flash`


Choosing which board to plug the USB cable into (choosing Master)
--------
Because the two boards are identical, the firmware has logic to differentiate the left and right board.

It uses two strategies to figure things out: looking at the EEPROM (memory on the chip) or looking if the current board has the usb cable.

The EEPROM approach requires additional setup (flashing the eeprom) but allows you to swap the usb cable to either side.

The USB cable approach is easier to setup and if you just want the usb cable on the left board, you do not need to do anything extra.

### Setting the left hand as master
If you always plug the usb cable into the left board, nothing extra is needed as this is the default. Comment out `EE_HANDS` and comment out `I2C_MASTER_RIGHT` or `MASTER_RIGHT` if for some reason it was set.

### Setting the right hand as master
If you always plug the usb cable into the right board, add an extra flag to your `config.h`
```
 #define MASTER_RIGHT
```

### Setting EE_hands to use either hands as master
If you define `EE_HANDS` in your `config.h`, you will need to set the
EEPROM for the left and right halves.

The EEPROM is used to store whether the
half is left handed or right handed. This makes it so that the same firmware
file will run on both hands instead of having to flash left and right handed
versions of the firmware to each half. To flash the EEPROM file for the left
half run:
```
avrdude -p atmega32u4 -P $(COM_PORT) -c avr109 -U eeprom:w:"./quantum/split_common/eeprom-lefthand.eep"
// or the equivalent in dfu-programmer

```
and similarly for right half
```
avrdude -p atmega32u4 -P $(COM_PORT) -c avr109 -U eeprom:w:"./quantum/split_common/eeprom-righthand.eep"
// or the equivalent in dfu-programmer
```

NOTE: replace `$(COM_PORT)` with the port of your device (e.g. `/dev/ttyACM0`)

After you have flashed the EEPROM, you then need to set `EE_HANDS` in your config.h, rebuild the hex files and reflash.

Note that you need to program both halves, but you have the option of using
different keymaps for each half. You could program the left half with a QWERTY
layout and the right half with a Colemak layout using bootmagic's default layout option.
Then if you connect the left half to a computer by USB the keyboard will use QWERTY and Colemak when the
right half is connected.


Notes on Using Pro Micro 3.3V
-----------------------------

Do update the `F_CPU` parameter in `rules.mk` to `8000000` which reflects
the frequency on the 3.3V board.

Also, if the slave board is producing weird characters in certain columns,
update the following line in `matrix.c` to the following:

```
// _delay_us(30);  // without this wait read unstable value.
_delay_us(300);  // without this wait read unstable value.
```
