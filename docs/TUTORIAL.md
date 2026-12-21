# Build guide: phone control for a Pioneer PD-F507 CD changer

This guide turns an ESP32 board, one transistor and one resistor into a
Wi-Fi remote for a Pioneer PD-F507 25-disc changer. When you're done, a
page on your phone shows every disc with its album cover and track list.
Tap a disc or a track to play it, or use play, pause, stop, skip and power.
No app, no cloud account, and you don't need the original remote.

It has been built and confirmed working on a real PD-F507. The same
service manual covers the **PD-F407** and **PD-F607**, so they should work
too. Other Pioneer CD changers with **CONTROL (SR) IN/OUT** jacks very
likely use the same codes.

Expect an afternoon: about an hour of soldering and wiring, plus setting
up the ESP32 tools on a Windows PC.

---

## 1. How it works

The PD-F507 has two 3.5 mm **CONTROL** jacks on the back. They carry the
same signal as the infrared remote, just without the infrared: a line that
sits at about 5 V and is pulled low in a timed pattern for each button.
Pioneer used this to let one remote sensor control a whole stack of
components.

The ESP32 pulls that line low through a small NPN transistor, sending
exactly what the remote would send (Pioneer's CD address `0xA2`, NEC
format). It also runs a small web server on your Wi-Fi, which is the page
you use on your phone.

```
 phone ──Wi-Fi──► ESP32 ──GPIO 4──► 1 kΩ ──► 2N5551 ──► CONTROL line ──► player's CPU
```

The connection only goes one way. The player never reports what it's
playing, so the "Disc 9 · track 3" shown on the page is a best guess:
it's the last thing you chose.

---

## 2. Parts

| Part | Notes |
|---|---|
| ESP32 dev board | Any classic ESP32 with USB (CH340 or CP2102). Built and tested on an ESP32-D0WD-V3, 4 MB flash. |
| 2N5551 NPN transistor | Any small NPN works (2N3904, BC547, 2N2222). |
| Resistor, 1 kΩ to 4.7 kΩ | Base resistor. Either end of the range is fine. |
| Wire, solder | If you don't want to open the player, a 3.5 mm **mono** plug lead instead. |
| Power | A plain USB phone charger, or the player's own 5 V supply (section 4). |
| Multimeter | For one safety check before connecting. |

Optional: a 470–1000 µF capacitor across the ESP32's 5 V and GND pins, if
you power it from the player.

---

## 3. Wiring

```
                         2N5551 (flat face toward you, legs down: E  B  C)

   ESP32 GPIO 4 ──[ 1 kΩ ]────────── B
                                     C ─────────────── CONTROL line (jack tip)
   ESP32 GND ─────────────────────── E
   ESP32 GND ───────────────────────────────────────── player ground
```

| From | To |
|---|---|
| ESP32 **GPIO 4** | 1 kΩ resistor → transistor **base** |
| Transistor **emitter** | ESP32 **GND** |
| Transistor **collector** | the CONTROL line |
| ESP32 **GND** | the player's ground |

Pin order varies between transistor makers, so check yours against its
datasheet.

**Why this is safe:** a transistor can only pull the line *down*. It can
never push 5 V into the player or into the ESP32. The player's own
240 kΩ pull-up holds the line high the rest of the time.

### Where to connect: two options

**A. A plug in the back (no opening the player).** Put a mono 3.5 mm plug
in **CONTROL OUT**: the collector goes to the tip, and ESP32 ground to
the sleeve. Use CONTROL OUT, not CONTROL IN. A plug in CONTROL IN switches
off the player's front IR sensor.

**B. Inside the player (how the confirmed build was done).** Unplug the
player first: the mains wiring to the transformer is inside the case.
Solder the collector to the tip pad of either CONTROL jack on the main
board. The two tips are joined, so either works. Take ground from the
board's power ground, for example the outer shell of a LINE OUT RCA jack,
**not** from the jack sleeves. On this board the sleeves only reach
ground through a 0.01 µF capacitor (C399), so they aren't a real ground.
With nothing plugged into the jacks, the front IR sensor keeps working.

The schematic of the jacks is in
[reference/sr-jacks-schematic.png](reference/sr-jacks-schematic.png)
(service manual RRV1877, mother board, page 15).

### Check before connecting

With the player plugged in, measure the CONTROL line (jack tip) against
ground. You should see **about 4–5 V**. That reading is normal: all the
tip and switch lugs read just under 5 V and beep together on a continuity
test when nothing is plugged in. If you read close to 0 V, stop and
recheck before connecting anything.

---

## 4. Power

**Easiest:** a USB phone charger into the ESP32. Use a plain two-pin
charger, because a grounded supply or a PC can add hum through the second
ground path.

**Neater:** the player's own 5 V. The main board has a regulated rail
(**V+5V**, from regulator **IC21, PQ05RR12**, rated 1 A) that is on
whenever the player is plugged in, even in standby. That's handy: the
page's power button can then wake the player. You'll find it right next
to the CONTROL jacks: the pull-up **R391** and the diode **D393** both
connect to it. Connect it to the ESP32's **5V/VIN** pin.

If you do this:
- add the 470–1000 µF capacitor at the ESP32 to absorb Wi-Fi current
  bursts;
- after an hour, touch IC21. If it's too hot to hold a finger on, go back
  to a USB charger;
- listen at volume with nothing playing. If you hear ticking, go back to a
  USB charger.

**Wi-Fi inside a metal case:** the case blocks a lot of signal. Mount the
ESP32 near the back panel's vents, or use a board with an external
antenna. The test board got −39 dBm a few metres from the router, which
is plenty.

---

## 5. Install the ESP32 tools (Windows)

1. Install **ESP-IDF v6.1** with Espressif's installer, the *ESP-IDF
   Installation Manager* (EIM), using its default paths: `C:\Espressif`
   for the tools and `C:\esp\v6.1\esp-idf` for the framework.
   The helper scripts in `tools\` expect
   `C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1`. If you
   installed elsewhere, edit that line in the scripts.
2. Get this project: **Code → Download ZIP** on GitHub, or
   `git clone`, into a folder of your choice.
3. Plug the ESP32 in by USB. If Windows doesn't show a new COM port, install
   the CH340 or CP210x USB driver for your board.

The scripts run with `-ExecutionPolicy Bypass`, because Windows blocks the
ESP-IDF setup script by default. That applies to that one script only and
changes no system setting.

---

## 6. Configure and flash

1. **Settings.** In a PowerShell window in the project folder:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\menuconfig.ps1
   ```

   Go to **CD Changer** and set:
   - **Wi-Fi network name** and **Wi-Fi password**. They're stored only in
     `sdkconfig`, which is never committed.
   - **Wiring to the CONTROL jack**: *NPN transistor* (the default). Pick
     *BSS138 level shifter* only if you wired one instead.
   - **Use a fixed IP address** (optional, recommended): turn it on and
     enter a free address on your network, plus your router's address as
     the gateway. Your phone can then always find the page at the same
     address. Many Android phones can't open `cdchanger.local` names, so
     this matters there. If you can, also reserve that address in your
     router.

   Press **S** to save, then **Q** to quit.

2. **Build and flash** (the first time takes 10–15 minutes):

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\flash.ps1
   ```

   It finds the ESP32's port by itself. Add `-Port COM5` if you have more
   than one adapter.

3. **Check the boot log:**

   ```powershell
   C:\Espressif\tools\python\v6.1\venv\Scripts\python.exe tools\boot_log.py COM5 15
   ```

   Replace COM5 with your board's port. Look for
   `SR line on GPIO 4 via NPN transistor (send only)` and
   `got ip: …`. That address is your page.

This is the only time you need USB. Updates after this go over Wi-Fi
(section 9).

---

## 7. First test with the player

1. Open the page (`http://<your address>/`) on your phone. Use the
   browser's **Add to Home Screen**, so it opens like an app.
2. Tap the **⚙** (Setup). Under **Buttons**, tap **Test** next to
   **POWER**. The player should switch on or off.
3. Put a disc in, then test **STOP** and **PLAY**.
4. Back on the main screen, tap a slot. The changer should load and play
   that disc. If it loads but doesn't start, set Setup → **Disc selection
   → Sequence** to `{digits} DISC_SET PLAY` and save.

If nothing works at all, see section 10.

---

## 8. Using it

- **Name your discs.** Tap ✎ on a slot and type **Artist - Album**, for
  example `Linkin Park - Hybrid Theory`. Use `Various - …` for
  compilations, and add `disc 1` / `disc 2` for multi-disc sets.
- **Album info.** After a rename, the page searches **MusicBrainz** and
  shows matching releases with covers, year, country and track count. Tap
  the one that matches your CD. Editions differ (deluxe, regional, 2-CD),
  and the track numbers need to match the disc in the changer. Your phone
  does the search; the board only stores the result.
  - Setup → **Album info → Look up all missing** goes through every
    named disc that has no info yet.
  - Not on MusicBrainz? Use **♫ → Type track list** (you get no cover).
- **Play a track.** Tap **♫** on a disc, then tap a track. If another disc
  is loaded, the board selects the disc, waits for it to load (8 seconds;
  adjust in Setup), then selects the track.
- **Power, play, pause, stop, skip:** the buttons at the top and bottom.
- **Back up** your names and album info: Setup → **Backup**.

---

## 9. Updating over Wi-Fi

From the PC, this builds and installs in about 15 seconds:

```powershell
powershell -ExecutionPolicy Bypass -File tools\ota.ps1 -Board <your address>
```

Or upload `build\cdchanger.bin` from Setup → **Firmware → Update
firmware…**.

The board keeps two copies of the firmware. If a new version crashes or
can't get onto Wi-Fi within 90 seconds, it switches back to the previous
one by itself.

---

## 10. Troubleshooting

| Symptom | Check |
|---|---|
| Page doesn't load | Is the board powered? Try `http://<address>/api/info` from a PC. If nothing answers, connect USB and read the boot log. |
| `cdchanger.local` doesn't open on the phone | Normal on many Android phones. Use the numeric address, ideally a fixed one (section 6). |
| Page works, player ignores everything | Transistor pin order (E B C); emitter and player share ESP32 GND; collector on the CONTROL **tip**; plug in CONTROL **OUT** (option A). |
| Some buttons work, others don't | Setup → *Send each command* → 3. Then try the textbook timing (9000/4500/560/560/1690/560). Then **Try any command** to step through codes, and **Edit** the button. |
| Disc loads but a tapped track doesn't play | Increase *Wait for a disc to load*, or add `PLAY` to *Track sequence*. |
| Something odd happened | Setup → **Firmware** shows uptime and why the board last restarted (power on, crash, brownout). **Recent log** shows the last 8 KB of the board's log. |

---

## 11. Credits and sources

- Command codes: the LIRC remote collection (CU-PD038/045/052/069/085/089/096,
  PD-F1007) and the IRDB "Pioneer CD Jukebox" table. All agree on address
  `0xA2` and every button.
- Album data: [MusicBrainz](https://musicbrainz.org) and the
  [Cover Art Archive](https://coverartarchive.org).
- Circuit details: Pioneer service manual RRV1877 (PD-F407/F507/F607).
