#!/usr/bin/env python3
"""
Builds and verifies the God Hand (SLUS-21503) 60 FPS Patched PS2 ISO.

Injects a 100% R5900-safe MIPS payload (7 dynamic speed-rate patches +
cutscene-safe 0x00747A09 divider + L3+R3 live toggle + all 37 gameplay timing
parity hooks from ps3-port/platform/ps3_sixty_fps.cpp) into SLUS_215.03 in-place
inside the PS2 ISO, preserving exact ELF size, LBA layout, ISO9660+UDF tables,
and SLUS_215.03 save/CONFIG compatibility while renaming the ISO & volume label.
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

CAVE_VA       = 0x01FF3000
CAVE_FOFF     = 0x00362000
CAVE_CODE_MAX = 0x00004400  # 17 KiB code+data+bss (0x01FF3000..0x01FF7400)
CAVE_FILESZ   = 0x00008000  # Full 32 KiB pre-zeroed in ELF (includes 16-slot pool 0x01FF7400..0x01FFA000 + C stack)
CAVE_MEMSZ    = 0x00008000  # 32 KiB total (0x01FF3000..0x01FFB000)

ELF_TEXT_FOFF = 0x00001000
ELF_TEXT_VA   = 0x00100000
ISO_ELF_LBA   = 277
ISO_ELF_SIZE  = 3607008

# Must match enum HookId in gh60_payload.c!
HOOKS = [
    (0,  0x002A6690, "gameLoop"),
    (1,  0x00290250, "emManageMain"),
    (2,  0x00157568, "setMotionInfo"),
    (3,  0x00158288, "setMotionStep"),
    (4,  0x00157C18, "moveMotion"),
    (5,  0x002C7FD0, "motionSeqCtr"),
    (6,  0x001FE348, "setHitStop"),
    (7,  0x0030F228, "moveEffect"),
    (8,  0x002F01B8, "espWobble"),
    (9,  0x001F6F58, "timedButtonTick"),
    (10, 0x001F70C8, "actionButtonCheck"),
    (11, 0x00307388, "classFade"),
    (12, 0x00160C48, "fadeOverlay"),
    (13, 0x00145238, "rouletteUpdate"),
    (14, 0x00145810, "rouletteSpin1"),
    (15, 0x00145FC8, "rouletteSpin2"),
    (16, 0x00114608, "playerRouletteState"),
    (17, 0x001C2C40, "enemyHitStun"),
    (18, 0x00126820, "slotCooldown"),
    (19, 0x001B5430, "startStun"),
    (20, 0x00138558, "cameraVib"),
    (21, 0x002557F8, "enemyBackJump"),
    (22, 0x00256898, "enemySt11"),
    (23, 0x002C3678, "scenarioMove"),
    (24, 0x002D57C8, "taskWorkStep"),
    (25, 0x002C4040, "scenarioIsCamEnd"),  # skip_orig = 1
    (26, 0x0010F720, "mash10f720"),
    (27, 0x001162C0, "mash1162c0"),
    (28, 0x00116A88, "mash116a88"),
    (29, 0x001179C8, "mash1179c8"),
    (30, 0x00118158, "mash118158"),
    (31, 0x00118690, "mash118690"),
    (32, 0x00118B68, "mash118b68"),
    (33, 0x001191A0, "mash1191a0"),
    (34, 0x00119750, "mash119750"),
    (35, 0x00119BF0, "mash119bf0"),
    (36, 0x0011FD10, "mash11fd10"),
]

# 7 speed-rate sites: (pc, fpu_reg) where original is `lui $1, 0x3f80; mtc1 $1, $f{fpu_reg}`
SPEED_SITES = [
    (0x0029059C, 0, "Enemy Speed & Physics"),
    (0x00302D04, 1, "Special Attack Speed"),
    (0x0010D694, 0, "God Hand Gauge Drain"),
    (0x0010B7B8, 0, "Gene in Menu Speed"),
    (0x002FCA8C, 1, "StepObj_advanceFrame"),
    (0x002FCB2C, 1, "EspAnim_step"),
    (0x002FCFF0, 1, "EspAnim2_stepLoop"),
]


def run(cmd):
    print("+", " ".join(cmd))
    subprocess.check_call(cmd)


def va_to_foff(va):
    assert va >= ELF_TEXT_VA
    return ELF_TEXT_FOFF + (va - ELF_TEXT_VA)


def encode_j(target_va):
    assert (target_va & 3) == 0
    return 0x08000000 | ((target_va >> 2) & 0x03FFFFFF)


def encode_lui(rt, imm16):
    return (0x0F << 26) | (rt << 16) | (imm16 & 0xFFFF)


def encode_lwc1(ft, offset, base):
    return (0x31 << 26) | (base << 21) | (ft << 16) | (offset & 0xFFFF)


def encode_mtc1(rt, fs):
    return (0x11 << 26) | (0x04 << 21) | (rt << 16) | (fs << 11)


def fixup_r5900_cop1_compares(raw_payload, text_off, text_len):
    """
    PS2 Emotion Engine R5900 COP1 only implements 4 compare condition codes:
      0x30 (c.f.s), 0x32 (c.eq.s), 0x34 (c.lt.s), 0x36 (c.le.s).
    LLVM's MIPS-II backend emits unordered variants 0x33 (c.ueq.s), 0x35 (c.ult.s),
    0x37 (c.ule.s) even with -fno-honor-nans. Because every readF32() filters
    NaN/Inf to 0.0f, unordered variants are 100% equivalent to ordered variants
    (clearing bit 0: 0x33->0x32, 0x35->0x34, 0x37->0x36).
    """
    fixed = 0
    for off in range(text_off, text_off + text_len, 4):
        w = struct.unpack_from("<I", raw_payload, off)[0]
        if ((w >> 26) & 0x3F) == 0x11 and ((w >> 21) & 0x1F) == 0x10:
            fn = w & 0x3F
            if fn in (0x33, 0x35, 0x37):
                assert ((w >> 8) & 7) == 0, f"Unexpected non-zero CC in COP1 compare: 0x{w:08x}"
                struct.pack_into("<I", raw_payload, off, w & ~1)
                fixed += 1
    print(f"[FIXUP] Rewrote {fixed} MIPS-II c.u*.s -> R5900 c.*.s (0x33/35/37 -> 0x32/34/36).")


def verify_r5900_instructions(code, text_va_start, c_code_va_start):
    """
    Strictly verifies every 32-bit word in the final patched payload's .text
    is 100% legal on PS2 Emotion Engine R5900 and ps2_netemu.
    """
    assert len(code) % 4 == 0
    errors = []
    # R5900 valid primary opcodes in our payload:
    # 0x00 SPECIAL, 0x01 REGIMM, 0x02 j, 0x03 jal, 0x04..0x07 branches,
    # 0x09 addiu, 0x0A slti, 0x0B sltiu, 0x0C andi, 0x0D ori, 0x0E xori, 0x0F lui,
    # 0x11 COP1, 0x14..0x17 branch-likely,
    # 0x1E lq (R5900, trampoline only), 0x1F sq (R5900, trampoline only),
    # 0x20 lb, 0x21 lh, 0x22 lwl, 0x23 lw, 0x24 lbu, 0x25 lhu, 0x26 lwr,
    # 0x28 sb, 0x29 sh, 0x2A swl, 0x2B sw, 0x2E swr,
    # 0x31 lwc1, 0x39 swc1
    ALLOWED_OPS = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
        0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
        0x11, 0x14, 0x15, 0x16, 0x17,
        0x1E, 0x1F,
        0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
        0x28, 0x29, 0x2A, 0x2B, 0x2E,
        0x31, 0x39,
    }
    ALLOWED_SPECIAL_FN = {
        0x00, 0x02, 0x03, 0x04, 0x06, 0x07,  # sll/srl/sra/sllv/srlv/srav
        0x08, 0x09,                          # jr/jalr
        0x0A, 0x0B,                          # movz/movn
        0x10, 0x11, 0x12, 0x13,              # mfhi/mthi/mflo/mtlo
        0x18, 0x19, 0x1A, 0x1B,              # mult/multu/div/divu
        0x21, 0x23,                          # addu/subu
        0x24, 0x25, 0x26, 0x27,              # and/or/xor/nor
        0x2A, 0x2B,                          # slt/sltu
    }
    ALLOWED_COP1_S_FN = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,  # add/sub/mul/div/sqrt/abs/mov/neg.s
        0x24,                                             # cvt.w.s
        0x30, 0x32, 0x34, 0x36,                           # c.f.s, c.eq.s, c.lt.s, c.le.s (ONLY R5900 compares!)
    }

    for off in range(0, len(code), 4):
        va = text_va_start + off
        w = struct.unpack_from("<I", code, off)[0]
        op = (w >> 26) & 0x3F
        rs = (w >> 21) & 0x1F
        rt = (w >> 16) & 0x1F
        rd = (w >> 11) & 0x1F
        fn = w & 0x3F
        in_c = (va >= c_code_va_start)

        if op not in ALLOWED_OPS:
            errors.append(f"0x{va:08x}: disallowed op 0x{op:02x} (word 0x{w:08x})")
            continue
        if op in (0x1E, 0x1F) and in_c:
            errors.append(f"0x{va:08x}: unexpected lq/sq/SPECIAL3 op 0x{op:02x} inside C code (word 0x{w:08x})")
        if op == 0x00:
            if fn not in ALLOWED_SPECIAL_FN:
                errors.append(f"0x{va:08x}: disallowed SPECIAL fn 0x{fn:02x} (word 0x{w:08x})")
            if in_c and (rs == 28 or rt == 28 or rd == 28):
                errors.append(f"0x{va:08x}: C code touches $gp ($28) (word 0x{w:08x})")
        elif op == 0x11:  # COP1
            fmt = rs
            if fmt in (0x00, 0x02, 0x04, 0x06):  # mfc1/cfc1/mtc1/ctc1
                pass
            elif fmt == 0x08:  # BC1 (bc1f/bc1t/bc1fl/bc1tl)
                cc = (rt >> 2) & 7
                if cc != 0:
                    errors.append(f"0x{va:08x}: COP1 BC1 uses non-zero cc={cc} (word 0x{w:08x})")
            elif fmt == 0x10:  # S (single precision)
                if fn not in ALLOWED_COP1_S_FN:
                    errors.append(f"0x{va:08x}: disallowed COP1.S fn 0x{fn:02x} (word 0x{w:08x})")
                if fn in (0x30, 0x32, 0x34, 0x36):
                    cc = (w >> 8) & 7
                    if cc != 0:
                        errors.append(f"0x{va:08x}: COP1.S compare uses non-zero cc={cc} (word 0x{w:08x})")
            elif fmt == 0x14:  # W (cvt.s.w)
                if fn != 0x20:
                    errors.append(f"0x{va:08x}: disallowed COP1.W fn 0x{fn:02x} (word 0x{w:08x})")
            else:
                errors.append(f"0x{va:08x}: disallowed COP1 fmt 0x{fmt:02x} (double precision?!) (word 0x{w:08x})")
        else:
            # Check $gp ($28) usage in C code for I-type instructions
            if in_c and op not in (0x02, 0x03) and (rs == 28 or (op not in (0x31, 0x39) and rt == 28)):
                errors.append(f"0x{va:08x}: C code touches $gp ($28) (word 0x{w:08x})")

    if errors:
        print(f"ERROR: R5900 instruction verification FAILED ({len(errors)} violations):")
        for e in errors[:30]:
            print("  ", e)
        sys.exit(1)
    print(f"[OK] R5900 verifier passed: {len(code)//4} instructions checked, 0 illegal/double/$gp violations.")


def parse_args():
    p = argparse.ArgumentParser(
        description="Build a 60 FPS patched God Hand (SLUS-21503) PS2 ISO."
    )
    p.add_argument(
        "--iso",
        required=True,
        help="Path to your clean retail God Hand (SLUS-21503) PS2 ISO.",
    )
    p.add_argument(
        "--elf",
        default=None,
        help="Optional path to extracted SLUS_215.03 ELF (defaults to reading directly from --iso at LBA 277).",
    )
    p.add_argument(
        "--out-iso",
        default="God Hand [60FPS].iso",
        help="Output path for the patched PS2 ISO (default: 'God Hand [60FPS].iso').",
    )
    p.add_argument(
        "--out-elf",
        default="SLUS_215.03.60fps",
        help="Output path for the patched SLUS_215.03 ELF (default: 'SLUS_215.03.60fps').",
    )
    return p.parse_args()


def main():
    args = parse_args()
    src_iso = args.iso
    src_elf = args.elf
    out_iso = args.out_iso
    out_elf = args.out_elf

    c_src = os.path.join(HERE, "gh60_payload.c")
    s_src = os.path.join(HERE, "gh60_trampoline.S")
    ld_scr = os.path.join(HERE, "gh60.ld")
    c_obj = os.path.join(HERE, "gh60_payload.o")
    s_obj = os.path.join(HERE, "gh60_trampoline.o")
    p_elf = os.path.join(HERE, "gh60_payload.elf")
    p_bin = os.path.join(HERE, "gh60_payload.bin")

    # 1. Compile C payload (pure MIPS-II, single-float, no $gp, no PIC, no NaN compares)
    run([
        "clang",
        "--target=mipsel-unknown-none-elf",
        "-march=mips2",
        "-msingle-float",
        "-mno-abicalls",
        "-fno-pic",
        "-G0",
        "-mno-gpopt",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-jump-tables",
        "-fno-stack-protector",
        "-fno-honor-nans",
        "-fno-trapping-math",
        "-fno-math-errno",
        "-O2",
        "-Wall",
        "-Wextra",
        "-c", c_src,
        "-o", c_obj,
    ])

    # 2. Assemble R5900 trampoline
    run([
        "clang",
        "--target=mipsel-unknown-none-elf",
        "-march=mips2",
        "-msingle-float",
        "-mno-abicalls",
        "-fno-pic",
        "-c", s_src,
        "-o", s_obj,
    ])

    # 3. Link at 0x01FF3000
    run([
        "ld.lld",
        "-T", ld_scr,
        "--nostdlib",
        s_obj,
        c_obj,
        "-o", p_elf,
    ])

    # 4. Read symbol table
    nm_out = subprocess.check_output(["llvm-nm", p_elf], text=True)
    syms = {}
    for line in nm_out.splitlines():
        parts = line.split()
        if len(parts) >= 3:
            syms[parts[2]] = int(parts[0], 16)

    assert syms["gh60_header"] == CAVE_VA, f"gh60_header at {hex(syms['gh60_header'])}, expected {hex(CAVE_VA)}"
    bss_end = syms["__gh60_bss_end"]
    payload_span = bss_end - CAVE_VA
    print(f"[INFO] Payload VA span: 0x{CAVE_VA:08x} .. 0x{bss_end:08x} ({payload_span} bytes / {CAVE_CODE_MAX} code max)")
    assert payload_span <= CAVE_CODE_MAX, f"Payload overlaps pool at 0x01FF7400: {payload_span} > {CAVE_CODE_MAX}"

    # Find .text VA range & start of C code (gh60_on_frame)
    sec_out = subprocess.check_output(["llvm-readelf", "-S", p_elf], text=True)
    text_va = text_sz = None
    for line in sec_out.splitlines():
        if " .text " in line:
            toks = line.split()
            idx = toks.index(".text")
            text_va = int(toks[idx + 2], 16)
            text_sz = int(toks[idx + 4], 16)
            break
    assert text_va is not None
    c_code_start = min(syms["gh60_on_frame"], syms["gh60_pre_hook"], syms["gh60_post_hook"])

    # 5. Extract flat binary image (everything from CAVE_VA through __gh60_bss_end, padded with 0s to CAVE_FILESZ)
    run(["llvm-objcopy", "-O", "binary", p_elf, p_bin])
    with open(p_bin, "rb") as f:
        raw_payload = bytearray(f.read())
    assert len(raw_payload) <= CAVE_FILESZ, f"Raw binary {len(raw_payload)} > {CAVE_FILESZ}"
    raw_payload.extend(b"\x00" * (CAVE_FILESZ - len(raw_payload)))

    # Fixup unordered COP1.S compares -> R5900 native ordered compares, then strictly verify every word!
    text_off = text_va - CAVE_VA
    fixup_r5900_cop1_compares(raw_payload, text_off, text_sz)
    verify_r5900_instructions(bytes(raw_payload[text_off : text_off + text_sz]), text_va, c_code_start)

    # 6. Load stock SLUS_215.03 (from --elf or directly from --iso at LBA 277)
    if src_elf:
        with open(src_elf, "rb") as f:
            elf = bytearray(f.read())
    else:
        with open(src_iso, "rb") as f:
            f.seek(ISO_ELF_LBA * 2048)
            elf = bytearray(f.read(ISO_ELF_SIZE))
    assert len(elf) == ISO_ELF_SIZE, f"Unexpected SLUS_215.03 size: {len(elf)}"

    # Verify ELF header assumptions
    e_phoff, e_shoff = struct.unpack_from("<II", elf, 28)
    e_phentsize, e_phnum = struct.unpack_from("<HH", elf, 42)
    assert e_phoff == 52 and e_phentsize == 32 and e_phnum == 1
    assert elf[52 + 32 : 52 + 64] == b"\x00" * 32, "Expected zero padding for 2nd PT_LOAD!"
    # Verify PT_LOAD[0] ends before CAVE_FOFF
    p0_type, p0_off, p0_vaddr, p0_paddr, p0_filesz, p0_memsz, p0_flags, p0_align = struct.unpack_from("<8I", elf, 52)
    assert p0_type == 1 and p0_off == 0x1000 and p0_vaddr == 0x100000
    assert p0_off + p0_filesz <= CAVE_FOFF
    assert CAVE_FOFF + CAVE_FILESZ <= len(elf)

    # 7. Shrink Heap 2 top from 0x01FFB000 -> 0x01FF3000 (32 KiB carved from 14.23 MiB Heap 2)
    #    0x30ed10: ori $2, $2, 0xb000 (0x3442b000) -> ori $2, $2, 0x3000 (0x34423000)
    #    0x30ed90: ori $6, $6, 0xb000 (0x34c6b000) -> ori $6, $6, 0x3000 (0x34c63000)
    for va, expect, repl, desc in [
        (0x0030ED10, 0x3442B000, 0x34423000, "heap_end 0x01FFB000 -> 0x01FF3000"),
        (0x0030ED90, 0x34C6B000, 0x34C63000, "Heap 2 size 0x00E3B000 -> 0x00E33000"),
    ]:
        fo = va_to_foff(va)
        cur = struct.unpack_from("<I", elf, fo)[0]
        assert cur == expect, f"Mismatch at 0x{va:08x}: got 0x{cur:08x}, expected 0x{expect:08x}"
        struct.pack_into("<I", elf, fo, repl)
        print(f"  [PATCH] 0x{va:08x}: 0x{expect:08x} -> 0x{repl:08x} ({desc})")

    # 8. Patch all 7 speed-rate sites: `lui $1, 0x3f80; mtc1 $1, $f{ft}` -> `lui $1, 0x01ff; lwc1 $f{ft}, 0x3000($1)`
    for va, ft, desc in SPEED_SITES:
        fo = va_to_foff(va)
        w0, w1 = struct.unpack_from("<II", elf, fo)
        exp0 = encode_lui(1, 0x3F80)
        exp1 = encode_mtc1(1, ft)
        assert w0 == exp0 and w1 == exp1, f"Speed site mismatch at 0x{va:08x}: {w0:08x} {w1:08x}"
        new0 = encode_lui(1, (CAVE_VA >> 16) & 0xFFFF)
        new1 = encode_lwc1(ft, CAVE_VA & 0xFFFF, 1)
        struct.pack_into("<II", elf, fo, new0, new1)
        print(f"  [SPEED] 0x{va:08x}: lwc1 $f{ft}, 0x3000($1) ({desc})")

    # 9. Patch per-frame hook at 0x0030AC38 (`jr $ra; nop` -> `j gh60_frame_stub; nop`)
    frame_va = 0x0030AC38
    frame_fo = va_to_foff(frame_va)
    fw0, fw1 = struct.unpack_from("<II", elf, frame_fo)
    assert fw0 == 0x03E00008 and fw1 == 0x00000000, f"Unexpected 0x30ac38: {fw0:08x} {fw1:08x}"
    struct.pack_into("<II", elf, frame_fo, encode_j(syms["gh60_frame_stub"]), 0x00000000)
    print(f"  [FRAME] 0x{frame_va:08x} -> gh60_frame_stub @ 0x{syms['gh60_frame_stub']:08x}")

    # 10. Patch all 37 gameplay parity hooks + populate gh60_orig_table inside raw_payload
    orig_tbl_off = syms["gh60_orig_table"] - CAVE_VA
    for hid, va, name in HOOKS:
        stub_va = syms[f"gh60_stub_{hid}"]
        fo = va_to_foff(va)
        w0, w1 = struct.unpack_from("<II", elf, fo)

        # Populate gh60_orig_table[hid] (16 bytes) inside raw_payload
        ent_off = orig_tbl_off + hid * 16
        if hid == 25:
            # scenarioIsCamEnd is handled completely in pre-hook (skip_orig = 1)
            struct.pack_into("<4I", raw_payload, ent_off, 0x03E00008, 0, 0, 0)
        else:
            struct.pack_into("<4I", raw_payload, ent_off, w0, w1, encode_j(va + 8), 0x00000000)

        # Overwrite function entry with `j stub_va; nop`
        struct.pack_into("<II", elf, fo, encode_j(stub_va), 0x00000000)
    print(f"  [HOOKS] Patched all {len(HOOKS)}/37 gameplay parity hooks cleanly.")

    # 11. Write payload into SLUS_215.03 at CAVE_FOFF and add PT_LOAD[1]
    elf[CAVE_FOFF : CAVE_FOFF + CAVE_FILESZ] = raw_payload
    # PT_LOAD[1] at file offset 52 + 32 = 84
    struct.pack_into(
        "<8I", elf, 52 + 32,
        1,            # p_type = PT_LOAD
        CAVE_FOFF,    # p_offset
        CAVE_VA,      # p_vaddr
        CAVE_VA,      # p_paddr
        CAVE_FILESZ,  # p_filesz
        CAVE_MEMSZ,   # p_memsz
        7,            # p_flags = R|W|X
        0x1000,       # p_align
    )
    # Update ELF header: e_phnum=2, clear e_shoff/e_shnum/e_shstrndx (since we reused non-LOAD tail)
    struct.pack_into("<I", elf, 32, 0)  # e_shoff = 0
    struct.pack_into("<H", elf, 44, 2)  # e_phnum = 2
    struct.pack_into("<H", elf, 48, 0)  # e_shnum = 0
    struct.pack_into("<H", elf, 50, 0)  # e_shstrndx = 0

    with open(out_elf, "wb") as f:
        f.write(elf)
    print(f"[OK] Wrote patched ELF: {out_elf} ({len(elf)} bytes, exact match)")

    # 12. Build renamed PS2 ISO by copying src_iso and patching SLUS_215.03 in-place
    print(f"[INFO] Copying {src_iso} -> {out_iso} ...")
    shutil.copyfile(src_iso, out_iso)
    with open(out_iso, "r+b") as f:
        # Verify stock ELF header at LBA 277 before overwriting
        f.seek(ISO_ELF_LBA * 2048)
        magic = f.read(4)
        assert magic == b"\x7fELF", f"Expected ELF at LBA {ISO_ELF_LBA}, got {magic!r}"
        f.seek(ISO_ELF_LBA * 2048)
        f.write(elf)

        # Update ISO9660 Primary Volume Descriptor Volume ID at sector 16 offset 40..72
        f.seek(16 * 2048 + 40)
        old_vid = f.read(32)
        assert old_vid == b"GODHAND                         ", f"Unexpected Volume ID: {old_vid!r}"
        new_vid = b"GODHAND_60FPS                   "
        assert len(new_vid) == 32
        f.seek(16 * 2048 + 40)
        f.write(new_vid)

    print(f"[DONE] Built verified 60 FPS PS2 ISO: {out_iso}")


if __name__ == "__main__":
    main()
