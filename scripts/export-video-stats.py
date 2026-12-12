#!/usr/bin/env python3
"""Export a completed Moonlight video statistics block without raw log data."""

import argparse
import os
import re
import stat
import subprocess
import sys
import time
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


def user_logs(directory):
    """Yield paths and modification times for this user's Moonlight logs."""
    for log in directory.glob("Moonlight-*.log"):
        if not re.fullmatch(r"Moonlight-[0-9]+\.log", log.name):
            continue
        try:
            details = log.lstat()
        except FileNotFoundError:
            continue
        if stat.S_ISREG(details.st_mode) and details.st_uid == os.getuid():
            yield log, details.st_mtime_ns


def stats_blocks(lines):
    """Yield complete statistics with their ending line number."""
    current = None
    for number, raw_line in enumerate(lines, 1):
        line = raw_line.strip()
        if line == "Global video stats":
            current = []
        elif current is not None and any(metric.fullmatch(line) for metric in METRICS):
            current.append(line)
            if line.startswith(FINAL_METRIC + ":"):
                yield number, current
                current = None


def write_report(output, report):
    if output is None:
        print(report, end="")
    else:
        with os.fdopen(os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", encoding="utf-8") as file:
            file.write(report)


def send_report(host, filename, report):
    # The filename comes from a checked log name and a numeric line index.
    remote = (
        'umask 077; cd "$HOME" && mkdir -p moonlight-stats && cd moonlight-stats && '
        'tmp=$(mktemp .report.XXXXXX) || exit 1; '
        'trap \'rm -f "$tmp"\' EXIT; '
        f'cat > "$tmp" && mv -f "$tmp" "{filename}"'
    )
    try:
        return subprocess.run(
            ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=5",
             "-o", "StrictHostKeyChecking=yes", "-o", "IdentitiesOnly=yes", "--", host, remote],
            input=report, text=True, check=False, timeout=10,
        ).returncode == 0
    except subprocess.TimeoutExpired:
        return False


def watch(log_directory, destination, send_to=None):
    """Export each completed block to the chosen directory once."""
    previous = {}
    pending = {}
    sent = set()
    retry_at = 0
    while True:
        current = dict(user_logs(log_directory))
        for log, modified in current.items():
            if previous.get(log) == modified:
                continue
            try:
                source = log.open(encoding="utf-8", errors="replace")
            except FileNotFoundError:
                continue
            with source:
                for number, metrics in stats_blocks(source):
                    result = "Global video stats\n" + "\n".join(metrics) + "\n"
                    output = destination / f"{log.stem}-{number}-stats.txt"
                    try:
                        write_report(output, result)
                    except FileExistsError:
                        pass
                    else:
                        print(output, flush=True)
                    if send_to is not None and output.name not in sent:
                        pending[output.name] = result
        previous = current
        if pending and time.monotonic() >= retry_at:
            for filename, report in list(pending.items()):
                if not send_report(send_to, filename, report):
                    print("SSH upload failed. Local reports are available. Retrying in 30 seconds.", file=sys.stderr)
                    retry_at = time.monotonic() + 30
                    break
                sent.add(filename)
                del pending[filename]
        time.sleep(5)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", nargs="?", type=Path, help="log file (defaults to the newest macOS Moonlight log)")
    output_options = parser.add_mutually_exclusive_group()
    output_options.add_argument("--output", type=Path, help="write to a new file instead of stdout")
    output_options.add_argument("--watch", type=Path, metavar="DIRECTORY", help="export completed Mac streams as reports in an existing directory")
    parser.add_argument("--send-to", metavar="USER@HOST", help="with --watch, send metrics to ~/moonlight-stats over trusted SSH")
    args = parser.parse_args()
    if args.send_to is not None and (
        args.watch is None or not re.fullmatch(r"[a-zA-Z0-9_][a-zA-Z0-9_.-]*@[a-zA-Z0-9][a-zA-Z0-9.-]*", args.send_to)
    ):
        parser.error("--send-to requires --watch and a user@host SSH destination")
    log_directory = Path("/private/tmp")
    try:
        if args.watch is not None:
            if args.log is not None:
                parser.error("omit the explicit log path when using --watch")
            if not args.watch.is_dir():
                parser.error("--watch requires an existing report directory")
            watch(log_directory, args.watch, args.send_to)
            return
        log = args.log
        if log is None:
            log, _ = max(user_logs(log_directory), key=lambda entry: entry[1], default=(None, 0))
        if log is None:
            parser.error("no Moonlight log found; supply its path explicitly")
        stats = []
        with log.open(encoding="utf-8", errors="replace") as source:
            for _, block in stats_blocks(source):
                stats = block
        if not stats:
            parser.error("no completed statistics block found; end the stream and try again")
        write_report(args.output, "Global video stats\n" + "\n".join(stats) + "\n")
    except KeyboardInterrupt:
        pass
    except OSError as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
