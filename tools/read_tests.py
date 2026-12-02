"""Reset the ESP32 on PORT, capture Unity output until TESTS_DONE.

Exit 0 only if the Unity summary reports 0 Failures.
Usage: python read_tests.py PORT [timeout_s]
"""
import re
import sys
import time

import serial

port = sys.argv[1]
timeout = float(sys.argv[2]) if len(sys.argv) > 2 else 90

with serial.Serial(port, 115200, timeout=0.2) as s:
    # EN low via RTS, IO0 high via DTR=False -> normal boot
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.reset_input_buffer()
    s.rts = False
    buf = ""
    end = time.time() + timeout
    while time.time() < end:
        chunk = s.read(4096).decode("utf-8", "replace")
        if chunk:
            sys.stdout.write(chunk)
            sys.stdout.flush()
            buf += chunk
            if "TESTS_DONE" in buf:
                break
    else:
        print("\nread_tests: TIMEOUT waiting for TESTS_DONE")
        sys.exit(2)

m = re.search(r"(\d+) Tests (\d+) Failures (\d+) Ignored", buf)
if not m:
    print("read_tests: no Unity summary found")
    sys.exit(3)
sys.exit(0 if m.group(2) == "0" else 1)
