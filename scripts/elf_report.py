#!/usr/bin/env python3
"""Compact, repeatable ELF inventory for BimBam's original Android libraries."""
import argparse
from pathlib import Path
from elftools.elf.elffile import ELFFile

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf", type=Path)
    ap.add_argument("--symbols", action="store_true", help="include named symbols")
    ap.add_argument("--relocations", action="store_true", help="include relocation entries")
    args = ap.parse_args()
    with args.elf.open("rb") as stream:
        elf = ELFFile(stream)
        print(f"File: {args.elf}")
        print(f"Class: ELF{elf.elfclass}; endian: {elf.little_endian and 'little' or 'big'}")
        print(f"Type: {elf.header['e_type']}; machine: {elf.header['e_machine']}")
        print(f"Entry: 0x{elf.header['e_entry']:x}")
        print("\nSections:")
        for sec in elf.iter_sections():
            if sec['sh_size']:
                print(f"  {sec.name:20} addr=0x{sec['sh_addr']:08x} off=0x{sec['sh_offset']:08x} size=0x{sec['sh_size']:x}")
        if args.symbols:
            print("\nNamed symbols:")
            for sec in elf.iter_sections():
                if sec.__class__.__name__ == "SymbolTableSection":
                    for sym in sec.iter_symbols():
                        if sym.name:
                            print(f"  0x{sym['st_value']:08x} {sym['st_size']:8} {sym.name}")
        if args.relocations:
            print("\nRelocations:")
            for sec in elf.iter_sections():
                if sec.__class__.__name__ == "RelocationSection":
                    symtab = elf.get_section(sec['sh_link'])
                    for rel in sec.iter_relocations():
                        sym = symtab.get_symbol(rel['r_info_sym']).name if rel['r_info_sym'] else ""
                        print(f"  offset=0x{rel['r_offset']:08x} type={rel['r_info_type']} symbol={sym}")
if __name__ == "__main__":
    main()
