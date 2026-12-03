#!/usr/bin/env python3
"""Disassemble a virtual-address range from an ARM ELF using Capstone."""
import argparse
from pathlib import Path

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB
from elftools.elf.elffile import ELFFile


def va_to_offset(elf, va):
    for seg in elf.iter_segments():
        if seg["p_type"] == "PT_LOAD" and seg["p_vaddr"] <= va < seg["p_vaddr"] + seg["p_filesz"]:
            return seg["p_offset"] + va - seg["p_vaddr"]
    raise ValueError(f"0x{va:X} is not in a file-backed PT_LOAD segment")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("elf", type=Path)
    ap.add_argument("--start", required=True, type=lambda x: int(x, 0))
    ap.add_argument("--size", required=True, type=lambda x: int(x, 0))
    ap.add_argument("--mode", choices=("thumb", "arm"), default="thumb")
    ap.add_argument("--count", type=int, default=0, help="maximum instructions; 0 means no limit")
    args = ap.parse_args()
    with args.elf.open("rb") as f:
        elf = ELFFile(f)
        offset = va_to_offset(elf, args.start & ~1)
        f.seek(offset)
        code = f.read(args.size)
    mode = CS_MODE_THUMB if args.mode == "thumb" else CS_MODE_ARM
    md = Cs(CS_ARCH_ARM, mode)
    md.detail = True
    shown = 0
    for ins in md.disasm(code, args.start & ~1):
        print(f"{ins.address:08X}: {ins.mnemonic:8} {ins.op_str}")
        shown += 1
        if args.count and shown >= args.count:
            break
    print(f"Decoded instructions: {shown}")


if __name__ == "__main__":
    main()
