#!/usr/bin/env python3
"""Export a completed Moonlight video statistics block without raw log data."""

import argparse
import os
import re
from pathlib import Path


DECIMAL = r"[0-9]+(?:\.[0-9]+)?"
FINAL_METRIC = "Average rendering time (including monitor V-sync latency)"
METRICS = (
    re.compile(rf"(?:Incoming frame rate from network|Decoding frame rate|Rendering frame rate): {DECIMAL} FPS"),
    re.compile(rf"Host processing latency min/max/average: {DECIMAL}/{DECIMAL}/{DECIMAL} ms"),
    re.compile(rf"Frames dropped (?:by your network connection|due to network jitter): {DECIMAL}%"),
    re.compile(rf"Average network latency: (?:N/A|{DECIMAL} ms \(variance: {DECIMAL} ms\))"),
    re.compile(rf"(?:Average decoding time|Average frame queue delay|{re.escape(FINAL_METRIC)}): {DECIMAL} ms"),
)


def latest_user_log():
    """Find the newest regular Moonlight log owned by the current user."""
    logs = [
        log for log in Path("/private/tmp").glob("Moonlight-*.log")
        if not log.is_symlink() and log.is_file() and log.stat().st_uid == os.getuid()
    ]
    return max(logs, default=None, key=lambda log: log.stat().st_mtime_ns)


def extract_stats(lines):
    """Return the metrics from the last complete statistics block."""
    latest = []
    current = None
    for raw_line in lines:
        line = raw_line.strip()
        if line == "Global video stats":
            current = []
        elif current is not None and any(metric.fullmatch(line) for metric in METRICS):
            current.append(line)
            if line.startswith(FINAL_METRIC + ":"):
                latest = current
                current = None
    return latest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", nargs="?", type=Path, help="log file (defaults to the newest macOS Moonlight log)")
    parser.add_argument("--output", type=Path, help="write to a new file instead of stdout")
    args = parser.parse_args()
    try:
        log = args.log or latest_user_log()
        if log is None:
            parser.error("no Moonlight log found; supply its path explicitly")
        with log.open(encoding="utf-8", errors="replace") as source:
            stats = extract_stats(source)
        if not stats:
            parser.error("no completed statistics block found; end the stream and try again")
        report = "Global video stats\n" + "\n".join(stats) + "\n"
        if args.output is None:
            print(report, end="")
        else:
            with os.fdopen(os.open(args.output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", encoding="utf-8") as output:
                output.write(report)
    except OSError as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
