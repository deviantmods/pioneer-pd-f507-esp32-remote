# PD-F507 Phone Remote — Design

Date: 2026-12-01
Status: approved in principle; revised for "no original remote"

## 1. Intent

The owner has a Pioneer PD-F507 file-type CD changer (25-disc) on a shelf
across the room. They want to **pick a disc, play, pause, stop and skip
tracks from their phone** without walking to the shelf.

The phone shows a list of slots **labelled with the album in each slot**,
and they can **rename a slot from the same page** when they swap a disc.

An ESP32 connects to the changer's rear CONTROL jack and serves a web page
on the home Wi-Fi.

**The owner does not have the original remote.** The command codes come
from published code tables (§3.2), are built into the firmware, and can be
tested and adjusted from the setup page.

## 2. Goals, non-goals, anti-goals

**Goals**
- A phone web page (no app install) with:
  - a list of slots 1..N, each with an editable album name;
  - tap a slot → the changer loads and plays that disc;
  - transport buttons: play, pause, stop, previous track, next track;
  - a "last selected disc" indicator (best guess, see §5.5).
- Built-in Pioneer CD code table, so it works with no remote at all.
- Setup page to test each command and override any code without
  re-flashing.
- Album names and settings survive power cuts and re-flashes.
- Backup/restore of names + settings as a JSON file from the page.

**Non-goals (v1)**
- Real playback status (track number, time, disc actually loaded). The
  CONTROL jack only accepts commands; the player reports nothing back.
- Access from outside the home network.
- Integration with the owner's rca-switcher (auto-select CD input). Possible
  later project; that device currently has no radio.
- Programming, random, repeat, hi-lite, best, time/title display. They can
  be added later as extra code-table entries.
- Cover art, CD database lookup.

**Anti-goals (fails even if it "works")**
- Anything that can damage the player or the ESP32 (5 V on an ESP32 pin,
  fighting the player's signal line with a push-pull output).
- Breaks the front IR sensor, so a replacement/universal remote bought
  later could not be used.
- Depends on the internet, a cloud service, Home Assistant, or a phone app.
- Slow or fiddly enough that walking to the shelf is easier: the page
  must load quickly on the phone and a disc must start within a few seconds
  of the tap.

## 3. What the hardware gives us

### 3.1 The CONTROL jacks (from the service manual)

Source: Pioneer service manual RRV1877 (PD-F607/F507/F407), mother board
schematic p.15 and display board p.12–13. Crop saved at
`docs/reference/sr-jacks-schematic.png`.

- CONTROL IN (JA391) and CONTROL OUT (JA392) are 3.5 mm mono "SR" jacks.
  Their tips are on **one shared line**.
- That line reaches the system micro (IC351 PD4900B, pin 48 `RMDT`) through
  diode D392 and R392 1 kΩ. The micro side is pulled to +5 V by R391 240 kΩ
  and clamped by D393/D394.
- The front IR receiver (GP1U27X, active-low output) feeds the same line
  through D391 and the **switch contact of the CONTROL IN jack**. Inserting
  a plug into CONTROL IN disconnects the front IR receiver. CONTROL OUT
  has no such effect.
- Conclusion (verified on the bench, §7 step 1): the line carries the
  **demodulated remote signal, idle high (~5 V, weak pull-up), active low**,
  i.e. the same shape as an IR receiver's output. Any device may pull it low
  (wired-OR).
- The PD-F series remote (service manual p.34) has digit
  keys 0–9, DISC SET, TRACK SET, DISC −/+, ⏮ ⏭, ◀◀ ▶▶, ■ ❚❚ ▶, plus
  mode/program keys.

### 3.2 Command codes (no remote needed)

Two independent LIRC files for Pioneer file-type changer remotes were
decoded and agree on every shared button:

- `CU-PD089.lircd.conf` and `PD-F1007.lircd.conf` from the LIRC remotes
  database (github.com/probonopd/lirc-remotes, `remotes/pioneer/`). The
  F1007 file is written with inverted bit sense; after inverting it matches
  CU-PD089 exactly.

The protocol is **NEC-style**, **address 0xA2** (inverse 0x5D), which is
Pioneer's CD player address. Commands (NEC byte, sent LSB-first, followed
by its inverse):

| Button | Cmd | Button | Cmd |
|---|---|---|---|
| 0 | 0x00 | PLAY | 0x17 |
| 1 | 0x01 | PAUSE | 0x18 |
| 2 | 0x02 | STOP | 0x16 |
| 3 | 0x03 | NEXT track ⏭ | 0x10 |
| 4 | 0x04 | PREV track ⏮ | 0x11 |
| 5 | 0x05 | DISC SET | 0x41 |
| 6 | 0x06 | TRACK SET | 0x40 |
| 7 | 0x07 | POWER | 0x1C |
| 8 | 0x08 | DISC + | 0x1D (CU-PD089 only) |
| 9 | 0x09 | DISC − | two-frame code, not used in v1 |

These come from sibling models' remotes, not a PD-F507 remote, so they
are **very likely but unconfirmed** until §7 step 2. The PD-F507 remote
shown in its own manual has the same button set, and 0xA2 is shared
across Pioneer CD players.

## 4. Approaches considered

| Approach | Trade-off | Decision |
|---|---|---|
| **A. ESP32 hosts the web page and stores names** | Self-contained, any phone, works offline; home Wi-Fi only | **Chosen by owner** |
| B. Home Assistant device + dashboard | Only worth it if HA already runs; extra dependency; clunky name editing | Rejected |
| C. Bluetooth + native phone app | Works without Wi-Fi but needs an app built and installed per platform | Rejected |

Hookup point:
- **CONTROL OUT (chosen):** leaves the front IR sensor working (for any
  remote bought later), and lets the ESP32 listen on the line.
- CONTROL IN: disables the front IR sensor. Rejected.

Source of codes (no original remote):
- **Built-in table from LIRC data (chosen)**, with per-button override and
  a "try any command" tool on the setup page.
- Buy a used CU-PD remote or program a universal remote and learn from it:
  costs money and waiting, and adds nothing once the table works. Kept as
  a fallback; the listening/learning path stays in the firmware for it.
- Blind scan of all 256 commands: slow and can trigger unwanted functions.
  Only as a last resort, via the "try any command" tool.

## 5. Design

### 5.1 Hardware

- **Classic ESP32** (the owner's board: ESP32-D0WD-V3, 4 MB flash, CH340
  USB, on COM11), ESP-IDF v6.1, powered from a USB adapter.
- **BSS138 bidirectional level-shifter module** (the common 4-channel
  breakout) between ESP32 and the jack. It provides 10 kΩ pull-ups on both
  sides and lets one GPIO both read the line and pull it low, with the
  ESP32 never seeing 5 V.
- 3.5 mm **mono** plug lead to **CONTROL OUT**.

| From | To |
|---|---|
| ESP32 3V3 | shifter LV |
| ESP32 5V (USB VBUS pin) | shifter HV |
| ESP32 GND | shifter GND (both sides) |
| ESP32 `GPIO_SR` (default GPIO 4) | shifter LV1 |
| shifter HV1 | plug **tip** |
| ESP32 GND | plug **sleeve** |

Power the ESP32 from an ordinary (ungrounded, two-pin) USB adapter. The
plug sleeve ties the ESP32 ground to the player's signal ground, and a
second ground path through a PC or grounded supply could add hum.

The extra 10 kΩ pull-up to 5 V on the line is harmless: every driver on it
(front IR receiver via D391, the player's D392) only sinks current, and the
added 0.5 mA is well within what they sink.

### 5.2 Sending commands

- Frames are **generated** from (address, command): NEC layout = header
  mark + space, 8 address bits, 8 inverted address bits, 8 command bits,
  8 inverted command bits (each LSB-first), trailing mark.
- Default timings (µs): **revised in §10**. Originally header 9000/4500, bit mark 560, "0" space 560,
  "1" space 1690, trail mark 560. The LIRC files show Pioneer remotes
  running slightly faster (header ≈ 8500/4200); NEC receivers tolerate
  this, but all timings are settings, editable on the setup page.
- Each key press sends the frame **2 times** with a 25 ms gap (setting:
  repeat count 1–4).
- **Transmit hardware:** RMT TX on `GPIO_SR` in **open-drain** mode,
  end-of-transmission level released (high). A "mark" pulls the line low;
  a "space" releases it. No carrier.
- **Listen before talk:** before sending, wait until the line has been idle
  ≥ 50 ms (give up and report busy after 1 s), so the ESP32 never talks
  over a remote someone is using at the front.

### 5.3 Listening (kept for later remotes and diagnostics)

- RMT RX on `GPIO_SR`, idle level high. A frame ends after a gap ≥ 20 ms.
  Frames longer than 128 durations are discarded as noise.
- Frames received during the ESP32's own transmission (plus 30 ms) are
  discarded.
- Received frames are decoded as NEC where possible and shown in a
  "last heard" line on the setup page (address, command, or raw timings).
  This lets the owner use any remote later, including a universal remote,
  to confirm or discover codes.

### 5.4 Selecting a disc

The key sequence is a **template** editable on the setup page, default:

```
{digits} DISC_SET
```

`{digits}` expands to the slot number's digits (14 → `1 4`). Keys are sent
with a configurable gap (default 150 ms). If the bench test shows the
player needs PLAY after DISC SET, the owner edits the template to
`{digits} DISC_SET PLAY` on the setup page. No re-flash needed.

### 5.5 "Last selected disc"

The ESP32 keeps a best guess, in RAM only: the last disc it selected, or
the last disc it heard selected by a remote (digits then DISC SET within
3 s). It cannot see the front panel or the changer moving on by itself,
so the page labels it "last selected". After a reboot it is unknown.

### 5.6 Storage (NVS)

- `slot_count` (default 25, editable on setup page);
- `name_<n>` per slot, UTF-8, max 48 bytes;
- code overrides: per button, (address, command) only where it differs
  from the built-in table;
- timing settings, repeat count, `disc_template`, `key_gap_ms`.

Backup = `GET /api/backup` returns all of the above as one JSON file.
Restore = upload that file on the setup page.

### 5.7 Network

- Wi-Fi station mode. SSID/password set through `idf.py menuconfig`
  (Kconfig), so they stay out of source files.
- mDNS hostname `cdchanger` → `http://cdchanger.local`. The serial log also
  prints the IP, for phones that don't resolve `.local`.
- LAN only, no login (owner's home network; exposing it externally is a
  non-goal).

### 5.8 Web page and API

One HTML/CSS/JS page embedded in the firmware (uncompressed; it is small). No CDN or
external fonts, so it works with no internet. Mobile-first, with a web app
manifest and icon so "Add to Home Screen" opens it full-screen.

**Main view**

```
 PD-F507              ● Disc 14 (last selected)
 ┌──────────────────────────────────────┐
 │ 1  Abbey Road                     ✎  │
 │ 2  Blue Train                     ✎  │
 │ ...                                  │
 │ 14 Kind of Blue   ◀               ✎  │
 └──────────────────────────────────────┘
   ⏮    ▶    ❚❚    ■    ⏭
```

- Tap a row → select that disc (§5.4). The row shows a brief "sent" state;
  on error (line busy) a short message.
- ✎ → inline edit of the name, saved on enter/blur. Empty name shows
  "(empty)". Names are always inserted as text, never as HTML.
- Transport bar stays fixed at the bottom of the screen.
- Polls `/api/state` every 2 s while visible, so two phones stay in sync.
- Key sends run on a dedicated task with a small queue; HTTP handlers only
  enqueue and return. A second disc tap while a sequence is still sending
  is rejected with "busy" rather than interleaving keys.

**Setup view** (link in the corner)
- Each button with its current code and a **Test** button. An **Edit**
  field to override the code; **Reset** returns it to the built-in value.
- **Try any command:** address (default 0xA2) + command byte + Send, with
  ◀ / ▶ to step through command numbers. Used if a built-in code does not
  work.
- **Last heard:** the most recent frame seen on the line (§5.3).
- Disc template, key gap, repeat count, timings, slot count.
- Backup download / restore upload.

**API (JSON)**

| Method | Path | Purpose |
|---|---|---|
| GET | `/` | the page |
| GET | `/api/state` | names, slot count, last selected disc, last heard frame |
| POST | `/api/key` `{"key":"PLAY"}` | send one named key |
| POST | `/api/raw` `{"addr":162,"cmd":23}` | send any NEC command (setup tool) |
| POST | `/api/disc` `{"slot":14}` | send the disc-select sequence |
| PUT | `/api/slot/14` `{"name":"Kind of Blue"}` | rename a slot |
| GET / PUT | `/api/settings` | code overrides, timings, template, key gap, slot count |
| GET | `/api/backup` | full JSON backup |
| POST | `/api/restore` | restore from backup JSON |

### 5.9 Project layout

ESP-IDF project, same conventions as `rca-switcher-v2`:
`main/config.h` holds GPIO, timing and the built-in code table; the README
has wiring and build steps; `partitions.csv` gives NVS enough room
(≥ 64 KB).

## 6. Constraints

- The ESP32 must never drive the SR line high (open-drain only via the
  shifter) and never see 5 V on a GPIO.
- ESP-IDF v6.1, target `esp32` (classic).
- Unknown until bench test: polarity confirmation, whether the table codes
  work on the PD-F507, the disc-select sequence, exact slot count.

## 7. Bring-up order (gates)

1. **Check the line before connecting the ESP32.** (The firmware also
   refuses to send while the line reads low: the listen-before-talk
   check times out and the page shows "line busy/low".) With the player on,
   measure plug tip to sleeve in CONTROL OUT with a multimeter: expect a
   few volts (≈ 4–5 V). Then connect the ESP32 (listen-only build): the
   line must read high at rest. **If it reads ~0 V at rest, stop**: the
   polarity reading in §3.1 is wrong and the hardware needs rethinking
   before anything transmits.
2. **Send STOP, then PLAY** (disc loaded) from the setup page's Test buttons. The
   player must respond. If not: adjust timings/repeat count, then use
   "try any command".
3. Find the working disc-select template (`{digits} DISC_SET`, then
   with `PLAY` appended).
4. Wi-Fi, web page, names, last-selected tracking.

## 8. Left to the builder

- Module/file structure inside `main/`, task layout, HTTP handler details.
- Exact RMT buffer sizes and resolution (1 µs resolution suggested).
- Page styling within the constraints above (fast, readable, large touch
  targets, works in light and dark mode).
- Host-side unit tests for NEC frame generation, NEC decoding and template
  expansion (recommended; all are pure functions).

## 9. Addendum (2026-12-01): NPN transistor wiring

The owner is building with a 2N5551 and 1 kΩ instead of the BSS138. The
firmware has a menuconfig choice, `CDC_SR_DRIVER`, which defaults to NPN:

- RMT output inverted, so GPIO high turns the transistor on and pulls the
  line low.
- The pin is push-pull with a pull-down. Open-drain is explicitly cleared.
- Send only: no RX, no listen-before-talk, no "last heard" and no remote
  tracking (§5.3 and §5.5 apply to BSS138 wiring only). `/api/state`
  reports `can_listen: false` and `line_high: null`.
- The transistor can only sink, so the "never drive the line high"
  constraint (§6) holds by construction.

The ESP32 can be powered from the player's V+5V rail (IC21 PQ05RR12, on
whenever the player is plugged in). Caveats are in the README.

## 10. Addendum (2026-12-01): codes cross-checked, Pioneer timing

The codes in §3.2 were checked against seven more sources: LIRC CU-PD038,
CU-PD045, CU-PD052, CU-PD069 (a file-type changer remote with DISC SET,
TRACK SET and DISC+), CU-PD085 and CU-PD096, plus the IRDB
`codes/Pioneer/CD Jukebox/162,-1.csv` table. Every overlapping button
matches, and every source uses address 0xA2. That makes nine sources in
total. They are still unconfirmed on the PD-F507 itself.

The default timing is now the average of the seven LIRC captures, rounded:
header 8560/4200, bit mark 570, "0" space 490, "1" space 1550, trail mark
570 (µs). Textbook NEC (9000/4500/560/560/1690/560) is still accepted by
the decoder and can be set on the setup page.

## 11. Confirmed on the player (2026-12-01)

On the owner's PD-F507, with 2N5551 transistor wiring (send-only mode)
and the default Pioneer timing (§10), every function works: POWER (including waking from
standby), PLAY, PAUSE, STOP, NEXT, PREV and disc selection from the slot
list. This confirms address 0xA2, the command table in §3.2, the NEC frame
format, and the line polarity read from the schematic in §3.1 (idle high,
active low).

## 12. Addendum (2026-12-06): fixed address, Wi-Fi updates, remote log

- Fixed IPv4 address from menuconfig (`CDC_STATIC_IP*`, default
  10.0.0.193 / gateway 10.0.0.1 / 255.255.255.0); falls back to DHCP if the
  configured values are invalid.
- Flash layout: nvs 0x9000 (unchanged, so names survive), otadata 0x19000,
  phy 0x1B000, ota_0 0x20000 and ota_1 0x200000 (0x1E0000 each). The test
  app overlaps ota_1; reflash over USB after running tests.
- `POST /api/ota` (raw .bin, header `X-Confirm: update`) streams into the
  idle slot, rejects other projects and invalid images, then restarts.
  `tools/ota.ps1` builds and uploads; Setup has an upload button.
- Rollback: bootloader rollback enabled; a new image is confirmed when it
  gets an IP address, otherwise it restarts after 90 s and the bootloader
  returns to the previous image. Verified on the device: a build with no
  Wi-Fi rolled back in 94 s.
- `GET /api/info` (version, slot and state, uptime, reset reason, IP,
  RSSI, heap) and `GET /api/log` (last 8 KB of log via an esp_log hook).
