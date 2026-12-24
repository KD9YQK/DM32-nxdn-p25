#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Create a standalone DM32 Signal Tools artifact, never a Full update."""
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TREE = ROOT / "build/current-modem-free"
DIST = ROOT / "build/signal-tools-dist"


def package(commit, epoch):
    if not re.fullmatch("[0-9a-f]{40}", commit):
        raise ValueError("expected the full git commit")
    version = commit[:8] + "-sig"
    image = TREE / "build/dm32/rfoundry_dm32.bin"
    data = image.read_bytes()
    if version.encode() + b"\0" not in data:
        raise ValueError("binary version mismatch, rebuild with --signal-tools")
    cfg = (TREE / "signal-tools-build-config.txt").read_text().splitlines()
    enabled = [x[:-2] for x in cfg if x.endswith("=y")]
    disabled = [x[:-2] for x in cfg if x.endswith("=n")]
    required = {"DMR", "P25", "NXDN", "YSF", "M17", "DSTAR", "HOSTLINK", "CPS_OPENFW",
                "SATELLITE_TLE", "MONITOR_SCAN", "CW"}
    forbidden = {"HOTSPOT", "HOTSPOT_M17", "HOTSPOT_SPLIT", "NET_PPP", "DMR_IP_GATEWAY"}
    if not required.issubset(enabled) or not forbidden.issubset(disabled) or "TETRA" in enabled:
        raise ValueError("wrong DM32 Signal Tools feature set")
    compiler = subprocess.check_output([ROOT / "toolchain/bin/csky-elf-gcc", "--version"],
                                       text=True).splitlines()[0]
    with tempfile.TemporaryDirectory() as out:
        # Reuse RadioFoundry's range checks, image validation and factory codec exclusion.
        subprocess.run([sys.executable, TREE / "tools/release.py", "--board", "dm32",
                        "--git", commit, "--version", version, "--features", ",".join(enabled),
                        "--toolchain", compiler, "--bin", image, "--out", out], check=True)
        name = "rfoundry-dm32-" + version
        manifest = json.loads((Path(out) / (name + ".json")).read_text())
        if (manifest["board"] != "dm32" or manifest["version"] != version or
                manifest["git_full"] != commit or manifest["codec"]["included"] is not False or
                manifest["image"]["file"] != name + ".bin" or manifest["image"]["size"] != len(data) or
                manifest["image"]["sha256"] != hashlib.sha256(data).hexdigest()):
            raise ValueError("manifest does not match the codec-free DM32 binary")
    manifest.update(variant="signal-tools", git_time=int(epoch), off=",".join(disabled),
                    features=",".join([*enabled, "SIGNAL_TOOLS"]))
    files = {name + ".bin": data, name + ".json": (json.dumps(manifest, indent=2) + "\n").encode(),
             "README.md": (ROOT / "experiments/signal-tools/RX-FOCUS.md").read_bytes()}
    dest = DIST / version
    dest.mkdir(parents=True, exist_ok=True)
    for filename, content in files.items():
        (dest / filename).write_bytes(content)
    (dest / "SHA256SUMS").write_text("".join(
        f"{hashlib.sha256(data).hexdigest()}  {filename}\n" for filename, data in sorted(files.items())))
    print(dest)


if __name__ == "__main__":
    sha, timestamp = subprocess.check_output(
        ["git", "log", "-1", "--format=%H %ct", "HEAD"], cwd=ROOT, text=True).split()
    package(sha, timestamp)
