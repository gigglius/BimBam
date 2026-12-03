# BimBam reverse-engineering workspace

This Codespaces profile prepares repeatable tooling for inspecting the original Android ARM32 library. It does **not** patch or replace the original engine.

## Included
- LLVM/Clang and GNU binutils: disassembly, ELF metadata, symbol and relocation inspection.
- Python 3.12 with Capstone, pyelftools, LIEF, Androguard and Frida tools.
- apktool for Android package/resource inspection.
- Optional official Ghidra headless distribution (large download; install on demand).

## First setup
Codespaces runs `.devcontainer/post-create.sh` after creating the container. Then verify:

```bash
python -c 'import capstone, elftools, lief, frida, androguard; print("Python RE packages OK")'
llvm-objdump --version
readelf --version
frida --version
```

## Analyze the original library
Upload/copy the extracted `libroblox.so` into `analysis/input/` (do not commit proprietary APK/OBB contents).

```bash
python scripts/elf_report.py analysis/input/libroblox.so --symbols --relocations > analysis/output/libroblox-elf-report.txt
llvm-objdump -d --triple=thumbv7-none-linux-gnueabi analysis/input/libroblox.so > analysis/output/libroblox-thumb.txt
```

For focused disassembly, use `--start-address=0x...` and `--stop-address=0x...` rather than decoding the entire .text section as Thumb; mixed ARM/data regions can produce false instructions.

## Optional Ghidra
Run `bash scripts/install_ghidra.sh` to download the official prebuilt release. In a headless Codespace use `analyzeHeadless`; the desktop GUI is not the intended Codespaces workflow.

## Current investigation targets
- GOT slot `0x01275044` (file offset `0x01274044`), relocation `R_ARM_RELATIVE`, current pointer value `0x00B94775`.
- Static consumer `0xB8D246`; callback pointer stored into the bind object at `0xB8CB60`.
- Next proof target: trace that callable through the Boost thread trampoline to its actual indirect invocation. Static analysis is not runtime proof.

## Safety / repository hygiene
Keep APKs, OBBs, extracted native libraries, memory dumps, credentials and user data out of Git. Use Codespaces secrets only for credentials; never hard-code tokens.
