#!/usr/bin/env bash
set -euo pipefail
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  binutils file git curl wget unzip zip jq \
  llvm clang lld \
  apktool \
  build-essential pkg-config libffi-dev
python3 -m venv .venv
.venv/bin/python -m pip install --upgrade pip
.venv/bin/python -m pip install -r requirements-re.txt
mkdir -p tools/ghidra analysis/input analysis/output
printf '\nBimBam RE environment ready. Run: python scripts/elf_report.py <path-to-libroblox.so>\n'
printf 'Optional Ghidra install: bash scripts/install_ghidra.sh\n'
