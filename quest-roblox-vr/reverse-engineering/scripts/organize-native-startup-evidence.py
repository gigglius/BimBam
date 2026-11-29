#!/usr/bin/env python3
"""Organize existing LLVM/JADX analysis outputs into Native Startup Recovery evidence.

This does not disassemble binaries or infer call graphs. It extracts function blocks
from the already-generated llvm-objdump text and collects keyword hits for manual review.
"""
from pathlib import Path
import argparse
import re

TARGETS = [
    "JNI_OnLoad",
    "Java_com_roblox_client_ActivityGlView_nativeStartUpGraphics",
    "Java_com_roblox_client_ActivityGlView_nativeStartGame",
    "Java_com_roblox_client_ActivityGlView_nativeShutDownGraphics",
    "Java_com_roblox_client_ActivityGlView_nativeStopGame",
    "Java_com_roblox_client_ActivityGlView_nativeCallMessagesFromMainThread",
]
KEYWORDS = re.compile(r"JNI_OnLoad|RegisterNatives|FindClass|GetEnv|EGL|egl|GLES|gl[A-Z]|ANativeWindow|Surface|nativeStart", re.I)


def read(path: Path):
    return path.read_text(errors="replace") if path.exists() else ""


def function_blocks(disassembly: str):
    # LLVM objdump label format: address <symbol>:
    matches = list(re.finditer(r"(?m)^\s*[0-9a-fA-F]+\s+<([^>]+)>:\s*$", disassembly))
    blocks = {}
    for i, match in enumerate(matches):
        name = match.group(1)
        end = matches[i + 1].start() if i + 1 < len(matches) else len(disassembly)
        blocks[name] = disassembly[match.start():end].rstrip()
    return blocks


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("analysis_dir", type=Path, help="Directory created by inspect-roblox2014-apk.ps1")
    args = parser.parse_args()
    root = args.analysis_dir.resolve()
    disasm = read(root / "libroblox-disassembly.txt")
    symbols = read(root / "libroblox-symbols.txt")
    strings = read(root / "libroblox-strings.txt")
    blocks = function_blocks(disasm)

    out = root / "NATIVE_STARTUP_RECOVERY"
    out.mkdir(exist_ok=True)

    (out / "01_elf_symbols.txt").write_text(
        "# ELF symbol dump copied from analyzer output\n\n" + symbols,
        encoding="utf-8",
    )

    found = []
    missing = []
    for symbol in TARGETS:
        block = blocks.get(symbol)
        if block:
            found.append(symbol)
            (out / f"{symbol}.asm").write_text(block + "\n", encoding="utf-8")
        else:
            missing.append(symbol)

    (out / "02_target_disassembly_index.md").write_text(
        "# Target disassembly index\n\n"
        "Extracted from the existing llvm-objdump output. This is text extraction, "
        "not a control-flow analysis.\n\n"
        "## Found labels\n" + "".join(f"- `{s}`\n" for s in found) +
        "\n## Not found as exact labels\n" + "".join(f"- `{s}`\n" for s in missing) +
        "\nIf a symbol is absent, check symbol aliases, stripped/local labels, or regenerate "
        "the disassembly with the appropriate architecture/tool options.\n",
        encoding="utf-8",
    )

    hits = [line for line in strings.splitlines() if KEYWORDS.search(line)]
    (out / "keyword_strings.txt").write_text("\n".join(hits) + "\n", encoding="utf-8")

    (out / "07_call_graph.md").write_text(
        "# Call graph status\n\n"
        "**Not recovered.** This helper only extracts disassembly blocks and keyword strings. "
        "Calls, branches, indirect calls, and data flow must be manually traced and cited "
        "to addresses in the assembly.\n\n"
        "## Evidence available\n"
        f"- Exact target labels found: {len(found)} / {len(TARGETS)}\n"
        "- ELF symbol dump: `01_elf_symbols.txt`\n"
        "- Target disassembly files: generated for labels found\n"
        "- Keyword string hits: `keyword_strings.txt`\n",
        encoding="utf-8",
    )
    print(f"Generated evidence folder: {out}")
    print(f"Exact labels found: {len(found)} / {len(TARGETS)}")
    if missing:
        print("Labels not found: " + ", ".join(missing))


if __name__ == "__main__":
    main()
