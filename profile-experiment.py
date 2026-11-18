#!/usr/bin/env python3
"""Run the bounded demo and capture modules/stacks during device initialization."""
import os
import re
from pathlib import Path
import subprocess
import time

root = Path(__file__).resolve().parent
os.chdir(root)
with open("experimental-profile-console.log", "w") as output:
    run = subprocess.Popen(["./run-experimental.sh", "--seconds", "8", "--output",
                            "experimental-profile"], stdout=output, stderr=subprocess.STDOUT)
    # One fixed delay for process creation; the demo has an internal 48-second watchdog.
    time.sleep(5)
    processes = subprocess.check_output(["ps", "-axo", "pid=,comm=,args="], text=True)
    selected = []
    for line in processes.splitlines():
        fields = line.strip().split(None, 2)
        if (len(fields) == 3 and re.match(r"^[A-Za-z]:[\\/]", fields[2])
                and re.search(r"[\\/]d3d11-demo\.exe(?: |$)", fields[2], re.I)):
            selected.append(int(fields[0]))
            print(line, flush=True)
    (root / "experimental-processes.txt").write_text(
        "\n".join(line for line in processes.splitlines() if "d3d11-demo.exe" in line))
    for pid in selected:
        mapped = subprocess.run(["lsof", "-p", str(pid), "-Fn"], capture_output=True, text=True, timeout=10)
        (root / f"experimental-modules-{pid}.txt").write_text(mapped.stdout)
        print("\n".join(line for line in mapped.stdout.splitlines() if "D3DMetal" in line), flush=True)
        subprocess.run(["sample", str(pid), "1", "10", "-file",
                        str(root / f"experimental-sample-{pid}.txt")], timeout=20)
    print("demo exit:", run.wait(timeout=65), flush=True)
