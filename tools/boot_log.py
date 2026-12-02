"""Reset the ESP32 on PORT and print its log for SECONDS.

Usage: python boot_log.py PORT [seconds] [filter-regex]
"""
import re
import sys
import time

import serial

port = sys.argv[1]
secs = float(sys.argv[2]) if len(sys.argv) > 2 else 15
pat = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None

with serial.Serial(port, 115200, timeout=0.2) as s:
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.reset_input_buffer()
    s.rts = False
    buf = b""
    end = time.time() + secs
    while time.time() < end:
        buf += s.read(4096)
for line in buf.decode("utf-8", "replace").splitlines():
    if pat is None or pat.search(line):
        print(line)
