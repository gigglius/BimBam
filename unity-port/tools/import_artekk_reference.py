#!/usr/bin/env python3
"""Extract the user-supplied Artekk APK into a local reference directory.

Usage:
  python tools/import_artekk_reference.py /path/to/Artekk\ 0.4.4.apk

This keeps the original APK intact. It does not copy Artekk game assemblies,
assets, or native runtime binaries into the BimBam Unity player build.
Only run this for local inspection where you have the right to use the APK.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from zipfile import ZipFile

def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("apk", type=Path)
    parser.add_argument("--output", type=Path,
                        default=Path("unity-port/ArtekkReference/extracted"))
    args = parser.parse_args()
    apk = args.apk.resolve()
    if not apk.is_file():
        raise SystemExit(f"APK not found: {apk}")
    args.output.mkdir(parents=True, exist_ok=True)
    records = []
    with ZipFile(apk) as archive:
        for info in archive.infolist():
            if info.is_dir():
                continue
            target = args.output / info.filename
            target.parent.mkdir(parents=True, exist_ok=True)
            data = archive.read(info.filename)
            target.write_bytes(data)
            records.append({
                "path": info.filename,
                "size": len(data),
                "sha256": hashlib.sha256(data).hexdigest()
            })
    report = {
        "source_apk": apk.name,
        "source_apk_size": apk.stat().st_size,
        "source_apk_sha256": sha256(apk),
        "entry_count": len(records),
        "entries": records
    }
    report_path = args.output.parent / "extraction-report.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Extracted {len(records)} files to {args.output}")
    print(f"APK SHA-256: {report['source_apk_sha256']}")
    print(f"Report: {report_path}")

if __name__ == "__main__":
    main()
