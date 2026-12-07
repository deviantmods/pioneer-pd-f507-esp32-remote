"""Smoke-test every API route on a running cdchanger.

Usage: python api_smoke.py HOST [--no-send]   (e.g. cdchanger.local)

Takes a backup first and restores it at the end, so the device's real
names and settings are left as they were.

Without --no-send it transmits real commands (disc 2, PLAY, a raw PLAY):
if the board is wired to the player, the player will act on them. Use
--no-send on a connected player. POWER is never sent.
"""
import json
import sys
import time
import urllib.error
import urllib.request

HOST = sys.argv[1]
SEND = "--no-send" not in sys.argv[2:]
BASE = f"http://{HOST}"
failures = []


def call(method, path, body=None, raw=None):
    data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
    req = urllib.request.Request(BASE + path, data=data, method=method)
    if data is not None:
        req.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(req, timeout=10) as r:
            return r.status, r.read().decode("utf-8"), dict(r.headers)
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode("utf-8"), dict(e.headers)


def check(name, cond, detail=""):
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else f"  -- {detail}"))
    if not cond:
        failures.append(name)


def wait_idle():
    for _ in range(40):
        st, body, _ = call("GET", "/api/state")
        if st == 200 and not json.loads(body).get("busy"):
            return
        time.sleep(0.1)


st, backup, hdr = call("GET", "/api/backup")
check("backup 200", st == 200, st)
check("backup is attachment", "attachment" in hdr.get("Content-Disposition", ""), hdr)
original = backup

try:
    st, body, _ = call("GET", "/api/state")
    state = json.loads(body)
    check("state 200", st == 200, st)
    check("state has 25 names", len(state["names"]) == state["slot_count"] == 25, state.get("slot_count"))
    for k in ("last_disc", "line_high", "can_listen", "last_result", "heard", "codes", "busy"):
        check(f"state has {k}", k in state, list(state))
    check("PLAY code is A2/17", state["codes"]["PLAY"] == {"addr": 0xA2, "cmd": 0x17, "overridden": False},
          state["codes"].get("PLAY"))
    check("POWER code is A2/1C", state["codes"]["POWER"] == {"addr": 0xA2, "cmd": 0x1C, "overridden": False},
          state["codes"].get("POWER"))

    st, body, _ = call("GET", "/api/info")
    info = json.loads(body) if st == 200 else {}
    check("info 200 with version and slot", st == 200 and info.get("version") and info.get("slot", "").startswith("ota_"), body[:120])
    st, body, _ = call("GET", "/api/log")
    check("log 200 and not empty", st == 200 and "cdchanger boot" in body, (st, body[:80]))
    st, _, _ = call("POST", "/api/ota", raw=b"x" * 64)
    check("ota without X-Confirm -> 400", st == 400, st)
    req = urllib.request.Request(BASE + "/api/ota", data=bytes([0xE9]) + bytes(4095), method="POST",
                                 headers={"X-Confirm": "update", "Content-Type": "application/octet-stream"})
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            ota_st, ota_body = r.status, r.read().decode()
    except urllib.error.HTTPError as e:
        ota_st, ota_body = e.code, e.read().decode()
    check("ota with a non-firmware file -> 400", ota_st == 400 and "firmware" in ota_body, (ota_st, ota_body))
    st, body, _ = call("GET", "/api/info")
    check("still running the same firmware after the rejected update",
          st == 200 and json.loads(body).get("slot") == info.get("slot"), body[:120])

    st, page, _ = call("GET", "/")
    check("page has a power button", st == 200 and 'id="power"' in page and 'sendKey("POWER")' in page, st)

    name = '<b>"Kind of Blue"</b> ✓'
    st, body, _ = call("PUT", "/api/slot/3", {"name": name})
    check("rename slot 3 200", st == 200, (st, body))
    st, body, _ = call("GET", "/api/state")
    check("name read back verbatim", json.loads(body)["names"][2] == name, json.loads(body)["names"][2])

    st, _, _ = call("PUT", "/api/slot/26", {"name": "x"})
    check("rename slot 26 -> 400", st == 400, st)
    st, _, _ = call("PUT", "/api/slot/3", raw=b"{")
    check("rename bad json -> 400", st == 400, st)

    wait_idle()
    for slot in (0, 26):
        st, _, _ = call("POST", "/api/disc", {"slot": slot})
        check(f"disc {slot} -> 400", st == 400, st)
    st, _, _ = call("POST", "/api/key", {"key": "BOGUS"})
    check("key BOGUS -> 400", st == 400, st)
    st, _, _ = call("POST", "/api/raw", {"addr": 300, "cmd": 1})
    check("raw addr 300 -> 400", st == 400, st)

    if SEND:
        wait_idle()
        st1, _, _ = call("POST", "/api/disc", {"slot": 2})
        st2, b2, _ = call("POST", "/api/disc", {"slot": 2})
        check("first disc 202", st1 == 202, st1)
        check("second disc 409 busy", st2 == 409 and "busy" in b2, (st2, b2))
        wait_idle()
        st, _, _ = call("POST", "/api/key", {"key": "PLAY"})
        check("key PLAY 202", st == 202, st)
        wait_idle()
        st, _, _ = call("POST", "/api/raw", {"addr": 162, "cmd": 23})
        check("raw 202", st == 202, st)
        wait_idle()
    else:
        print("SKIP sending commands (--no-send)")

    st, _, _ = call("PUT", "/api/settings", {"repeat": 9})
    check("settings repeat 9 -> 400", st == 400, st)
    st, body, _ = call("GET", "/api/settings")
    check("repeat still 2", json.loads(body)["repeat"] == 2, body[:80])
    st, _, _ = call("PUT", "/api/settings", {"key_gap_ms": 200})
    check("settings key_gap 200 -> 200", st == 200, st)

    st, _, _ = call("POST", "/api/restore", raw=b"{")
    check("restore bad json -> 400", st == 400, st)
    for junk in (b"{}", b'{"foo":1}', b'{"version":2,"names":[]}'):
        st, _, _ = call("POST", "/api/restore", raw=junk)
        check(f"restore {junk.decode()} -> 400", st == 400, st)

    # bad slot URLs must not leak memory
    time.sleep(0.5)
    heap0 = json.loads(call("GET", "/api/state")[1])["free_heap"]
    for _ in range(30):
        call("PUT", "/api/slot/abc", raw=b'{"name":"' + b"x" * 4000 + b'"}')
    time.sleep(0.5)
    heap1 = json.loads(call("GET", "/api/state")[1])["free_heap"]
    check("no leak on bad slot URL (<8 KB drop over 30 requests)", heap0 - heap1 < 8192, f"{heap0} -> {heap1}")
    st, _, _ = call("POST", "/api/restore", raw=b"x" * 9000)
    check("oversized body -> 413", st == 413, st)
finally:
    st, _, _ = call("POST", "/api/restore", raw=original.encode())
    check("restore original 200", st == 200, st)
    st, body, _ = call("GET", "/api/backup")
    check("backup round trip identical", json.loads(body) == json.loads(original))

print(f"\n{len(failures)} failures")
sys.exit(1 if failures else 0)
