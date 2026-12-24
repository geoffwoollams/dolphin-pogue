#!/usr/bin/env python3
"""Runs dolphin-pogue and times its end: ends.py FILE PROGRAM ARGUMENT...

FILE gets the milliseconds from when the log says that it ends to when the process is gone. With TERM_AT it is sent SIGTERM
once the log has that text, and the time is from there. The log is in DOLPHIN_POGUE_DATA."""
import os
import subprocess
import sys
import time

log, term_at = os.path.join(os.environ["DOLPHIN_POGUE_DATA"], "log.txt"), os.environ.get("TERM_AT")
if os.path.exists(log): os.unlink(log)
process, since = subprocess.Popen(sys.argv[2:]), None
while process.poll() is None:
    if since is None and os.path.exists(log):
        with open(log, errors="replace") as file: lines = file.read().split("\n")
        if any(term_at in line for line in lines) if term_at else "ending" in lines or "told to end" in lines:
            since = time.monotonic()
            if term_at: process.terminate()
    time.sleep(0.004)
with open(sys.argv[1], "w") as file: print(round((time.monotonic() - since) * 1000) if since else 99999, file=file)
sys.exit(process.returncode if process.returncode >= 0 else 128 - process.returncode)
