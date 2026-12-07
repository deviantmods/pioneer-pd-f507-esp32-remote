# Track lists and album covers — Design

Date: 2026-12-06
Status: approach approved by owner ("quite doable" setup, with album art)

## Intent

Show each disc's track list and album cover on the phone page, and let
the owner tap a track to play it. The lookup happens when a disc is
renamed, plus a one-off "look up all" for the existing 25 discs.

## Constraints

- The board is send-only (2N5551 wiring). The player reports nothing, so
  "now playing" can only ever be a best guess ("last selected"), like the
  disc indicator.
- The board is installed in the changer. Updates go over Wi-Fi (OTA), and
  on-target tests can't use the signal line while it's wired.
- NVS partition is 64 KB (settings JSON about 3–4 KB plus Wi-Fi data).

## Approaches considered

| Approach | Trade-off | Decision |
|---|---|---|
| **Phone looks up MusicBrainz, board stores the chosen result** | Phone has internet and a browser; board stays simple; needs the phone online when looking up | **Chosen** |
| Board looks up MusicBrainz itself (HTTPS) | TLS, certificate bundle, large JSON on the ESP32; no way to show a picker | Rejected |
| Automatic best match, no picker | Wrong edition = "play track 7" plays the wrong song | Rejected; owner picks |

## Design

### Data (board)

Per slot, one NVS blob (`cdca` namespace, key `alb<NN>`), compact JSON:

```json
{"mbid":"<release id or empty>","rg":"<release-group id or empty>",
 "tracks":[{"t":"Title","s":245}, ...]}
```

- `mbid` / `rg`: 36-char UUIDs or empty (typed-in lists have none).
- Up to 60 tracks. Title is at most 80 bytes, truncated on a UTF-8
  boundary. `s` is the length in seconds, 0..7200 (0 = unknown).
- Validation is all-or-nothing; the stored form is re-serialized
  (normalized).
- 25 typical albums take about 15–20 KB, which fits beside the settings.

### Playing a track

- New settings: `track_template` (default `"{digits} TRACK_SET"`) and
  `disc_load_ms` (default 8000, range 0..30000).
- A pure planning function turns (settings, slot?, track?) into steps of
  (addr, cmd, wait before), so the logic is testable without the line.
- Track only: the track template.
- Disc and track: if the slot is the last selected disc, track only.
  Otherwise the disc template, wait `disc_load_ms`, then the track
  template, as one job, so nothing can interleave.
- `last_track`: set by track jobs; a disc job sets it to 1; NEXT adds 1;
  PREV subtracts 1 (minimum 1). Reported in `/api/state`.

### API

| Method | Path | Notes |
|---|---|---|
| POST | `/api/disc` `{"slot":5,"track":7}` | `track` optional (existing route) |
| POST | `/api/track` `{"track":7}` | track on the current disc |
| GET | `/api/albums` | `{"5":{"mbid":"…","rg":"…","n":12}, …}` for slots with info |
| GET / PUT / DELETE | `/api/album/<n>` | one slot's album JSON |
| GET | `/api/backup` | adds `"albums":{"5":{…}}` |
| POST | `/api/restore` | if `albums` is present, validates all, then replaces all; body limit raised to 48 KB |

### Page

- **Main list:** a cover thumbnail (Cover Art Archive `front-250`, hidden
  if missing), and a ♫ button that opens the album view.
- **Album view:** large cover, name, numbered tracks with lengths. Tap a
  track to play it. Buttons: Find album info, Type track list, Remove
  info.
- **Picker:** MusicBrainz search for "Artist - Album" (artist "Various"
  becomes "Various Artists"; plain-text search as fallback). Up to 8
  candidates, each showing cover, title, artist, year, country, format
  and track count. If the chosen release has several discs, ask which
  one (guessed from "disk 1" / "disc 2" in the name).
- **When lookup happens:** after a rename to a new non-empty name;
  Setup → "Look up all missing" goes through slots that have a name but
  no info, one picker at a time (Skip / Stop).
- MusicBrainz requests are queued at least 1.1 s apart.
- **Header:** "Disc 5 · track 3 · Title (last selected)".

### Tests

- Tag line-using tests `[hw]`. When GPIO 4 is wired, the test app runs
  everything except `[hw]`.
- New on-target logic tests: album validation and normalization, NVS
  round-trip and summary, track/disc+track step planning, settings
  defaults and range checks for the new fields.
- Smoke test: album PUT/GET/DELETE, bad album → 400, backup includes
  albums, restore round-trip.

## Left to the builder

- Page styling within the existing look; picker as an overlay.
- MusicBrainz query details beyond the rules above.
