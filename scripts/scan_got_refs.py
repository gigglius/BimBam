#!/usr/bin/env python3
"""Find decoded instructions that reference a selected GOT slot.

This is a targeted literal/data-flow aid, not a complete ARM relocation analyzer.
Use focused ranges and verify every candidate in a disassembler.
"""
import argparse
from pathlib import Path

from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
from elftools.elf.elffile import ELFFile


def va_to_offset(elf, va):
    for seg in elf.iter_segments():
        if seg["p_type"] == "PT_LOAD" and seg["p_vaddr"] <= va < seg["p_vaddr"] + seg["p_filesz"]:
            return seg["p_offset"] + va - seg["p_vaddr"]
    raise ValueError(f"0x{va:X} is not file-backed")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("elf", type=Path)
    ap.add_argument("--start", required=True, type=lambda x: int(x, 0))
    ap.add_argument("--size", required=True, type=lambda x: int(x, 0))
    ap.add_argument("--slot", required=True, type=lambda x: int(x, 0))
    args = ap.parse_args()
    with args.elf.open("rb") as f:
        elf = ELFFile(f)
        base = args.start & ~1
        f.seek(va_to_offset(elf, base))
        code = f.read(args.size)
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    md.detail = True
    insns = list(md.disasm(code, base))
    hits = 0
    # Report literal loads and PC-relative adds so the reviewer can reconstruct
    # the address chain. Also flag instructions whose rendered operands include
    # the requested absolute address (Capstone does not resolve all literals).
    for ins in insns:
        text = f"{ins.mnemonic} {ins.op_str}".lower()
        if f"0x{args.slot:x}" in text or (ins.mnemonic.startswith("ldr") and "pc" in text) or (ins.mnemonic.startswith("add") and "pc" in text):
            print(f"{ins.address:08X}: {ins.mnemonic:8} {ins.op_str}")
            hits += 1
    print(f"Candidate instructions: {hits}")
    print("Review adjacent literal pools and register data-flow; output is not proof of a GOT reference.")
    

if __name__ == "__main__":
    main()
