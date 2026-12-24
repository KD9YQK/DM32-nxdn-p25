#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Bundle the matching DM-32UV codeplug editor, retaining the companion site's CHIRP and PIN support."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "integration/cps"
BASE = "ec62a1ef36c273dc54f0ac5f5da6e29aca47f5bc"
URL = "https://github.com/donttellmeimcute/dm32-web-cps-flasher.git"
INSTRUCTIONS = """DM-32UV and DM-36 Codeplug Editor / Editor de codeplug DM-32UV y DM-36

Extract this folder, then run / Descomprime esta carpeta y ejecuta:
  python3 -m http.server 8000 --bind 127.0.0.1
Windows:
  py -m http.server 8000 --bind 127.0.0.1
Español: http://localhost:8000/codeplug/
English: http://localhost:8000/en/codeplug/
Open in Chrome or Edge. Use the programming cable with the radio booted normally.
"""


def package(out, source=URL, firmware_dir=ROOT / "dist"):
    strings = json.loads((ASSETS / "strings.json").read_text())
    # Each editor feature's strings (strings-<feature>.json) are read after strings.json and may override its texts
    for extra in sorted(ASSETS.glob("strings-*.json")):
        more = json.loads(extra.read_text())
        for lang in strings:
            strings[lang].update(more.get(lang, {}))
    editor_source = ROOT / "build/current/site"
    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp)
        def git(*args):
            subprocess.run(["git", "-C", tree, *args], check=True)
        git("init", "-q")
        git("fetch", "-q", "--depth=1", str(source), BASE)
        git("checkout", "-q", "--detach", BASE)
        git("apply", str(ASSETS / "editor.patch"))
        git("apply", str(ASSETS / "auto-digital.patch"))
        git("apply", str(ASSETS / "m17-destinations.patch"))
        git("apply", str(ASSETS / "authorized-cps-key-read.patch"))
        git("apply", str(ASSETS / "channel-transfer.patch"))
        git("apply", str(ASSETS / "restricted-write-baseline.patch"))
        git("apply", str(ASSETS / "fm-mdc-editor.patch"))
        git("apply", str(ASSETS / "portable-clone.patch"))
        git("apply", str(ASSETS / "ysf-auto-deviation.patch"))
        git("apply", str(ASSETS / "p25-csv-clone-theme.patch"))
        git("apply", str(ASSETS / "privacy-workflow.patch"))
        # Keep the pinned editor's release checks while admitting the matching
        # Phase 2 variant's explicit sha-p25p2 version alongside normal presets.
        git("apply", str(ASSETS / "phase2-release-catalog.patch"))
        # The pinned editor reads a stock DCS word as a decimal number; the stock radio stores BCD nibbles (#338)
        git("apply", str(ASSETS / "stock-dcs-bcd.patch"))
        git("apply", "-C1", str(ASSETS / "dpmr446.patch"))
        subprocess.run(["node", "--test", str(tree / "tests/dpmr446.test.mjs")], check=True)
        for name in ("static/js/codeplug/protected-backup.js", "static/js/editor/protectedpart.js"):
            shutil.copyfile(editor_source / name, tree / name)
        git("apply", str(ASSETS / "tier3-dialing.patch"))
        shutil.copyfile(ASSETS / "tier3-dialing.test.mjs", tree / "tests/tier3-dialing.test.mjs")
        subprocess.run(["node", "--test", str(tree / "tests/tier3-dialing.test.mjs")], check=True)
        git("apply", "-C1", str(ASSETS / "p25-adp.patch"))
        git("apply", str(ASSETS / "capacity-plus.patch"))
        shutil.copyfile(ASSETS / "capacity-plus.test.mjs", tree / "tests/capacity-plus.test.mjs")
        subprocess.run(["node", "--test", str(tree / "tests/capacity-plus.test.mjs")], check=True)
        shutil.copyfile(ASSETS / "p25-adp.test.mjs", tree / "tests/p25-adp.test.mjs")
        subprocess.run(["node", "--test", str(tree / "tests/p25-adp.test.mjs")], check=True)
        # Channel networks: the Networks tab, a channel's network and hotspot prefix, the networks file and DMRGateway
        # imports (records the firmware built with --extension networks reads)
        git("apply", str(ASSETS / "networks.patch"))
        # The Channels tab's mode tabs: All, and a tab per mode with its own fields
        git("apply", str(ASSETS / "channel-tabs.patch"))
        # Share the YSF channel format with the firmware tree. The offline editor has a separate CSV schema.
        ysf_module = "static/js/codeplug/mode_ysf.js"
        shutil.copyfile(editor_source / ysf_module, tree / ysf_module)
        git("apply", str(ASSETS / "ysf-room-csv.patch"))
        git("apply", "-C1", str(ASSETS / "nxdn-scrambler.patch"))
        shutil.copyfile(ASSETS / "nxdn-scrambler.test.mjs", tree / "tests/nxdn-scrambler.test.mjs")
        subprocess.run(["node", "--test", str(tree / "tests/nxdn-scrambler.test.mjs")], check=True)
        git("apply", str(ASSETS / "tetra-channels.patch"))
        shutil.copyfile(ASSETS / "tetra-channels.test.mjs", tree / "tests/tetra-channels.test.mjs")
        subprocess.run(["node", "--test", str(tree / "tests/tetra-channels.test.mjs"),
                        str(tree / "tests/channel-tabs.test.mjs")], check=True)
        # The matching package uses the same default signal tools as this firmware.
        shutil.copyfile(ASSETS / "signal-tools-custommodes.js", tree / "static/js/flasher/custommodes.js")
        git("apply", str(ASSETS / "privacy-session.patch"))
        shutil.copyfile(ASSETS / "privacy-session.js", tree / "static/js/editor/privacy-session.js")
        shutil.copyfile(ASSETS / "privacy-session.test.mjs", tree / "tests/privacy-session.test.mjs")
        subprocess.run(["node", "--test", str(tree / "tests/privacy-session.test.mjs")], check=True)
        # The pinned editor predates the DM-36. Its offline catalog drives serial identification.
        catalog_file = tree / "data/radios.json"
        catalog = json.loads(catalog_file.read_text())
        catalog["radios"].append(json.loads((ASSETS / "dm36-radio.json").read_text()))
        catalog_file.write_text(json.dumps(catalog, indent=1) + "\n")
        manifests = sorted(firmware_dir.resolve().glob("rfoundry-dm32-*.json"))
        if not manifests:
            raise ValueError(f"No firmware manifests in {firmware_dir}")
        # Bind the offline release inventory and both footer stamps to the firmware being published.
        subprocess.run([sys.executable, tree / "tools/set_firmware.py", *manifests], check=True)
        for lang, name in (("es", "codeplug/index.html"), ("en", "en/codeplug/index.html")):
            p = tree / name
            html = p.read_text()
            mark = re.search(r'(<script type="application/json" id="i18n">)(.*?)(</script>)', html, re.S)
            if not mark:
                raise ValueError(f"Missing editor translations in {name}")
            labels = json.loads(mark[2])
            labels.update(strings[lang])
            privacy_labels = json.loads((editor_source / f"i18n/{lang}.json").read_text())
            labels.update({key: value for key, value in privacy_labels.items()
                           if key.startswith(("editor.protected.", "editor.bulk_", "editor.keys.bulk_arc4",
                                              "editor.csv.err.privacy_", "editor.ysf.room"))
                           or key in ("editor.csv.save_privacy", "editor.problem.ysf_room")})
            html = html[:mark.start(2)] + json.dumps(labels, ensure_ascii=False) + html[mark.end(2):]
            html = re.sub(r'<script[^>]*src="[^"]*/(?:pwa|kofi-supporters|visit-counter)\.js[^"]*"[^>]*></script>', "", html)
            p.write_text(html)
        # Test the actual modules shipped to users as well as their firmware-source equivalents.
        suite = (editor_source / "tests/p25-lists.test.mjs").read_text()
        test_path = tree / "tests/release-lists.test.mjs"
        test_path.write_text(suite)
        write_test = tree / "tests/release-file-write.test.mjs"
        write_test.write_bytes((ASSETS / "file-write.test.mjs").read_bytes())
        auto_test = tree / "tests/auto-digital.test.mjs"
        auto_test.write_bytes((ASSETS / auto_test.name).read_bytes())
        transfer_test = tree / "tests/channel-transfer.test.mjs"
        transfer_test.write_bytes((ASSETS / transfer_test.name).read_bytes())
        tools_test = tree / "tests/signal-tools.test.mjs"
        tools_test.write_bytes((ASSETS / tools_test.name).read_bytes())
        ysf_test = tree / "tests/ysf-deviation.test.mjs"
        ysf_test.write_bytes((editor_source / "tests" / ysf_test.name).read_bytes())
        subprocess.run(["node", "--test", str(test_path), str(write_test), str(auto_test), str(transfer_test), str(ysf_test), str(tools_test),
                        str(tree / "generator/optional-read-pin.test.mjs"), str(tree / "tests/networks.test.mjs")], check=True)
        privacy_tests = []
        for name in ("editor", "csv", "protected-backup"):
            test_path = tree / "tests" / f"privacy-{name}.test.mjs"
            shutil.copyfile(editor_source / "tests" / f"{name}.test.mjs", test_path)
            privacy_tests.append(str(test_path))
        subprocess.run(["node", "--test", "--test-name-pattern", "protected CPS|bulk ARC4|DMR privacy",
                        *privacy_tests], check=True)
        paths = ["LICENSE", "NOTICE", "codeplug/index.html", "en/codeplug/index.html", "manifest.webmanifest"]
        for directory in ("static", "data"):
            paths.extend(p.relative_to(tree).as_posix() for p in sorted((tree / directory).rglob("*")) if p.is_file())
        out.parent.mkdir(parents=True, exist_ok=True)
        with ZipFile(out, "w", ZIP_DEFLATED) as z:
            for name in paths:
                z.write(tree / name, name)
            z.writestr("README.txt", INSTRUCTIONS)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", default=URL, help="pinned editor Git repository or local mirror")
    parser.add_argument("--out", type=Path, default=ROOT / "dist/dm32-codeplug-editor.zip")
    parser.add_argument("--firmware-dir", type=Path, default=ROOT / "dist", help="packaged firmware manifests and images")
    args = parser.parse_args()
    package(args.out, args.source, args.firmware_dir)
