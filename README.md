# godhand-ps2-60fps

Native R5900 MIPS 60 FPS patcher for **God Hand (USA / `SLUS_215.03`)** on PS2.

Injects a freestanding R5900-safe MIPS payload into `SLUS_215.03` inside a clean retail ISO, preserving exact ELF size, LBA layout, ISO9660+UDF tables, and save compatibility.

## What's in it

- **37 gameplay timing parity hooks** (`gh60_payload.c` + `gh60_trampoline.S`) — hitstop, enemy stun, roulette/slot timers, camera vibration, mash prompts, fade/effect speeds, and scenario timers scaled properly so 60 FPS doesn't run at 2x speed.
- **7 dynamic speed-rate patches** + cutscene-safe frame divider.
- **L3 + R3 live toggle** — switch between 60 FPS and stock 30 FPS on the fly.
- **Strict R5900 instruction verifier** in `build_ps2_60fps_iso.py` — rewrites LLVM MIPS-II unordered COP1 compares (`c.u*.s`) to R5900 native ordered compares (`c.*.s`) and checks every word for Emotion Engine / `ps2_netemu` legality.

## Requirements

- `clang` + `ld.lld` + `llvm-nm` + `llvm-readelf` + `llvm-objcopy` (LLVM with MIPS target support)
- Python 3
- Your own clean retail USA God Hand ISO (`SLUS_215.03`)

## Usage

```bash
python3 build_ps2_60fps_iso.py --iso /path/to/godhand_usa.iso --out-iso "God Hand [60FPS].iso"
```

Optional flags:
- `--elf /path/to/SLUS_215.03` — read the stock ELF from disk instead of extracting it from `--iso` at LBA 277.
- `--out-elf /path/to/SLUS_215.03.60fps` — where to write the patched ELF.

## Status

Shared **as-is / not maintained**. No game assets or copyrighted files are included.
