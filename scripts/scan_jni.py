#!/usr/bin/env python3
"""Inventory JNI exports and dynamic registration symbols in an ELF."""
import argparse
from pathlib import Path
from elftools.elf.elffile import ELFFile


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("elf", type=Path)
    ap.add_argument("--contains", default="Java_", help="symbol substring to filter")
    args = ap.parse_args()
    with args.elf.open("rb") as f:
        elf = ELFFile(f)
        print(f"ELF class={elf.elfclass}, machine={elf['e_machine']}")
        seen = set()
        for section in elf.iter_sections():
            if not (section.name.startswith(".symtab") or section.name.startswith(".dynsym")):
                continue
            for sym in section.iter_symbols():
                name = sym.name
                if name and args.contains in name and name not in seen:
                    seen.add(name)
                    print(f"0x{sym['st_value']:08X} size={sym['st_size']:<8} {name}")
        print(f"Matching unique symbols: {len(seen)}")
        print("Note: JNI_OnLoad may register native methods dynamically; absence of Java_* exports is not proof that JNI is unused.")


if __name__ == "__main__":
    main()
