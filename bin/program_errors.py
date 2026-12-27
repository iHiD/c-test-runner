#!/usr/bin/env python3

# Synopsis:
# Send a program's errors to the caller as error_raised and error_frame_added events.

# Usage:
# program_errors.py compile <program-dir> <compiler-output-file>
#   Sends one event for each error in the SARIF files that gcc wrote in the folder.
# program_errors.py crash <program-dir> <crash-report-file>
#   Sends the signal that stopped the program, or the assertion that failed,
#   and the places in main.c that were running.

# Environment:
# INTEROP_CALLS is the path of the pipe the events are written to.

import glob
import json
import os
import re
import signal
import subprocess
import sys

ENTRY_FILE = "main.c"
DIAGNOSTIC_HEADER = re.compile(r"^(?P<file>[^\s:]+):(?P<line>\d+):(?P<column>\d+): (?P<level>error|fatal error|warning|note): ")
CONTEXT_HEADER = re.compile(r"^[^\s:]+: (?:In function|At top level)")


def escape(field):
    return str(field).replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")


def send(events):
    calls = os.environ.get("INTEROP_CALLS")
    if not calls or not events:
        return
    with open(calls, "w") as pipe:
        for event in events:
            pipe.write("\t".join(escape(field) for field in event) + "\n")


def error_raised(kind, line, error_type, message, **pairs):
    event = ["@error_raised", kind, line or "", error_type, message]
    for name, value in pairs.items():
        if value not in (None, ""):
            event += [name, value]
    return event


# Each diagnostic in the compiler's text output, keyed by its file, line and column.
# A diagnostic's text runs until the next error or warning, and includes its notes.
def diagnostic_texts(output):
    texts = {}
    current = None
    for line in output.splitlines():
        header = DIAGNOSTIC_HEADER.match(line)
        if CONTEXT_HEADER.match(line) or (header and header["level"] != "note"):
            current = None
        if header and header["level"] in ("error", "fatal error"):
            current = []
            texts.setdefault((os.path.basename(header["file"]), int(header["line"]), int(header["column"])), current)
        if current is not None:
            current.append(line)
    return {key: "\n".join(lines) for key, lines in texts.items()}


def compile_errors(program_dir, output):
    texts = diagnostic_texts(output)
    events = []
    for path in sorted(glob.glob(os.path.join(program_dir, "*.sarif"))):
        with open(path) as sarif:
            runs = json.load(sarif).get("runs", [])
        for run in runs:
            for result in run.get("results", []):
                if result.get("level") != "error":
                    continue
                location = (result.get("locations") or [{}])[0].get("physicalLocation", {})
                file = os.path.basename(location.get("artifactLocation", {}).get("uri", ""))
                region = location.get("region", {})
                line, column = region.get("startLine"), region.get("startColumn")
                end_column = region.get("endColumn")
                events.append(error_raised(
                    "compile", line, "", result.get("message", {}).get("text", ""),
                    file=file,
                    start_column=column,
                    end_line=region.get("endLine", line) if end_column else None,
                    end_column=end_column - 1 if end_column else None,
                    raw=texts.get((file, line, column), ""),
                ))
    # A failed link, or a compiler that stopped before it wrote its report, names no error of its own.
    if not events:
        events.append(error_raised("compile", None, "", output.strip(), raw=output.strip()))
    return events


def crash_error(program_dir, report):
    lines = report.splitlines()
    if not lines:
        return []
    signal_number = int(lines[0], 16)
    try:
        signal_name = signal.Signals(signal_number).name
    except ValueError:
        signal_name = f"signal {signal_number}"
    message = signal.strsignal(signal_number) or signal_name
    addresses = lines[1:]
    if addresses and addresses[0].startswith("assertion "):
        message = "Assertion failed: " + addresses.pop(0)[len("assertion "):]

    frames = []
    if addresses:
        places = subprocess.run(
            ["addr2line", "--functions", "--exe", os.path.join(program_dir, "program"), *addresses],
            capture_output=True, text=True,
        ).stdout.splitlines()
        for function, place in zip(places[0::2], places[1::2]):
            file, _, line = place.partition(":")
            line = line.split(" ")[0]
            if os.path.basename(file) == ENTRY_FILE and line.isdigit() and int(line) > 0:
                frames.append((int(line), ENTRY_FILE, function))

    line = frames[0][0] if frames else None
    events = [error_raised("runtime", line, signal_name, message, file=ENTRY_FILE if frames else None)]
    events += [["@error_frame_added", frame_line, file, function] for frame_line, file, function in frames]
    return events


def main():
    mode, program_dir, path = sys.argv[1:4]
    with open(path, errors="replace") as source:
        content = source.read()
    events = compile_errors(program_dir, content) if mode == "compile" else crash_error(program_dir, content)
    send(events)


if __name__ == "__main__":
    main()
