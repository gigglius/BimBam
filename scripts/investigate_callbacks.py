#!/usr/bin/env python3
"""Print the known callback/bind-object chain for targeted disassembly."""
import argparse
from pathlib import Path
from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
from elftools.elf.elffile import ELFFile

RANGES = [
    ("GOT consumer", 0x00B8D20C, 0x180),
    ("bind helper", 0x00B8CB20, 0x80),
    ("callback wrapper", 0x00B94774, 0x8C),
    ("callable transfer helper", 0x00B8D0E0, 0xC0),
    ("thread run candidate", 0x00B8BE7C, 0x90),
]


def offset_for(elf, va):
    for seg in elf.iter_segments():
        if seg["p_type"] == "PT_LOAD" and seg["p_vaddr"] <= va < seg["p_vaddr"] + seg["p_filesz"]:
            return seg["p_offset"] + va - seg["p_vaddr"]
    raise ValueError(f"VA 0x{va:X} is not file-backed")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("elf", type=Path)
    ap.add_argument("--all", action="store_true", help="disassemble all listed ranges")
    args = ap.parse_args()
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    with args.elf.open("rb") as f:
        elf = ELFFile(f)
        for label, va, size in RANGES:
            print(f"\n## {label}: 0x{va:08X} (+0x{size:X})")
            if not args.all and label != "GOT consumer":
                print("Use --all to disassemble this range.")
                continue
            f.seek(offset_for(elf, va))
            code = f.read(size)
            for ins in md.disasm(code, va):
                print(f"{ins.address:08X}: {ins.mnemonic:8} {ins.op_str}")


if __name__ == "__main__":
    main()
