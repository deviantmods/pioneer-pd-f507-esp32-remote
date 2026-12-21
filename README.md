# CD Changer phone remote (Pioneer PD-F507)

ESP32 firmware that drives a Pioneer PD-F507 file-type CD changer through
its rear **CONTROL** jack, with one NPN transistor. It serves a web page on
your Wi-Fi with:

- the 25 slots, each with an album name you can edit (✎);
- tap a slot to load and play that disc;
- ⏮ ▶ ❚❚ ■ ⏭ transport buttons, and a power button (top right) that
  toggles the player between on and standby;
- album covers and track lists (from MusicBrainz): tap ♫ on a disc to see
  its tracks, and tap a track to play it;
- a setup screen to test each command, change codes, back up names,
  update the firmware over Wi-Fi, and read the board's recent log.

**New here? Start with the step-by-step [build guide](docs/TUTORIAL.md).**
This README is the reference: wiring options, scripts, API.

Open the board's address (for example `http://192.168.1.50/`; a fixed
address is recommended, see below) on your phone and use "Add to Home
Screen" to make it open like an app.
`http://cdchanger.local/` also works on computers and iPhones, but many
Android phones can't open `.local` names.

No original remote is needed. The command codes are built in: Pioneer CD
address `0xA2`. Nine independent sources agree on every button: LIRC files
for the CU-PD038, 045, 052, 069 (a file-type changer remote), 085, 089
and 096 remotes and the PD-F1007, plus the IRDB "Pioneer CD Jukebox"
table. The default signal timing is the average of seven real Pioneer
remotes. See the design doc for the table.

**Confirmed on a real PD-F507 (2026-12-01):** power on/standby (it wakes
the player from standby), play, pause, stop, next/previous track, and
choosing a disc from the slot list. That was with the 2N5551 transistor
wiring and the default Pioneer timing.

Design: [docs/superpowers/specs/2026-12-01-pd-f507-phone-remote-design.md](docs/superpowers/specs/2026-12-01-pd-f507-phone-remote-design.md)

## Parts

- ESP32 dev board (this build: classic ESP32, CH340 USB, 4 MB flash)
- **Either** an NPN transistor (2N5551) and a 1 kΩ resistor (default),
  **or** a BSS138 level-shifter module
- 3.5 mm **mono** plug lead (or wire straight to the jack inside the player)
- Power: a plain two-pin USB charger, or the player's own 5 V (see below)

## Wiring

Choose the matching option in menuconfig under **CD Changer → Wiring to
the CONTROL jack** (the default is the transistor).

### Option A: NPN transistor (2N5551 + 1 kΩ), the default; send only

| From | To |
|---|---|
| ESP32 GPIO 4 | 1 kΩ → 2N5551 **base** |
| 2N5551 **emitter** | ESP32 GND |
| 2N5551 **collector** | CONTROL line (plug **tip**) |
| ESP32 GND | plug **sleeve** (player ground) |

The 2N5551 pins, flat face toward you and legs down, are usually
**E B C** from left to right. Check the datasheet for your part.

The transistor can only pull the line low, never drive it high. The
player's own 240 kΩ pull-up holds the line high at rest. The firmware
inverts its output for this (GPIO high = line low). The pin can't see
the line, so the board can't check whether the line is free, can't
show "last heard", and can't follow a remote. To get listening back,
wire 100 kΩ from the line to a spare GPIO; that needs a small firmware
change.

### Option B: BSS138 level shifter; send and listen

| From | To |
|---|---|
| ESP32 3V3 | shifter LV |
| ESP32 5V / VIN (USB 5 V) | shifter HV |
| ESP32 GND | shifter GND (both sides) |
| ESP32 GPIO 4 | shifter LV1 |
| shifter HV1 | plug **tip** |
| ESP32 GND | plug **sleeve** |

Either way, use **CONTROL OUT**, not CONTROL IN. A plug in CONTROL IN cuts
off the player's front IR sensor. CONTROL OUT leaves it working, so a
remote you buy later still works.

The ESP32 only ever pulls the line low (open-drain through the shifter),
so it can't fight the player or put 5 V on an ESP32 pin. Schematic of the
player's jacks: [docs/reference/sr-jacks-schematic.png](docs/reference/sr-jacks-schematic.png).

### Powering the ESP32 from the player

The mother board (schematic p.15) has a regulated 5 V rail, **V+5V**,
from **IC21 (PQ05RR12)**, a 1 A low-dropout regulator. It is fed from the
unregulated **V+B** rail (bridge D11–D14, C25 3300 µF, roughly 8–12 V).
The transformer has no power switch, so V+5V is on whenever the player
is plugged in, even in standby. The microcontroller runs from it too
(VM5, through L351).

The easiest tap is next to the CONTROL jacks. The line's pull-up R391
(240 kΩ) and clamp diode D393 both connect to V+5V there, so 5 V, ground
and the CONTROL line are within a couple of centimetres.

- **Unplug the player first.** The mains wiring to the transformer is
  inside.
- Take **GND** from the power ground (e.g. IC21's GND pin), not the
  chassis ground (GNDS). Check with a meter that GND and GNDS are
  connected.
- Put a 470–1000 µF capacitor across the ESP32's 5 V and GND pins to
  absorb its Wi-Fi current bursts (up to about 300 mA).
- After an hour, feel IC21. If it's too hot to keep a finger on, power
  the ESP32 from a USB charger instead.
- Listen at volume with nothing playing. If you hear ticking or hiss
  from Wi-Fi bursts, use a USB charger instead.
- **Wi-Fi inside the case:** the metal case blocks much of the signal.
  Mount the ESP32 at the back panel or outside, or use a board with an
  external antenna.

### USB charger

If you use a USB charger, use an ungrounded (two-pin) one. The plug sleeve joins the ESP32's
ground to the player's, and a second ground path through a PC or a
grounded supply can add hum.

## Build and flash (Windows, ESP-IDF v6.1)

All helper scripts are run with `-ExecutionPolicy Bypass`, because the
default policy blocks the ESP-IDF activation script. This applies to that
one process only and changes no system setting.

1. Set your Wi-Fi (once). Go to **CD Changer**, enter the name and
   password, then press **S** to save and **Q** to quit:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\menuconfig.ps1
   ```

   The credentials are stored only in `sdkconfig`, which git ignores.

2. Build and flash (the USB port is found automatically, or pass `-Port COMx`):

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\flash.ps1
   ```

3. Check it in the boot log (USB):

   ```powershell
   C:\Espressif\tools\python\v6.1\venv\Scripts\python.exe tools\boot_log.py COMx 15
   ```

   Look for `got ip: …` (and `fixed IP …` if you set one).

USB is only needed for the first install, or if the board ever stops
reaching Wi-Fi. After that, use the over-the-air update below.

### Fixed address

Off by default (the router assigns an address). Turn it on in
menuconfig under **CD Changer → Use a fixed IP address** and enter a free
address, your router's address as gateway, netmask and DNS. The page is
then always at the same address, which matters on Android phones that
can't open `cdchanger.local`. Your router may still hand that address to
another device one day. To prevent that, also reserve the address in the
router, or pick one outside the router's DHCP range.

### Updating over Wi-Fi (no USB)

Build and install in one step from the PC:

```powershell
powershell -ExecutionPolicy Bypass -File tools\ota.ps1
```

Or upload `build\cdchanger.bin` from Setup → **Firmware → Update
firmware…** on the phone or PC.

- The board has two firmware slots (`ota_0` and `ota_1`). An update is
  written to the slot not in use, checked, and then the board restarts
  into it. It takes about 15 seconds.
- **Automatic rollback:** a new version has 90 seconds to get onto Wi-Fi.
  If it crashes or can't connect, the board restarts into the previous
  version by itself. Setup → Firmware shows which slot is running and
  whether it's confirmed.
- Files from other projects (for example the test program) are refused,
  as is anything that isn't a valid firmware image. The upload needs an
  `X-Confirm: update` header, which the page and script send, so a web
  page on another site can't trigger it.
- Wi-Fi and fixed-address settings are built into the firmware. An
  update built with a wrong Wi-Fi password can't connect, so it rolls
  back.

### Album covers and track lists

- Renaming a disc ("Artist - Album") searches MusicBrainz from your phone
  and shows the matching releases with covers. Tap the one that matches
  your CD. Editions differ (deluxe, regional, 2-CD), and the track numbers
  must match the disc in the changer.
- For a multi-disc release it asks which disc is in the slot, guessing
  from "disk 1" / "disc 2" in the name.
- Setup → **Album info → Look up all missing** goes through every named
  disc without info, one at a time (Skip / Stop).
- Not on MusicBrainz (many compilations)? Use **Type track list** in the
  disc's ♫ view. You get no cover then.
- Tap a track in the ♫ view to play it. If that disc isn't the one last
  selected, the board chooses the disc, waits for it to load (Setup →
  *Wait for a disc to load*, default 8 s), then chooses the track
  (*Track sequence*, default `{digits} TRACK_SET`). If tracks don't start,
  try a longer wait, or add `PLAY` to the track sequence.
- The header shows "Disc · track · title (last selected)". Like the disc,
  it's a best guess: the player doesn't report what it's playing, so it
  follows taps and ⏮/⏭ but not songs ending by themselves.
- Covers are loaded by the phone from the Cover Art Archive. The board
  stores only the track list and release ids, and they're included in
  the backup file.

### Troubleshooting without opening the changer

- Setup → **Firmware** shows the version, slot, uptime, the reason for the
  last restart (power on, crash, watchdog, brownout…), the IP and the
  Wi-Fi signal strength.
- Setup → **Recent log** shows the last 8 KB of the board's log. The same
  is at `http://<board>/api/log`.

## First connection to the player (bring-up)

1. **Check the jack first.** With the player on and nothing else
   connected, measure CONTROL OUT tip to sleeve with a multimeter. Expect
   about 4–5 V. If you get ~0 V, stop and don't connect the ESP32.
2. **Connect and boot.** With the transistor, the boot log says
   `SR line on GPIO 4 via NPN transistor (send only)`. With the BSS138
   it says `idle HIGH`, and Setup should show **Line idle (OK)**. "Line
   reads LOW" means a wiring problem, and sends are refused until it
   reads high.
3. **Test STOP, then PLAY** (disc loaded) with the **Test** buttons in Setup.
4. **Find the disc sequence.** Tap a slot on the main screen. If the
   changer loads the disc but doesn't start playing, set Setup → Disc
   selection → Sequence to `{digits} DISC_SET PLAY` and save.

## Troubleshooting

- **Nothing happens with the transistor wiring**: the board can't see
  the line, so it can't warn you. Check the pins (E B C), that the
  emitter and the plug sleeve share ESP32 GND, and that the plug is in
  CONTROL OUT.
- **"Not sent: the line to the player is busy or disconnected"** (BSS138
  only): the line stayed low for over a second. Check the cable, the shifter's 5 V, and
  that you're in CONTROL OUT.
- **The player ignores a command**:
  1. Setup → *Send each command* → try 3.
  2. Try the textbook NEC timing instead of the Pioneer default: header
     9000/4500, bit 560, 0-gap 560, 1-gap 1690, end 560.
  3. Use **Try any command** to step through command numbers and watch the
     player. When one works, **Edit** that button and enter the code.
- **`cdchanger.local` doesn't open** on some Android phones: use
  the numeric address instead (set a fixed one, see above).
- **The page doesn't load at all**: check the board is powered. Then try
  `http://<board>/api/info` from a computer. If nothing answers, connect
  USB and read the boot log (above).

## Tests

The tests run on the ESP32 itself; there is no desktop C compiler.
**Disconnect GPIO 4 from the player first**: the tests loop the signal
back through the internal pull-up. If GPIO 4 is still wired, the test
program detects it and runs only the tests that don't use the line
(the line tests are tagged `[hw]`).

```powershell
powershell -ExecutionPolicy Bypass -File tools\run_tests.ps1
```

This flashes a separate test program over USB, so afterwards run
`tools\flash.ps1` to put the remote firmware back. Your album names are
safe: the test program's flash area doesn't include the names. It does
overwrite the second firmware slot, which `flash.ps1` handles.

API smoke test against a running board (it restores your settings when
it finishes):

```powershell
python tools\api_smoke.py <board address> --no-send
```

`--no-send` skips the checks that send real commands (disc 2, PLAY), for
when the board is wired to the player. Leave it off on a bench board.

## Layout

| Path | What |
|---|---|
| `components/changer/` | NEC frames, key table, settings (NVS/JSON), SR line driver (RMT), command task |
| `main/` | Wi-Fi, mDNS, HTTP API (`web.c`), the page (`web/index.html`) |
| `test/` | On-board Unity tests |
| `tools/` | flash (USB), ota (Wi-Fi), menuconfig, test runner, boot log, API smoke test |

## API

| Method | Path | Body | Notes |
|---|---|---|---|
| GET | `/api/state` | | names, last disc, busy, line state, codes, last heard |
| POST | `/api/key` | `{"key":"PLAY"}` | PLAY PAUSE STOP NEXT PREV DISC_SET TRACK_SET DISC_PLUS POWER 0–9 |
| POST | `/api/disc` | `{"slot":14}` or `{"slot":14,"track":3}` | 409 if busy, 400 if out of range |
| POST | `/api/raw` | `{"addr":162,"cmd":23}` | any NEC command |
| PUT | `/api/slot/14` | `{"name":"Kind of Blue"}` | |
| GET / PUT | `/api/settings` | partial JSON | all-or-nothing validation |
| GET | `/api/backup` | | download |
| POST | `/api/restore` | backup JSON | |
| POST | `/api/track` | `{"track":7}` | track on the current disc |
| GET | `/api/albums` | | `{"9":{"mbid":…,"rg":…,"n":12}}` for discs with info |
| GET / PUT / DELETE | `/api/album/9` | `{"mbid","rg","tracks":[{"t","s"}]}` | up to 60 tracks, titles ≤ 80 bytes |
| GET | `/api/info` | | version, slot and its state, uptime, last restart reason, IP, signal, heap |
| GET | `/api/log` | | recent log as text |
| POST | `/api/ota` | firmware `.bin` | needs header `X-Confirm: update`; restarts into it |

## License

MIT, see [LICENSE](LICENSE). The cropped schematic in `docs/reference/` is from Pioneer's
service manual RRV1877 and is included only as a reference for the circuit.
