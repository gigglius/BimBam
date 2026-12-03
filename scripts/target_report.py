#!/usr/bin/env python3
"""Report the known 0x01275044 GOT investigation from a supplied ELF."""
import argparse
import struct
from pathlib import Path

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

SLOT = 0x01275044
EXPECTED = 0x00B94775
CONSUMER = 0x00B8D246
BIND_HELPER = 0x00B8CB20
STORE_SITE = 0x00B8CB60


def vaddr_to_offset(elf, address):
    for segment in elf.iter_segments():
        if segment["p_type"] == "PT_LOAD":
            start = segment["p_vaddr"]
            end = start + segment["p_filesz"]
            if start <= address < end:
                return segment["p_offset"] + address - start
    raise ValueError(f"VA 0x{address:08X} is not backed by a file range")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path, help="path to libroblox.so")
    args = parser.parse_args()
    with args.elf.open("rb") as stream:
        elf = ELFFile(stream)
        print("BimBam target evidence report")
        print(f"File: {args.elf}")
        print(f"ELF: class={elf.elfclass}, endian={'little' if elf.little_endian else 'big'}, machine={elf['e_machine']}")
        print(f"Architecture check: {'PASS' if elf.elfclass == 32 and elf['e_machine'] == 'EM_ARM' and elf.little_endian else 'FAIL'}")
        offset = vaddr_to_offset(elf, SLOT)
        stream.seek(offset)
        raw = stream.read(4)
        value = struct.unpack("<I" if elf.little_endian else ">I", raw)[0]
        print(f"GOT slot: VA=0x{SLOT:08X}, file_offset=0x{offset:08X}")
        print(f"Slot word: 0x{value:08X} (expected 0x{EXPECTED:08X})")
        print(f"Pointer target: 0x{value & ~1:08X}; Thumb bit={value & 1}")
        found = []
        for section in elf.iter_sections():
            if isinstance(section, RelocationSection):
                symtab = elf.get_section(section["sh_link"])
                for rel in section.iter_relocations():
                    if rel["r_offset"] == SLOT:
                        found.append((section.name, rel["r_info_type"], symtab))
        print(f"Relocation at slot: {'FOUND' if found else 'NOT FOUND'}")
        for name, rtype, _ in found:
            print(f"  section={name}, relocation_type={rtype} (ARM R_ARM_RELATIVE is 23)")
        print("Static cross-reference notes:")
        print(f"  consumer: 0x{CONSUMER:08X} loads [R5+R1] after PC-relative GOT-base arithmetic")
        print(f"  bind helper: 0x{BIND_HELPER:08X} receives callback in R1")
        print(f"  store site: 0x{STORE_SITE:08X} stores preserved callback pointer into bind object")
        print("Interpretation: static data-flow supports callback-pointer storage; it does not prove runtime invocation.")


if __name__ == "__main__":
    main()
