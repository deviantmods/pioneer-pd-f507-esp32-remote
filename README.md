# CD Changer phone remote (Pioneer PD-F507)

ESP32 firmware that drives a Pioneer PD-F507 file-type CD changer through
its rear **CONTROL OUT** jack. It serves a web page on your Wi-Fi with:

- the 25 slots, each with an album name you can edit (✎);
- tap a slot to load and play that disc;
- ⏮ ▶ ❚❚ ■ ⏭ transport buttons;
- a setup screen to test each command, change codes, and back up names.

Open `http://cdchanger.local/` on your phone (or the IP printed at boot)
and use "Add to Home Screen" to make it open like an app.

No original remote is needed. The command codes are built in: Pioneer CD
address `0xA2`, decoded from the LIRC CU-PD089 and PD-F1007 files. See
the design doc for the table.

Design: [docs/superpowers/specs/2026-12-01-pd-f507-phone-remote-design.md](docs/superpowers/specs/2026-12-01-pd-f507-phone-remote-design.md)

## Parts

- ESP32 dev board (this build: classic ESP32, CH340 USB, 4 MB flash)
- BSS138 bidirectional level-shifter module (the common 4-channel breakout)
- 3.5 mm **mono** plug lead
- A plain two-pin USB phone charger to power the ESP32

## Wiring

| From | To |
|---|---|
| ESP32 3V3 | shifter LV |
| ESP32 5V / VIN (USB 5 V) | shifter HV |
| ESP32 GND | shifter GND (both sides) |
| ESP32 GPIO 4 | shifter LV1 |
| shifter HV1 | plug **tip** |
| ESP32 GND | plug **sleeve** |

Plug it into **CONTROL OUT**, not CONTROL IN. A plug in CONTROL IN cuts
off the player's front IR sensor. CONTROL OUT leaves it working, so a
remote you buy later still works.

The ESP32 only ever pulls the line low (open-drain through the shifter),
so it can't fight the player or put 5 V on an ESP32 pin. Schematic of the
player's jacks: [docs/reference/sr-jacks-schematic.png](docs/reference/sr-jacks-schematic.png).

Use an ungrounded (two-pin) USB charger. The plug sleeve joins the ESP32's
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

2. Build and flash (board on COM11, or pass `-Port COMx`):

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\flash.ps1
   ```

3. Find its address in the boot log:

   ```powershell
   C:\Espressif\tools\python\v6.1\venv\Scripts\python.exe tools\boot_log.py COM11 15
   ```

   Look for `got ip: … -> http://x.x.x.x/ or http://cdchanger.local/`.

## First connection to the player (bring-up)

1. **Check the jack first.** With the player on and nothing else
   connected, measure CONTROL OUT tip to sleeve with a multimeter. Expect
   about 4–5 V. If you get ~0 V, stop and don't connect the ESP32.
2. **Connect and boot.** The boot log should say `SR line on GPIO 4, idle
   HIGH`. Setup → "Connection to the player" should show **Line idle
   (OK)**. "Line reads LOW" means a wiring problem; sends are refused
   until it reads high.
3. **Test STOP, then PLAY** (disc loaded) with the **Test** buttons in Setup.
4. **Find the disc sequence.** Tap a slot on the main screen. If the
   changer loads the disc but doesn't start playing, set Setup → Disc
   selection → Sequence to `{digits} DISC_SET PLAY` and save.

## Troubleshooting

- **"Not sent: the line to the player is busy or disconnected"**: the line
  stayed low for over a second. Check the cable, the shifter's 5 V, and
  that you're in CONTROL OUT.
- **The player ignores a command**:
  1. Setup → *Send each command* → try 3.
  2. Try the timing values the LIRC files use: header 8500/4200, bit 650,
     0-gap 450, 1-gap 1450, end 650.
  3. Use **Try any command** to step through command numbers and watch the
     player. When one works, **Edit** that button and enter the code.
- **`cdchanger.local` doesn't open** on some Android phones: use the IP
  from the boot log instead, or give the ESP32 a fixed address in your
  router.

## Tests

The tests run on the ESP32 itself; there is no desktop C compiler.
**Disconnect GPIO 4 first**: the tests loop the signal back through the
internal pull-up.

```powershell
powershell -ExecutionPolicy Bypass -File tools\run_tests.ps1
```

This flashes a separate test program, so afterwards run
`tools\flash.ps1` again to put the remote firmware back. Your album names
are safe: the test program uses its own flash area.

API smoke test against a running board (it restores your settings when
it finishes):

```powershell
python tools\api_smoke.py cdchanger.local
```

## Layout

| Path | What |
|---|---|
| `components/changer/` | NEC frames, key table, settings (NVS/JSON), SR line driver (RMT), command task |
| `main/` | Wi-Fi, mDNS, HTTP API (`web.c`), the page (`web/index.html`) |
| `test/` | On-board Unity tests |
| `tools/` | flash, menuconfig, test runner, boot log, API smoke test |

## API

| Method | Path | Body | Notes |
|---|---|---|---|
| GET | `/api/state` | | names, last disc, busy, line state, codes, last heard |
| POST | `/api/key` | `{"key":"PLAY"}` | PLAY PAUSE STOP NEXT PREV DISC_SET TRACK_SET DISC_PLUS POWER 0–9 |
| POST | `/api/disc` | `{"slot":14}` | 409 if busy, 400 if out of range |
| POST | `/api/raw` | `{"addr":162,"cmd":23}` | any NEC command |
| PUT | `/api/slot/14` | `{"name":"Kind of Blue"}` | |
| GET / PUT | `/api/settings` | partial JSON | all-or-nothing validation |
| GET | `/api/backup` | | download |
| POST | `/api/restore` | backup JSON | |
