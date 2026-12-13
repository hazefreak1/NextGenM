#!/usr/bin/env python3
"""Watchdog: keeps a PS5 title running, restarts it after a crash.

  ngm_watch.py <ps5-ip> [TITLE_ID] [--every SEC] [--grace SEC] [--once]

Every --every seconds (default 5) it asks ngm-probe for the process list. If no
eboot.bin of TITLE_ID (default PPSA38500) is running, it logs the time and
starts the title with the probe's "launch" command, then waits --grace seconds
(default 90) for it to come up before checking again. --once checks a single
time and exits (exit code 0 = running, 2 = restarted, 1 = error).

Needs ngm-probe 2 with the app commands (port 9050). Log: ~/nextgenm-logs/watch.log
"""
import datetime
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ngm_probe  # noqa: E402

LOG = os.path.join(os.path.expanduser("~"), "nextgenm-logs", "watch.log")


def log(msg):
    line = f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S} {msg}"
    print(line, flush=True)
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    with open(LOG, "a", encoding="utf-8") as fh:
        fh.write(line + "\n")


def running_pid(ip, title):
    """pid of the title's eboot.bin, 0 if not running. Raises OSError if the probe is unreachable."""
    s, f = ngm_probe.connect(ip)
    try:
        listing = ngm_probe.command(s, f, "ps")
    finally:
        s.close()
    short = title[-5:]  # the probe's ps shows the title id's digits (e.g. 38500)
    for row in listing.splitlines():
        parts = row.split()
        if len(parts) >= 3 and parts[2] == "eboot.bin" and (parts[1] == title or parts[1].endswith(short)):
            return int(parts[0])
    return 0


def launch(ip, title):
    s, f = ngm_probe.connect(ip)
    try:
        return ngm_probe.command(s, f, f"launch {title}")
    finally:
        s.close()


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    if not args:
        raise SystemExit(__doc__)
    ip = args[0]
    title = args[1] if len(args) > 1 else "PPSA38500"

    def opt(name, default):
        if name in argv:
            return float(argv[argv.index(name) + 1])
        return default

    every, grace, once = opt("--every", 5.0), opt("--grace", 90.0), "--once" in argv
    last_pid = None
    while True:
        try:
            pid = running_pid(ip, title)
        except (OSError, SystemExit) as e:
            log(f"probe nicht erreichbar: {e}")
            if once:
                return 1
            time.sleep(every)
            continue
        if pid:
            if pid != last_pid:
                log(f"{title} läuft (PID {pid})")
                last_pid = pid
            if once:
                return 0
        else:
            log(f"{title} läuft nicht (zuletzt PID {last_pid}) – starte neu")
            answer = launch(ip, title)
            log(f"launch: {answer}")
            last_pid = None
            if once:
                return 2 if str(answer).startswith("OK") else 1
            time.sleep(grace)
            continue
        time.sleep(every)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
