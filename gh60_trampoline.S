# =============================================================================
# God Hand (SLUS-21503) R5900 128-bit Coroutine-Safe Hook Trampoline
# - Pure R5900 + MIPS-II instructions (.set noreorder, .set noat)
# - Uses a 16-slot RegFrame pool (0x01FF7400..0x01FFA000, 0x2C0 each) +
#   per-thread 16-byte guest-$sp pointer slot so concurrent PS2 EE cTaskWork
#   coroutine threads can yield/sleep/interleave in ANY order with ZERO
#   stack/LIFO conflict!
# - Pre-only hooks (e.g. cTaskWork_step, setHitStop, cameraVib) release their
#   pool slot BEFORE tail-jumping to orig_F with untouched $sp and $ra!
# =============================================================================

    .set noreorder
    .set noat

    .macro R5900_SQ rt, off, rs
        .word (0x1F << 26) | ((\rs) << 21) | ((\rt) << 16) | ((\off) & 0xFFFF)
    .endm

    .macro R5900_LQ rt, off, rs
        .word (0x1E << 26) | ((\rs) << 21) | ((\rt) << 16) | ((\off) & 0xFFFF)
    .endm

    .macro HOOK_STUB id
    .globl gh60_stub_\id
gh60_stub_\id:
        addiu $29, $29, -0x20
        R5900_SQ 24, 0x00, 29
        R5900_SQ 25, 0x10, 29
        j     gh60_common_enter
        addiu $24, $0, \id
    .endm

    .section .text.gh60_tramp, "ax", @progbits
    .p2align 4

# =============================================================================
# Table of 37 original-instruction trampolines (each 16 bytes = 4 words).
# =============================================================================
    .globl gh60_orig_table
gh60_orig_table:
    .rept 37
        nop
        nop
        nop
        nop
    .endr

# =============================================================================
# Per-frame hook entry (target of j gh60_frame_stub; nop at 0x0030AC38)
# Uses dedicated non-reentrant save frame at 0x01FFA000 and C stack 0x01FFAFE0.
# =============================================================================
    .globl gh60_frame_stub
gh60_frame_stub:
    lui   $25, 0x01FF
    ori   $25, $25, 0xA000       # $25 = GH60_FRAME_SAVE (0x01FFA000)

    R5900_SQ 16, 0x100, 25
    R5900_SQ 17, 0x110, 25
    R5900_SQ 18, 0x120, 25
    R5900_SQ 19, 0x130, 25
    R5900_SQ 20, 0x140, 25
    R5900_SQ 21, 0x150, 25
    R5900_SQ 22, 0x160, 25
    R5900_SQ 23, 0x170, 25
    R5900_SQ 28, 0x1C0, 25
    R5900_SQ 29, 0x1D0, 25
    R5900_SQ 30, 0x1E0, 25
    R5900_SQ 31, 0x1F0, 25

    swc1  $f20, 0x250($25)
    swc1  $f21, 0x254($25)
    swc1  $f22, 0x258($25)
    swc1  $f23, 0x25C($25)
    swc1  $f24, 0x260($25)
    swc1  $f25, 0x264($25)
    swc1  $f26, 0x268($25)
    swc1  $f27, 0x26C($25)
    swc1  $f28, 0x270($25)
    swc1  $f29, 0x274($25)
    swc1  $f30, 0x278($25)
    swc1  $f31, 0x27C($25)

    lui   $29, 0x01FF
    ori   $29, $29, 0xAFE0       # private C stack (0x01FFAFE0)
    addu  $16, $25, $0
    jal   gh60_on_frame
    nop

    addu  $24, $16, $0

    lwc1  $f20, 0x250($24)
    lwc1  $f21, 0x254($24)
    lwc1  $f22, 0x258($24)
    lwc1  $f23, 0x25C($24)
    lwc1  $f24, 0x260($24)
    lwc1  $f25, 0x264($24)
    lwc1  $f26, 0x268($24)
    lwc1  $f27, 0x26C($24)
    lwc1  $f28, 0x270($24)
    lwc1  $f29, 0x274($24)
    lwc1  $f30, 0x278($24)
    lwc1  $f31, 0x27C($24)

    R5900_LQ 16, 0x100, 24
    R5900_LQ 17, 0x110, 24
    R5900_LQ 18, 0x120, 24
    R5900_LQ 19, 0x130, 24
    R5900_LQ 20, 0x140, 24
    R5900_LQ 21, 0x150, 24
    R5900_LQ 22, 0x160, 24
    R5900_LQ 23, 0x170, 24
    R5900_LQ 28, 0x1C0, 24
    R5900_LQ 29, 0x1D0, 24
    R5900_LQ 30, 0x1E0, 24
    R5900_LQ 31, 0x1F0, 24

    jr    $31
    nop

# =============================================================================
# 37 Hook Entry Stubs (20 bytes each)
# =============================================================================
    HOOK_STUB 0
    HOOK_STUB 1
    HOOK_STUB 2
    HOOK_STUB 3
    HOOK_STUB 4
    HOOK_STUB 5
    HOOK_STUB 6
    HOOK_STUB 7
    HOOK_STUB 8
    HOOK_STUB 9
    HOOK_STUB 10
    HOOK_STUB 11
    HOOK_STUB 12
    HOOK_STUB 13
    HOOK_STUB 14
    HOOK_STUB 15
    HOOK_STUB 16
    HOOK_STUB 17
    HOOK_STUB 18
    HOOK_STUB 19
    HOOK_STUB 20
    HOOK_STUB 21
    HOOK_STUB 22
    HOOK_STUB 23
    HOOK_STUB 24
    HOOK_STUB 25
    HOOK_STUB 26
    HOOK_STUB 27
    HOOK_STUB 28
    HOOK_STUB 29
    HOOK_STUB 30
    HOOK_STUB 31
    HOOK_STUB 32
    HOOK_STUB 33
    HOOK_STUB 34
    HOOK_STUB 35
    HOOK_STUB 36

# =============================================================================
# Common Hook Enter Trampoline (Coroutine-Safe Pool Allocator)
# =============================================================================
gh60_common_enter:
    # Stash full 128-bit $1 ($at) at 0x01FFA2E0 while scanning the 16-slot pool
    lui   $25, 0x01FF
    ori   $25, $25, 0xA2E0
    R5900_SQ 1, 0x00, 25

    # Allocate first free RegFrame from 0x01FF7400..0x01FFA000 (stride 0x2C0)
    lui   $25, 0x01FF
    ori   $25, $25, 0x7400
gh60_pool_scan:
    lw    $1, 0x28C($25)         # check frame->in_use
    beq   $1, $0, gh60_pool_got
    nop
    addiu $25, $25, 0x2C0
    j     gh60_pool_scan
    nop

gh60_pool_got:
    addiu $1, $0, 1
    sw    $1, 0x28C($25)         # claim frame->in_use = 1

    # Move stashed 128-bit $1 ($at) into frame->gpr[1]
    lui   $1, 0x01FF
    ori   $1, $1, 0xA2E0
    R5900_LQ 1, 0x00, 1
    R5900_SQ 1, 0x010, 25

    # Save $2..$23, $28, $30, $31 (full 128-bit)
    R5900_SQ 2,  0x020, 25
    R5900_SQ 3,  0x030, 25
    R5900_SQ 4,  0x040, 25
    R5900_SQ 5,  0x050, 25
    R5900_SQ 6,  0x060, 25
    R5900_SQ 7,  0x070, 25
    R5900_SQ 8,  0x080, 25
    R5900_SQ 9,  0x090, 25
    R5900_SQ 10, 0x0A0, 25
    R5900_SQ 11, 0x0B0, 25
    R5900_SQ 12, 0x0C0, 25
    R5900_SQ 13, 0x0D0, 25
    R5900_SQ 14, 0x0E0, 25
    R5900_SQ 15, 0x0F0, 25
    R5900_SQ 16, 0x100, 25
    R5900_SQ 17, 0x110, 25
    R5900_SQ 18, 0x120, 25
    R5900_SQ 19, 0x130, 25
    R5900_SQ 20, 0x140, 25
    R5900_SQ 21, 0x150, 25
    R5900_SQ 22, 0x160, 25
    R5900_SQ 23, 0x170, 25
    R5900_SQ 28, 0x1C0, 25
    R5900_SQ 30, 0x1E0, 25
    R5900_SQ 31, 0x1F0, 25

    sw    $24, 0x288($25)        # frame->hook_id

    # Copy original 128-bit $24/$25 from temporary guest stack slot, restore guest $sp
    R5900_LQ 1, 0x00, 29
    R5900_SQ 1, 0x180, 25
    R5900_LQ 1, 0x10, 29
    R5900_SQ 1, 0x190, 25
    addiu $29, $29, 0x20
    R5900_SQ 29, 0x1D0, 25

    # Save all 32 FPRs
    swc1  $f0,  0x200($25)
    swc1  $f1,  0x204($25)
    swc1  $f2,  0x208($25)
    swc1  $f3,  0x20C($25)
    swc1  $f4,  0x210($25)
    swc1  $f5,  0x214($25)
    swc1  $f6,  0x218($25)
    swc1  $f7,  0x21C($25)
    swc1  $f8,  0x220($25)
    swc1  $f9,  0x224($25)
    swc1  $f10, 0x228($25)
    swc1  $f11, 0x22C($25)
    swc1  $f12, 0x230($25)
    swc1  $f13, 0x234($25)
    swc1  $f14, 0x238($25)
    swc1  $f15, 0x23C($25)
    swc1  $f16, 0x240($25)
    swc1  $f17, 0x244($25)
    swc1  $f18, 0x248($25)
    swc1  $f19, 0x24C($25)
    swc1  $f20, 0x250($25)
    swc1  $f21, 0x254($25)
    swc1  $f22, 0x258($25)
    swc1  $f23, 0x25C($25)
    swc1  $f24, 0x260($25)
    swc1  $f25, 0x264($25)
    swc1  $f26, 0x268($25)
    swc1  $f27, 0x26C($25)
    swc1  $f28, 0x270($25)
    swc1  $f29, 0x274($25)
    swc1  $f30, 0x278($25)
    swc1  $f31, 0x27C($25)

    mfhi  $1
    sw    $1, 0x280($25)
    mflo  $1
    sw    $1, 0x284($25)

    # Call gh60_pre_hook(hook_id, frame) on private C call stack
    lui   $29, 0x01FF
    ori   $29, $29, 0xAFE0
    addu  $4,  $24, $0
    addu  $5,  $25, $0
    addu  $16, $25, $0           # $s0 = frame
    jal   gh60_pre_hook
    nop

    # Dispatch on return mode: 0=POST, 1=SKIP, 2=TAIL
    addiu $1, $0, 1
    beq   $2, $1, gh60_epilogue_return
    nop
    addiu $1, $0, 2
    beq   $2, $1, gh60_tail_call_orig
    nop

    # --- Mode 0 (GH60_ACT_POST): call orig_F, return via gh60_common_return ---
    lw    $25, 0x288($16)        # hook_id
    sll   $25, $25, 4
    lui   $1,  %hi(gh60_orig_table)
    addiu $1,  $1, %lo(gh60_orig_table)
    addu  $25, $25, $1           # $25 = orig_trampoline[hook_id]
    addu  $24, $16, $0           # $24 = frame

    lw    $1, 0x280($24)
    mthi  $1
    lw    $1, 0x284($24)
    mtlo  $1

    lwc1  $f0,  0x200($24)
    lwc1  $f1,  0x204($24)
    lwc1  $f2,  0x208($24)
    lwc1  $f3,  0x20C($24)
    lwc1  $f4,  0x210($24)
    lwc1  $f5,  0x214($24)
    lwc1  $f6,  0x218($24)
    lwc1  $f7,  0x21C($24)
    lwc1  $f8,  0x220($24)
    lwc1  $f9,  0x224($24)
    lwc1  $f10, 0x228($24)
    lwc1  $f11, 0x22C($24)
    lwc1  $f12, 0x230($24)
    lwc1  $f13, 0x234($24)
    lwc1  $f14, 0x238($24)
    lwc1  $f15, 0x23C($24)
    lwc1  $f16, 0x240($24)
    lwc1  $f17, 0x244($24)
    lwc1  $f18, 0x248($24)
    lwc1  $f19, 0x24C($24)
    lwc1  $f20, 0x250($24)
    lwc1  $f21, 0x254($24)
    lwc1  $f22, 0x258($24)
    lwc1  $f23, 0x25C($24)
    lwc1  $f24, 0x260($24)
    lwc1  $f25, 0x264($24)
    lwc1  $f26, 0x268($24)
    lwc1  $f27, 0x26C($24)
    lwc1  $f28, 0x270($24)
    lwc1  $f29, 0x274($24)
    lwc1  $f30, 0x278($24)
    lwc1  $f31, 0x27C($24)

    R5900_LQ 1,  0x010, 24
    R5900_LQ 2,  0x020, 24
    R5900_LQ 3,  0x030, 24
    R5900_LQ 4,  0x040, 24
    R5900_LQ 5,  0x050, 24
    R5900_LQ 6,  0x060, 24
    R5900_LQ 7,  0x070, 24
    R5900_LQ 8,  0x080, 24
    R5900_LQ 9,  0x090, 24
    R5900_LQ 10, 0x0A0, 24
    R5900_LQ 11, 0x0B0, 24
    R5900_LQ 12, 0x0C0, 24
    R5900_LQ 13, 0x0D0, 24
    R5900_LQ 14, 0x0E0, 24
    R5900_LQ 15, 0x0F0, 24
    R5900_LQ 16, 0x100, 24
    R5900_LQ 17, 0x110, 24
    R5900_LQ 18, 0x120, 24
    R5900_LQ 19, 0x130, 24
    R5900_LQ 20, 0x140, 24
    R5900_LQ 21, 0x150, 24
    R5900_LQ 22, 0x160, 24
    R5900_LQ 23, 0x170, 24
    R5900_LQ 28, 0x1C0, 24
    R5900_LQ 29, 0x1D0, 24
    R5900_LQ 30, 0x1E0, 24

    # Push ONLY 16 bytes on THIS thread's own $sp holding its exact RegFrame*!
    # (Verified 0/37 hooked functions read stack args.)
    addiu $29, $29, -0x10
    sw    $24, 0x00($29)

    lui   $31, %hi(gh60_common_return)
    addiu $31, $31, %lo(gh60_common_return)
    jr    $25
    R5900_LQ 24, 0x180, 24

# =============================================================================
# Mode 2 (GH60_ACT_TAIL): release pool slot NOW, restore untouched $sp & $ra,
# and tail-jump directly to orig_trampoline[hook_id]!
# =============================================================================
gh60_tail_call_orig:
    lw    $25, 0x288($16)
    sll   $25, $25, 4
    lui   $1,  %hi(gh60_orig_table)
    addiu $1,  $1, %lo(gh60_orig_table)
    addu  $25, $25, $1
    addu  $24, $16, $0

    lw    $1, 0x280($24)
    mthi  $1
    lw    $1, 0x284($24)
    mtlo  $1

    lwc1  $f0,  0x200($24)
    lwc1  $f1,  0x204($24)
    lwc1  $f2,  0x208($24)
    lwc1  $f3,  0x20C($24)
    lwc1  $f4,  0x210($24)
    lwc1  $f5,  0x214($24)
    lwc1  $f6,  0x218($24)
    lwc1  $f7,  0x21C($24)
    lwc1  $f8,  0x220($24)
    lwc1  $f9,  0x224($24)
    lwc1  $f10, 0x228($24)
    lwc1  $f11, 0x22C($24)
    lwc1  $f12, 0x230($24)
    lwc1  $f13, 0x234($24)
    lwc1  $f14, 0x238($24)
    lwc1  $f15, 0x23C($24)
    lwc1  $f16, 0x240($24)
    lwc1  $f17, 0x244($24)
    lwc1  $f18, 0x248($24)
    lwc1  $f19, 0x24C($24)
    lwc1  $f20, 0x250($24)
    lwc1  $f21, 0x254($24)
    lwc1  $f22, 0x258($24)
    lwc1  $f23, 0x25C($24)
    lwc1  $f24, 0x260($24)
    lwc1  $f25, 0x264($24)
    lwc1  $f26, 0x268($24)
    lwc1  $f27, 0x26C($24)
    lwc1  $f28, 0x270($24)
    lwc1  $f29, 0x274($24)
    lwc1  $f30, 0x278($24)
    lwc1  $f31, 0x27C($24)

    R5900_LQ 1,  0x010, 24
    R5900_LQ 2,  0x020, 24
    R5900_LQ 3,  0x030, 24
    R5900_LQ 4,  0x040, 24
    R5900_LQ 5,  0x050, 24
    R5900_LQ 6,  0x060, 24
    R5900_LQ 7,  0x070, 24
    R5900_LQ 8,  0x080, 24
    R5900_LQ 9,  0x090, 24
    R5900_LQ 10, 0x0A0, 24
    R5900_LQ 11, 0x0B0, 24
    R5900_LQ 12, 0x0C0, 24
    R5900_LQ 13, 0x0D0, 24
    R5900_LQ 14, 0x0E0, 24
    R5900_LQ 15, 0x0F0, 24
    R5900_LQ 16, 0x100, 24
    R5900_LQ 17, 0x110, 24
    R5900_LQ 18, 0x120, 24
    R5900_LQ 19, 0x130, 24
    R5900_LQ 20, 0x140, 24
    R5900_LQ 21, 0x150, 24
    R5900_LQ 22, 0x160, 24
    R5900_LQ 23, 0x170, 24
    R5900_LQ 28, 0x1C0, 24
    R5900_LQ 29, 0x1D0, 24
    R5900_LQ 30, 0x1E0, 24
    R5900_LQ 31, 0x1F0, 24

    sw    $0, 0x28C($24)         # release pool slot BEFORE entering orig_F!
    jr    $25
    R5900_LQ 24, 0x180, 24

# =============================================================================
# Common Return Landing Pad (orig_F returns here via jr $ra)
# Pops THIS thread's exact RegFrame* from 0($sp)!
# =============================================================================
gh60_common_return:
    lw    $25, 0x00($29)         # $25 = THIS exact call's RegFrame*!
    addiu $29, $29, 0x10         # restore exact guest $sp

    R5900_SQ 2, 0x020, 25
    R5900_SQ 3, 0x030, 25
    swc1  $f0, 0x200($25)
    swc1  $f1, 0x204($25)

    lui   $29, 0x01FF
    ori   $29, $29, 0xAFE0       # private C call stack
    lw    $4,  0x288($25)
    addu  $5,  $25, $0
    addu  $16, $25, $0
    jal   gh60_post_hook
    nop

# =============================================================================
# Shared Epilogue ($16 = frame): restore regs, release pool slot, return!
# =============================================================================
gh60_epilogue_return:
    addu  $24, $16, $0

    lwc1  $f0,  0x200($24)
    lwc1  $f1,  0x204($24)
    lwc1  $f20, 0x250($24)
    lwc1  $f21, 0x254($24)
    lwc1  $f22, 0x258($24)
    lwc1  $f23, 0x25C($24)
    lwc1  $f24, 0x260($24)
    lwc1  $f25, 0x264($24)
    lwc1  $f26, 0x268($24)
    lwc1  $f27, 0x26C($24)
    lwc1  $f28, 0x270($24)
    lwc1  $f29, 0x274($24)
    lwc1  $f30, 0x278($24)
    lwc1  $f31, 0x27C($24)

    R5900_LQ 2,  0x020, 24
    R5900_LQ 3,  0x030, 24
    R5900_LQ 16, 0x100, 24
    R5900_LQ 17, 0x110, 24
    R5900_LQ 18, 0x120, 24
    R5900_LQ 19, 0x130, 24
    R5900_LQ 20, 0x140, 24
    R5900_LQ 21, 0x150, 24
    R5900_LQ 22, 0x160, 24
    R5900_LQ 23, 0x170, 24
    R5900_LQ 28, 0x1C0, 24
    R5900_LQ 29, 0x1D0, 24
    R5900_LQ 30, 0x1E0, 24
    R5900_LQ 31, 0x1F0, 24

    sw    $0, 0x28C($24)         # release pool slot AFTER restoring all regs!
    jr    $31
    nop
