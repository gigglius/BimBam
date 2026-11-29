# Local original-client evidence collection

Use this on a PC where the original APK is present. Keep the APK, extracted native libraries, OBB, and full disassembly private; do not commit them.

## Prerequisites

- PowerShell 7 or Windows PowerShell
- JADX CLI available as `jadx` on PATH
- LLVM tools available on PATH: `llvm-readelf`, `llvm-objdump`, `llvm-strings`
- Python 3 (for the evidence organizer)

## Run

From the repository root:

```powershell
.\quest-roblox-vr\reverse-engineering\scripts\inspect-roblox2014-apk.ps1 -ApkPath "C:\path\to\Roblox2014.apk" -OutputDir "C:\temp\roblox2014-analysis"
```

If LLVM/JADX aren't on PATH, pass their executable paths via `-LlvmReadelf`, `-LlvmObjdump`, `-LlvmStrings`, and `-Jadx`.

## Organize focused evidence

After the first script finishes:

```powershell
python .\quest-roblox-vr\reverse-engineering\scripts\organize-native-startup-evidence.py "C:\temp\roblox2014-analysis"
```

This creates `NATIVE_STARTUP_RECOVERY` with extracted exact-symbol disassembly blocks, an index of labels found/missing, keyword string hits, and a call-graph status note. It does **not** analyze branches or invent a call graph.

## Send back only the focused evidence

Prioritize:

- `NATIVE_STARTUP_RECOVERY/JNI_OnLoad.asm` (if exact label found)
- `NATIVE_STARTUP_RECOVERY/Java_com_roblox_client_ActivityGlView_nativeStartUpGraphics.asm`
- `NATIVE_STARTUP_RECOVERY/Java_com_roblox_client_ActivityGlView_nativeStartGame.asm`
- `02_target_disassembly_index.md`
- `keyword_strings.txt`
- `libroblox-elf-header.txt`
- JADX source/smali for `ActivityGlView` lifecycle and native declarations

Redact tokens, account data, URLs containing secrets, and unrelated private data.

## Caveats

The script collects static evidence; it does not execute the legacy APK or make the ARM32 native library compatible with Quest. LLVM disassembly is a starting point. Native control flow must be traced from entry addresses and calls, and indirect calls/JNI registrations may need additional analysis.
