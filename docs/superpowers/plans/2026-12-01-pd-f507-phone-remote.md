# PD-F507 Phone Remote Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** ESP32 firmware that drives a Pioneer PD-F507 through its CONTROL OUT (SR) jack and serves a phone web page with named disc slots and transport buttons.

**Architecture:** Pure logic (NEC frames, key table, disc-select templates, settings JSON) lives in one ESP-IDF component, `components/changer`, alongside the RMT line driver and a command task. `main/` holds Wi-Fi, mDNS, the HTTP API and the embedded page. Tests are a separate ESP-IDF Unity app in `test/` that runs on the connected ESP32. There is no host compiler on this machine.

**Tech Stack:** ESP-IDF v6.1 (C), RMT TX/RX driver, NVS, cJSON (`json` component), `esp_http_server`, `espressif/mdns`, plain HTML/CSS/JS.

**Spec:** `docs/superpowers/specs/2026-12-01-pd-f507-phone-remote-design.md`

## Global Constraints

- Target `esp32` (classic ESP32-D0WD-V3, 4 MB flash), serial port **COM11**, ESP-IDF v6.1 at `C:\esp\v6.1\esp-idf`.
- Activate the environment in PowerShell before every `idf.py`: `. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1`
- SR GPIO: **GPIO 4**. The ESP32 must never drive it high: open-drain only (`gpio_od_enable(4)` after creating the RMT TX channel; `io_od_mode` no longer exists in v6).
- RMT TX and RX share GPIO 4 by giving both the same `gpio_num` (v6 removed `io_loop_back`). Resolution 1 MHz (1 tick = 1 µs).
- Line idles high and is active low. Mark = pull low, space = release. `eot_level = 1`, `init_level = 1`. No carrier.
- Pioneer CD address **0xA2**. Default commands: 0–9 → 0x00–0x09, DISC_SET 0x41, TRACK_SET 0x40, PLAY 0x17, PAUSE 0x18, STOP 0x16, NEXT 0x10, PREV 0x11, POWER 0x1C, DISC_PLUS 0x1D.
- NEC default timing (µs): header 9000/4500, bit mark 560, zero space 560, one space 1690, trail mark 560. Repeat count default 2 (range 1–4), 25 ms gap between repeats.
- Listen-before-talk: line idle ≥ 50 ms before sending; give up after 1000 ms → `ESP_ERR_TIMEOUT`.
- RX: frame ends after a gap ≥ 20 ms; frames over 128 durations are discarded; own transmissions are ignored until 30 ms after the end (when `ignore_own_tx`).
- Disc template default `"{digits} DISC_SET"`; key gap default 150 ms; slot count default 25, range 1–50; name max 48 bytes UTF-8.
- Remote-selected disc tracking: digits followed by DISC_SET within 3000 ms.
- Wi-Fi SSID and password come from Kconfig (`CDC_WIFI_SSID`, `CDC_WIFI_PASSWORD`) and are set by the owner with `idf.py menuconfig`. Never write them into tracked files or chat. `sdkconfig` is gitignored.
- mDNS hostname `cdchanger`. LAN only, no auth. Page uses no CDN or external assets.
- Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **Line held low** (player unplugged in a weird state, or wiring fault). Sends must fail fast with "busy" after about 1 s and never hang the HTTP server. Test in Task 4.
2. **Rapid repeated taps** (double-tap a disc, mash ⏭). There must be no interleaved key sequences; the extra tap gets "busy". Test in Task 5.
3. **Awkward album names**: quotes, `<script>`, emoji, longer than 48 bytes. They must be stored truncated on a UTF-8 boundary and shown as text. Test in Task 3 (truncation); the page uses `textContent` in Task 7.
4. **Bad backup file on restore** (truncated JSON, wrong types, slot_count 0). Restore must be rejected with the current settings untouched. Test in Task 3.
5. **Slot count reduced, then raised**: names beyond the count must survive, and out-of-range disc requests are rejected (400). Test in Task 3 (names kept) and Task 6 (400).

---

## File Structure

```
.gitignore                     build/, sdkconfig, sdkconfig.old, managed_components/, test/build/, test/sdkconfig*
CMakeLists.txt                 project "cdchanger", EXTRA_COMPONENT_DIRS components
sdkconfig.defaults             target esp32, 4MB flash, custom partitions, HTTPD max URI handlers 16
partitions.csv                 nvs 0x10000, phy_init, factory app 0x1E0000
components/changer/
  CMakeLists.txt               REQUIRES esp_driver_rmt esp_driver_gpio nvs_flash json freertos
  include/nec.h   nec.c        frame encode/decode (pure)
  include/keys.h  keys.c       key ids, names, default cmds, template expansion (pure)
  include/settings.h settings.c settings struct, defaults, JSON, NVS persistence, mutex
  include/sr_line.h sr_line.c  RMT TX/RX on GPIO 4, listen-before-talk, last heard
  include/control.h control.c  command queue task, disc sequences, disc tracking
main/
  CMakeLists.txt               SRCS main.c web.c; EMBED_TXTFILES web/index.html
  Kconfig.projbuild            CDC_WIFI_SSID, CDC_WIFI_PASSWORD
  idf_component.yml            espressif/mdns
  config.h                     GPIO_SR 4, CDC_HOSTNAME "cdchanger"
  main.c                       init order, Wi-Fi with auto-reconnect, mDNS
  web.h web.c                  HTTP server + JSON API
  web/index.html               main view + setup view
test/                          Unity test app (EXTRA_COMPONENT_DIRS ../components)
  CMakeLists.txt  sdkconfig.defaults  main/CMakeLists.txt  main/test_main.c
  main/test_nec.c test_keys.c test_settings.c test_sr_line.c test_control.c
tools/run_tests.ps1            build + flash test app, read COM11, exit 0 iff "0 Failures"
tools/api_smoke.py             hits every API route on a running device
README.md                      wiring, build, Wi-Fi setup, bring-up
```

**Test runner contract** (Task 1 builds it, every task uses it): `test_main.c` calls `UNITY_BEGIN(); unity_run_all_tests(); UNITY_END();` and prints `TESTS_DONE`. `tools/run_tests.ps1` activates IDF, runs `idf.py -C test -p COM11 build flash`, then reads COM11 at 115200 with the IDF venv's pyserial for up to 60 s until `TESTS_DONE`. It echoes the output and exits 0 only if the summary line contains `0 Failures`. **Nothing may be connected to GPIO 4 while tests run** (the loopback tests use the internal pull-up).

---

### Task 1: Project skeleton, test runner, NEC frames

**Files:**
- Create: `.gitignore`, `CMakeLists.txt`, `sdkconfig.defaults`, `partitions.csv`, `components/changer/CMakeLists.txt`, `components/changer/include/nec.h`, `components/changer/nec.c`, `main/CMakeLists.txt`, `main/main.c` (empty `app_main` logging "cdchanger boot"), `test/**` per File Structure, `tools/run_tests.ps1`, `test/main/test_nec.c`

**Interfaces:**
- Produces:
  ```c
  typedef struct { uint16_t hdr_mark, hdr_space, bit_mark, zero_space, one_space, trail_mark; } nec_timing_t;
  extern const nec_timing_t NEC_TIMING_DEFAULT;          // 9000,4500,560,560,1690,560
  #define NEC_FRAME_LEN 67                                // 2 header + 64 bit durations + 1 trail
  size_t nec_encode(const nec_timing_t *t, uint8_t addr, uint8_t cmd, uint16_t *out, size_t cap);
        // out = mark,space,mark,space,...,trail mark; bytes addr,~addr,cmd,~cmd, each LSB-first; returns 67, or 0 if cap < 67
  bool nec_decode(const uint16_t *d, size_t n, uint8_t *addr, uint8_t *cmd);
        // d alternates mark,space starting with mark; tolerant: hdr mark 7000–10000, hdr space 3500–5500,
        // bit mark 300–900, bit space <1100 → 0, 1100–2300 → 1; needs n ≥ 66; false unless both inverse bytes check
  ```

- [ ] **Step 1:** `git init`, write `.gitignore`, project CMake, `sdkconfig.defaults`, `partitions.csv`, and the empty `main.c`. Run `idf.py set-target esp32` then `idf.py build`. Expected: build succeeds.
- [ ] **Step 2: Write failing tests** in `test/main/test_nec.c`:
  - `nec_encode_pioneer_play`: encode(default, 0xA2, 0x17) returns 67; `d[0]==9000, d[1]==4500`; the first address bit (0xA2 LSB = 0) has space 560; the second address bit (1) has space 1690; `d[66]==560`.
  - `nec_encode_cap_too_small`: cap 66 → returns 0.
  - `nec_roundtrip_all_cmds`: for cmd 0..255, decode(encode(0xA2, cmd)) is true with the same addr and cmd.
  - `nec_decode_pioneer_fast_timing`: frame encoded with {8500,4200,650,450,1450,650} decodes to 0xA2/0x41.
  - `nec_decode_rejects_bad_inverse`: flip one bit of ~cmd → false.
  - `nec_decode_rejects_short`: n = 40 → false.
- [ ] **Step 3:** `tools/run_tests.ps1` → FAIL (undefined `nec_encode`). This also proves the runner works.
- [ ] **Step 4:** Implement `nec.c` to the interface above.
- [ ] **Step 5:** `tools/run_tests.ps1` → `6 Tests 0 Failures`, exit 0.
- [ ] **Step 6:** Commit `feat: project skeleton, on-target test runner, NEC frames`.

### Task 2: Key table and disc-select templates

**Files:** Create `components/changer/include/keys.h`, `components/changer/keys.c`, `test/main/test_keys.c`

**Interfaces:**
- Produces:
  ```c
  #define PIONEER_CD_ADDR 0xA2
  typedef enum { CK_0, CK_1, CK_2, CK_3, CK_4, CK_5, CK_6, CK_7, CK_8, CK_9,
                 CK_DISC_SET, CK_TRACK_SET, CK_PLAY, CK_PAUSE, CK_STOP, CK_NEXT, CK_PREV,
                 CK_POWER, CK_DISC_PLUS, CK_COUNT } key_id_t;
  const char *key_name(key_id_t k);                  // "0".."9","DISC_SET","TRACK_SET","PLAY","PAUSE","STOP","NEXT","PREV","POWER","DISC_PLUS"
  bool key_from_name(const char *name, key_id_t *out);
  uint8_t key_default_cmd(key_id_t k);               // values from Global Constraints
  int template_expand(const char *tmpl, int slot, key_id_t *out, int cap);
        // tokens separated by spaces; "{digits}" → decimal digits of slot; others via key_from_name.
        // returns key count; -1 if unknown token, slot outside 1..99, or more than cap keys
  ```

- [ ] **Step 1: Write failing tests:**
  - `keys_default_cmds`: PLAY→0x17, STOP→0x16, PAUSE→0x18, NEXT→0x10, PREV→0x11, DISC_SET→0x41, CK_7→0x07.
  - `keys_name_roundtrip`: for every k < CK_COUNT, `key_from_name(key_name(k))` gives k. `key_from_name("BOGUS")` is false.
  - `template_default_slot_14`: `"{digits} DISC_SET"`, 14 → `[CK_1, CK_4, CK_DISC_SET]`, returns 3.
  - `template_slot_7_with_play`: `"{digits} DISC_SET PLAY"`, 7 → `[CK_7, CK_DISC_SET, CK_PLAY]`.
  - `template_extra_spaces`: `"  {digits}   DISC_SET "` behaves like the default.
  - `template_rejects`: unknown token → -1; slot 0 → -1; slot 100 → -1; cap 2 with 3 keys → -1.
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3:** Implement `keys.c`.
- [ ] **Step 4:** Run → all pass.
- [ ] **Step 5:** Commit `feat: Pioneer key table and disc-select templates`.

### Task 3: Settings (defaults, JSON, NVS)

**Files:** Create `components/changer/include/settings.h`, `components/changer/settings.c`, `test/main/test_settings.c`

**Interfaces:**
- Consumes: `nec_timing_t`, `NEC_TIMING_DEFAULT`, `key_id_t`, `key_name`, `key_from_name`, `key_default_cmd`, `PIONEER_CD_ADDR`, `template_expand`.
- Produces:
  ```c
  #define SLOTS_MAX 50
  #define NAME_MAX_BYTES 48
  #define OVERRIDE_NONE 0xFFFF
  typedef struct {
      uint8_t slot_count;                        // 1..50, default 25
      char names[SLOTS_MAX][NAME_MAX_BYTES + 1]; // all 50 kept even if slot_count is lower
      uint16_t override[CK_COUNT];               // OVERRIDE_NONE or (addr<<8)|cmd
      nec_timing_t timing;
      uint8_t repeat;                            // 1..4, default 2
      uint16_t key_gap_ms;                       // 20..2000, default 150
      char disc_template[64];                    // default "{digits} DISC_SET"
  } settings_t;
  void settings_defaults(settings_t *s);
  void settings_set_name(settings_t *s, int slot /*1-based*/, const char *utf8);  // truncates to ≤48 bytes on a UTF-8 boundary
  void settings_key_code(const settings_t *s, key_id_t k, uint8_t *addr, uint8_t *cmd);
  char *settings_to_json(const settings_t *s);                  // malloc'd; caller frees
  esp_err_t settings_from_json(const char *json, settings_t *s); // all-or-nothing: on any error *s is unchanged, returns ESP_ERR_INVALID_ARG
  esp_err_t settings_init(void);            // nvs_flash_init (erase + retry on NO_FREE_PAGES/NEW_VERSION), load or defaults, create mutex
  settings_t *settings_lock(void);          // take mutex, return the global instance
  void settings_unlock(bool save);          // if save: write settings_to_json as NVS blob "cfg" in namespace "cdc", then give mutex
  ```
- JSON shape (also the backup format):
  ```json
  {"version":1,"slot_count":25,"names":["Abbey Road","",...50 entries],
   "overrides":{"PLAY":{"addr":162,"cmd":23}},
   "timing":{"hdr_mark":9000,"hdr_space":4500,"bit_mark":560,"zero_space":560,"one_space":1690,"trail_mark":560},
   "repeat":2,"key_gap_ms":150,"disc_template":"{digits} DISC_SET"}
  ```
  `settings_from_json` accepts partial objects for PUT `/api/settings`: missing fields keep their current values. A present field must have the right type and range, and `disc_template` must pass `template_expand(t, 25, buf, 8) > 0`.

- [ ] **Step 1: Write failing tests:**
  - `settings_defaults_values`: slot_count 25, repeat 2, key_gap 150, template `"{digits} DISC_SET"`, all overrides NONE, timing == default.
  - `settings_key_code_default_and_override`: PLAY gives A2/17; with override (0xA3<<8)|0x99 it gives A3/99.
  - `settings_name_truncates_utf8`: 60 × "é" (2 bytes each) → stored length 48, valid UTF-8. 47 ASCII + "€" (3 bytes) → stored length 47.
  - `settings_name_keeps_markup_verbatim`: `<script>"x"</script>` is stored byte-for-byte.
  - `settings_json_roundtrip`: change names[0], slot_count 10, override PLAY, repeat 3 → to_json → from_json into fresh defaults → memcmp equal.
  - `settings_names_survive_slot_count_shrink`: name slot 20, set slot_count 10 via JSON, then 25 → slot 20 name still there.
  - `settings_from_json_rejects_and_leaves_untouched`: each of `"{"`, `{"slot_count":0}`, `{"slot_count":"x"}`, `{"repeat":9}`, `{"disc_template":"{digits} NOPE"}`, `{"overrides":{"BOGUS":{"addr":1,"cmd":2}}}` → ESP_ERR_INVALID_ARG and the struct memcmp-equal to before.
  - `settings_partial_update`: `{"key_gap_ms":300}` changes only key_gap_ms.
  - `settings_nvs_persist`: init, lock, set name slot 3, unlock(true); simulate reload by calling the internal load (expose `esp_err_t settings_reload(void)` for tests) → name present. Erase namespace at test start.
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3:** Implement `settings.c` with cJSON.
- [ ] **Step 4:** Run → all pass.
- [ ] **Step 5:** Commit `feat: settings with JSON backup format and NVS persistence`.

### Task 4: SR line driver (RMT on GPIO 4)

**Files:** Create `components/changer/include/sr_line.h`, `components/changer/sr_line.c`, `test/main/test_sr_line.c`

**Interfaces:**
- Consumes: `nec_decode`.
- Produces:
  ```c
  typedef struct { int gpio; bool ignore_own_tx; bool internal_pullup; } sr_line_config_t;  // product: {4,true,false}; tests: {4,false,true}
  typedef struct { bool valid; bool is_nec; uint8_t addr, cmd; uint16_t n; uint32_t at_ms; } sr_heard_t;
  esp_err_t sr_line_init(const sr_line_config_t *cfg);
  esp_err_t sr_line_send(const uint16_t *dur, size_t n, int repeat, uint32_t repeat_gap_ms);
        // blocking; listen-before-talk (≥50 ms idle, else ESP_ERR_TIMEOUT after 1000 ms); thread-safe via mutex
  bool sr_line_wait_frame(sr_heard_t *out, uint32_t timeout_ms);   // next completed RX frame (FreeRTOS queue, depth 8)
  void sr_line_last_heard(sr_heard_t *out);
  bool sr_line_level_high(void);
  void sr_line_set_ignore_own_tx(bool ignore);                    // tests flip this without re-init
  ```
- Approach: TX channel (mem 64 symbols, queue depth 4) and RX channel (mem 64 symbols) on the same gpio. Then `gpio_od_enable`, `gpio_input_enable`, and the pull-up if configured. Use a copy encoder over `rmt_symbol_word_t` built from `dur` (mark = level 0, space = level 1). RX uses `signal_range_min_ns 1000` and `signal_range_max_ns 20000000`. Re-arm `rmt_receive` from a task that consumes the RX-done callback queue. "Idle" for listen-before-talk = no RX edge for 50 ms **and** `gpio_get_level == 1`.

- [ ] **Step 1: Write failing tests** (GPIO 4 unconnected, internal pull-up):
  - `sr_loopback_play`: init `{4,false,true}`, encode A2/17, send repeat 1 → `sr_line_wait_frame(500 ms)` gives is_nec, addr 0xA2, cmd 0x17.
  - `sr_loopback_repeat_2`: send repeat 2 → two frames arrive within 500 ms.
  - `sr_idle_level_high`: `sr_line_level_high()` is true.
  - `sr_send_times_out_when_line_low`: `gpio_set_pull_mode(4, GPIO_PULLDOWN_ONLY)` → send returns ESP_ERR_TIMEOUT within 900–1300 ms. Restore the pull-up afterwards.
  - `sr_ignores_own_tx`: `sr_line_set_ignore_own_tx(true)` → send → `wait_frame(300)` false; set back to false.
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3:** Implement `sr_line.c`.
- [ ] **Step 4:** Run → all pass. If the loopback reads nothing, check that RX was created after TX on the same gpio and that the input buffer is enabled.
- [ ] **Step 5:** Commit `feat: SR line RMT driver with listen-before-talk`.

### Task 5: Command task (keys, disc sequences, disc tracking)

**Files:** Create `components/changer/include/control.h`, `components/changer/control.c`, `test/main/test_control.c`

**Interfaces:**
- Consumes: settings (`settings_lock/unlock`, `settings_key_code`), `template_expand`, `nec_encode`, `sr_line_send`, `sr_line_wait_frame`.
- Produces:
  ```c
  esp_err_t control_init(void);                 // starts sender task (queue depth 1) and listener task
  esp_err_t control_key(key_id_t k);            // ESP_ERR_INVALID_STATE if a job is queued or running
  esp_err_t control_raw(uint8_t addr, uint8_t cmd);
  esp_err_t control_disc(int slot);             // ESP_ERR_INVALID_ARG if slot outside 1..slot_count; else as control_key
  int control_last_disc(void);                  // 0 = unknown
  esp_err_t control_last_result(void);          // result of the most recent job (ESP_OK / ESP_ERR_TIMEOUT)
  ```
- Behavior: a disc job expands the template, sends each key with `repeat` and a 25 ms repeat gap, and waits `key_gap_ms` between keys. On success it sets last_disc. The listener tracks remote-sent digits: it collects digits, and on DISC_SET within 3000 ms of the first digit it sets last_disc if the number is in 1..slot_count. DISC_PLUS increments, wrapping to 1.

- [ ] **Step 1: Write failing tests** (loopback, `ignore_own_tx = false`, so the listener hears the ESP32's own sends):
  - `control_disc_14_sequence`: `control_disc(14)` → frames heard in order: cmd 0x01, 0x04, 0x41 (deduplicate repeats). `control_last_disc()==14`.
  - `control_rejects_while_busy`: `control_disc(3)` then immediately `control_disc(5)` → ESP_ERR_INVALID_STATE. After 2 s, `control_last_disc()==3`.
  - `control_disc_out_of_range`: slot 0 and slot 26 (count 25) → ESP_ERR_INVALID_ARG.
  - `control_tracks_heard_disc`: use `sr_line_send` directly with digit 9 then DISC_SET → `control_last_disc()==9` within 500 ms.
  - `control_override_used`: override PLAY to A2/0x55 → `control_key(CK_PLAY)` → heard cmd 0x55.
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3:** Implement `control.c`.
- [ ] **Step 4:** Run → all pass, together with all earlier tests.
- [ ] **Step 5:** Commit `feat: command task with disc sequences and tracking`.

### Task 6: Firmware app: Wi-Fi, mDNS, HTTP API

**Files:** Create `main/Kconfig.projbuild`, `main/idf_component.yml` (`idf.py add-dependency "espressif/mdns"`), `main/config.h`, `main/web.h`, `main/web.c`, `tools/api_smoke.py`. Modify `main/main.c`, `main/CMakeLists.txt`.

**Interfaces:**
- Consumes: everything in `components/changer`.
- Produces: `esp_err_t web_start(void);` and the routes in spec §5.8:
  - `GET /api/state` → `{"slot_count","names":[first slot_count names],"last_disc","line_high","last_result":"ok|busy|timeout","heard":{"valid","is_nec","addr","cmd","age_ms"},"codes":{"PLAY":{"addr","cmd","overridden"},...}}`
  - `POST /api/key {"key":"PLAY"}`, `POST /api/raw {"addr","cmd"}`, `POST /api/disc {"slot"}` → 202 `{"ok":true}`; 409 `{"error":"busy"}`; 400 `{"error":"..."}`
  - `PUT /api/slot/<n> {"name"}` → 200, or 400 if n outside 1..slot_count
  - `GET /api/settings` → full JSON; `PUT /api/settings` → partial update via `settings_from_json`; 400 on reject
  - `GET /api/backup` → full JSON with `Content-Disposition: attachment; filename="cdchanger-backup.json"`; `POST /api/restore` → 200 or 400
  - Request bodies are capped at 8 KB (413 above).
- `main.c` order: `settings_init` → `sr_line_init({4,true,false})` (log "SR line idle HIGH" or "SR line idle LOW — check wiring") → `control_init` → Wi-Fi STA, reconnecting on `WIFI_EVENT_STA_DISCONNECTED` with 5 s backoff, IP logged → `mdns` hostname `cdchanger` + `_http._tcp` → `web_start`.

- [ ] **Step 1:** Ask the owner to set Wi-Fi: open a terminal for them (`run_in_terminal`, cwd project root) with `. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1; idf.py menuconfig` → "CD Changer" menu. Wait for their confirmation. Do not ask them to paste credentials into chat.
- [ ] **Step 2:** Write `tools/api_smoke.py <host>` (stdlib `urllib` only). It asserts: state has 25 names. Rename slot 3 to `<b>"Kind of Blue"</b> ✓` and read it back verbatim. `POST /api/disc {"slot":0}` → 400; `{"slot":26}` → 400. `PUT /api/slot/26` → 400. Two rapid `POST /api/disc {"slot":2}` → the second is 409. `PUT /api/settings {"repeat":9}` → 400 and repeat still 2. Backup → restore round trip → 200. Restore of `"{"` → 400.
- [ ] **Step 3:** Implement Kconfig, `config.h`, `main.c`, `web.c` (the page route can serve a placeholder until Task 7).
- [ ] **Step 4:** `idf.py -p COM11 build flash`, read the boot log from COM11 (pyserial, 20 s): expect one of the two `SR line idle …` lines (with nothing attached GPIO 4 floats, so either is fine here) and `got ip: x.x.x.x`.
- [ ] **Step 5:** `python tools/api_smoke.py <ip>` → all assertions pass. Also `http://cdchanger.local/api/state` resolves from this PC.
- [ ] **Step 6:** Commit `feat: Wi-Fi, mDNS and JSON API`.

### Task 7: Phone page

**Files:** Create `main/web/index.html`. Modify `main/CMakeLists.txt` (`EMBED_TXTFILES web/index.html`), `main/web.c` (serve it at `/`, and serve `/manifest.json` from a string constant with name "CD Changer", `display: standalone` and an inline SVG data-URI icon).

**Interfaces:**
- Consumes: the API from Task 6 only.

- [ ] **Step 1:** Build the page to spec §5.8:
  - **Main view:** slot list, the "Disc N (last selected)" header, ✎ inline rename (Enter or blur saves; Esc cancels), a fixed transport bar ⏮ ▶ ❚❚ ■ ⏭, and a toast for busy/timeout errors.
  - **Setup view** (gear link): per-key code with Test/Edit/Reset; "Try any command" (address default 0xA2 shown as hex, command 0–255 with ◀/▶ and Send); the "Last heard" line; a line-level indicator; template, key gap, repeat, timing and slot-count fields with Save; Backup download and Restore file upload.
  - All names go into the DOM via `textContent`/`value`, never `innerHTML`. Poll `/api/state` every 2 s while `document.visibilityState === "visible"`. Touch targets are at least 44 px. Light and dark via `prefers-color-scheme`.
- [ ] **Step 2:** Flash, open `http://<ip>/` in the built-in browser at mobile size (375×812). Check: rename slot 1 and reload (persists); a name containing `<b>` shows the literal text; tapping a slot shows "sent" (nothing attached, so 202); the setup Test button returns ok; restore of an invalid file shows an error. Then reset the viewport to desktop.
- [ ] **Step 3:** Commit `feat: phone web page`.

### Task 8: README and bring-up guide

**Files:** Create `README.md`

- [ ] **Step 1:** Write the README, covering:
  - What it is.
  - Parts list: ESP32 board, BSS138 4-channel level shifter, 3.5 mm mono plug lead, two-pin USB adapter.
  - The wiring table from spec §5.1, plus a pointer to `docs/reference/sr-jacks-schematic.png`.
  - Build and flash commands with the IDF v6.1 activation line, and setting Wi-Fi via menuconfig.
  - The bring-up gates from spec §7: multimeter check, boot log "idle HIGH", STOP/PLAY Test buttons, finding the disc template.
  - Troubleshooting: busy/low line, codes not working → timings/repeat → "try any command".
  - Running tests (`tools/run_tests.ps1`, with GPIO 4 unconnected).
- [ ] **Step 2:** Run `tools/run_tests.ps1` once more → all pass. Then `idf.py build` → OK.
- [ ] **Step 3:** Commit `docs: README with wiring and bring-up`.
