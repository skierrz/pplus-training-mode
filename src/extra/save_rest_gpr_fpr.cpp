// Local PowerPC EABI GPR/FPR save/restore ladders for MEM2 modules (extra / extra2).
//
// Extra and extra2 run in MEM2 (PokemonResource / AssistFigureResource), >32 MiB from the game's DOL in
// MEM1. Without local definitions, MWCC emits external calls to Brawl's
// _savegpr_*/_restgpr_*/_savefpr_*/_restfpr_* runtime helpers, each of which
// requires a 16-byte MEM2->MEM1 far-call trampoline stub and an indirect bctr
// hop on every function prologue and epilogue. Providing the four contiguous
// 0x4C-byte ladders locally eliminates all 36+ DOL trampoline stubs and makes
// every prologue/epilogue a direct local bl.
#ifdef __MWERKS__

extern "C" {
void __save_gpr();
void __restore_gpr();
void __save_fpr();
void __restore_fpr();

void _savegpr_14(); void _savegpr_15(); void _savegpr_16(); void _savegpr_17();
void _savegpr_18(); void _savegpr_19(); void _savegpr_20(); void _savegpr_21();
void _savegpr_22(); void _savegpr_23(); void _savegpr_24(); void _savegpr_25();
void _savegpr_26(); void _savegpr_27(); void _savegpr_28(); void _savegpr_29();
void _savegpr_30(); void _savegpr_31();

void _restgpr_14(); void _restgpr_15(); void _restgpr_16(); void _restgpr_17();
void _restgpr_18(); void _restgpr_19(); void _restgpr_20(); void _restgpr_21();
void _restgpr_22(); void _restgpr_23(); void _restgpr_24(); void _restgpr_25();
void _restgpr_26(); void _restgpr_27(); void _restgpr_28(); void _restgpr_29();
void _restgpr_30(); void _restgpr_31();

void _savefpr_14(); void _savefpr_15(); void _savefpr_16(); void _savefpr_17();
void _savefpr_18(); void _savefpr_19(); void _savefpr_20(); void _savefpr_21();
void _savefpr_22(); void _savefpr_23(); void _savefpr_24(); void _savefpr_25();
void _savefpr_26(); void _savefpr_27(); void _savefpr_28(); void _savefpr_29();
void _savefpr_30(); void _savefpr_31();

void _restfpr_14(); void _restfpr_15(); void _restfpr_16(); void _restfpr_17();
void _restfpr_18(); void _restfpr_19(); void _restfpr_20(); void _restfpr_21();
void _restfpr_22(); void _restfpr_23(); void _restfpr_24(); void _restfpr_25();
void _restfpr_26(); void _restfpr_27(); void _restfpr_28(); void _restfpr_29();
void _restfpr_30(); void _restfpr_31();

asm void __save_gpr()
{
    nofralloc
    entry _savegpr_14
    stw r14, -72(r11)
    entry _savegpr_15
    stw r15, -68(r11)
    entry _savegpr_16
    stw r16, -64(r11)
    entry _savegpr_17
    stw r17, -60(r11)
    entry _savegpr_18
    stw r18, -56(r11)
    entry _savegpr_19
    stw r19, -52(r11)
    entry _savegpr_20
    stw r20, -48(r11)
    entry _savegpr_21
    stw r21, -44(r11)
    entry _savegpr_22
    stw r22, -40(r11)
    entry _savegpr_23
    stw r23, -36(r11)
    entry _savegpr_24
    stw r24, -32(r11)
    entry _savegpr_25
    stw r25, -28(r11)
    entry _savegpr_26
    stw r26, -24(r11)
    entry _savegpr_27
    stw r27, -20(r11)
    entry _savegpr_28
    stw r28, -16(r11)
    entry _savegpr_29
    stw r29, -12(r11)
    entry _savegpr_30
    stw r30, -8(r11)
    entry _savegpr_31
    stw r31, -4(r11)
    blr
}

asm void __restore_gpr()
{
    nofralloc
    entry _restgpr_14
    lwz r14, -72(r11)
    entry _restgpr_15
    lwz r15, -68(r11)
    entry _restgpr_16
    lwz r16, -64(r11)
    entry _restgpr_17
    lwz r17, -60(r11)
    entry _restgpr_18
    lwz r18, -56(r11)
    entry _restgpr_19
    lwz r19, -52(r11)
    entry _restgpr_20
    lwz r20, -48(r11)
    entry _restgpr_21
    lwz r21, -44(r11)
    entry _restgpr_22
    lwz r22, -40(r11)
    entry _restgpr_23
    lwz r23, -36(r11)
    entry _restgpr_24
    lwz r24, -32(r11)
    entry _restgpr_25
    lwz r25, -28(r11)
    entry _restgpr_26
    lwz r26, -24(r11)
    entry _restgpr_27
    lwz r27, -20(r11)
    entry _restgpr_28
    lwz r28, -16(r11)
    entry _restgpr_29
    lwz r29, -12(r11)
    entry _restgpr_30
    lwz r30, -8(r11)
    entry _restgpr_31
    lwz r31, -4(r11)
    blr
}

asm void __save_fpr()
{
    nofralloc
    entry _savefpr_14
    stfd f14, -144(r11)
    entry _savefpr_15
    stfd f15, -136(r11)
    entry _savefpr_16
    stfd f16, -128(r11)
    entry _savefpr_17
    stfd f17, -120(r11)
    entry _savefpr_18
    stfd f18, -112(r11)
    entry _savefpr_19
    stfd f19, -104(r11)
    entry _savefpr_20
    stfd f20, -96(r11)
    entry _savefpr_21
    stfd f21, -88(r11)
    entry _savefpr_22
    stfd f22, -80(r11)
    entry _savefpr_23
    stfd f23, -72(r11)
    entry _savefpr_24
    stfd f24, -64(r11)
    entry _savefpr_25
    stfd f25, -56(r11)
    entry _savefpr_26
    stfd f26, -48(r11)
    entry _savefpr_27
    stfd f27, -40(r11)
    entry _savefpr_28
    stfd f28, -32(r11)
    entry _savefpr_29
    stfd f29, -24(r11)
    entry _savefpr_30
    stfd f30, -16(r11)
    entry _savefpr_31
    stfd f31, -8(r11)
    blr
}

asm void __restore_fpr()
{
    nofralloc
    entry _restfpr_14
    lfd f14, -144(r11)
    entry _restfpr_15
    lfd f15, -136(r11)
    entry _restfpr_16
    lfd f16, -128(r11)
    entry _restfpr_17
    lfd f17, -120(r11)
    entry _restfpr_18
    lfd f18, -112(r11)
    entry _restfpr_19
    lfd f19, -104(r11)
    entry _restfpr_20
    lfd f20, -96(r11)
    entry _restfpr_21
    lfd f21, -88(r11)
    entry _restfpr_22
    lfd f22, -80(r11)
    entry _restfpr_23
    lfd f23, -72(r11)
    entry _restfpr_24
    lfd f24, -64(r11)
    entry _restfpr_25
    lfd f25, -56(r11)
    entry _restfpr_26
    lfd f26, -48(r11)
    entry _restfpr_27
    lfd f27, -40(r11)
    entry _restfpr_28
    lfd f28, -32(r11)
    entry _restfpr_29
    lfd f29, -24(r11)
    entry _restfpr_30
    lfd f30, -16(r11)
    entry _restfpr_31
    lfd f31, -8(r11)
    blr
}
}

#endif
