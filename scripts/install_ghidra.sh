#!/usr/bin/env bash
# Downloads the official prebuilt Ghidra release for headless analysis.
set -euo pipefail
command -v java >/dev/null || { echo "Java is required; Codespaces config supplies JDK 25."; exit 1; }
mkdir -p tools/ghidra
python - <<'PY'
import json, urllib.request
req=urllib.request.Request("https://api.github.com/repos/NationalSecurityAgency/ghidra/releases/latest",headers={"User-Agent":"BimBam-Codespaces-setup"})
with urllib.request.urlopen(req) as r: release=json.load(r)
assets=[a for a in release["assets"] if a["name"].endswith(".zip") and a["name"].startswith("ghidra_") and "source" not in a["name"].lower()]
if not assets: raise SystemExit("No official Ghidra binary ZIP found in latest release.")
asset=assets[0]
print(asset["browser_download_url"])
urllib.request.urlretrieve(asset["browser_download_url"], "/tmp/"+asset["name"])
print("/tmp/"+asset["name"])
PY
ZIP=$(find /tmp -maxdepth 1 -name 'ghidra_*.zip' -printf '%T@ %p\n' | sort -nr | head -1 | cut -d' ' -f2-)
unzip -q "$ZIP" -d tools/ghidra
find tools/ghidra -maxdepth 3 -type f -name analyzeHeadless -print
echo "Ghidra extracted under tools/ghidra. Use its analyzeHeadless launcher."
