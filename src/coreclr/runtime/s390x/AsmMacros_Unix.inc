// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

// On entry to a function the CFA is %r15 + 160. Every caller provides a 160 byte register save area at
// 0(%r15), owned by the callee, that holds the slot of rN at N * 8.

.macro NESTED_ENTRY Name, Section, Handler
        LEAF_ENTRY \Name, \Section
        .ifnc \Handler, NoHandler
        .cfi_personality 0x1b, C_FUNC(\Handler) // 0x1b == DW_EH_PE_pcrel | DW_EH_PE_sdata4
        .endif
.endm

.macro NESTED_END Name, Section
        LEAF_END \Name, \Section
.endm

.macro PATCH_LABEL Name
        .global C_FUNC(\Name)
C_FUNC(\Name):
.endm

.macro LEAF_ENTRY Name, Section
        .global C_FUNC(\Name)
        .type \Name, %function
        .balign 8
C_FUNC(\Name):
        .cfi_startproc
.endm

.macro LEAF_END Name, Section
        .size \Name, .-\Name
        .cfi_endproc
.endm

.macro LEAF_END_MARKED Name, Section
C_FUNC(\Name\()_End):
        .global C_FUNC(\Name\()_End)
        LEAF_END \Name, \Section
        // make sure this symbol gets its own address
        nopr
.endm

.macro ALTERNATE_ENTRY Name
        .global C_FUNC(\Name)
        .hidden C_FUNC(\Name)
C_FUNC(\Name):
.endm

.macro LABELED_RETURN_ADDRESS Name
        .global C_FUNC(\Name)
        .hidden C_FUNC(\Name)
C_FUNC(\Name):
.endm

// Loads the address of a global variable
.macro PREPARE_EXTERNAL_VAR Name, HelperReg
        lgrl    \HelperReg, C_FUNC(\Name)@GOTENT
.endm

.macro PROLOG_STACK_ALLOC Size
        lay     %r15, -(\Size)(%r15)
        .cfi_adjust_cfa_offset \Size
.endm

.macro EPILOG_STACK_FREE Size
        lay     %r15, (\Size)(%r15)
        .cfi_adjust_cfa_offset -(\Size)
.endm

// Saves r6 - r14 at ofs(%r15) after the stack has been allocated
.macro PROLOG_SAVE_CALLEESAVED_REGISTERS ofs
        stmg    %r6, %r14, (\ofs)(%r15)
        .cfi_rel_offset 6, (\ofs)
        .cfi_rel_offset 7, (\ofs) + 8
        .cfi_rel_offset 8, (\ofs) + 16
        .cfi_rel_offset 9, (\ofs) + 24
        .cfi_rel_offset 10, (\ofs) + 32
        .cfi_rel_offset 11, (\ofs) + 40
        .cfi_rel_offset 12, (\ofs) + 48
        .cfi_rel_offset 13, (\ofs) + 56
        .cfi_rel_offset 14, (\ofs) + 64
.endm

.macro EPILOG_RESTORE_CALLEESAVED_REGISTERS ofs
        lmg     %r6, %r14, (\ofs)(%r15)
        .cfi_restore 6
        .cfi_restore 7
        .cfi_restore 8
        .cfi_restore 9
        .cfi_restore 10
        .cfi_restore 11
        .cfi_restore 12
        .cfi_restore 13
        .cfi_restore 14
.endm

.macro EPILOG_RETURN
        br      %r14
.endm

.macro EPILOG_BRANCH Target
        jg      \Target
.endm

.macro EPILOG_BRANCH_REG reg
        br      \reg
.endm

.macro SAVE_ARGUMENT_REGISTERS reg, ofs
        stmg    %r2, %r6, (\ofs)(\reg)
.endm

.macro RESTORE_ARGUMENT_REGISTERS reg, ofs
        lmg     %r2, %r6, (\ofs)(\reg)
.endm

.macro SAVE_FLOAT_ARGUMENT_REGISTERS reg, ofs
        std     %f0, (\ofs)(\reg)
        std     %f2, (\ofs + 8)(\reg)
        std     %f4, (\ofs + 16)(\reg)
        std     %f6, (\ofs + 24)(\reg)
.endm

.macro RESTORE_FLOAT_ARGUMENT_REGISTERS reg, ofs
        ld      %f0, (\ofs)(\reg)
        ld      %f2, (\ofs + 8)(\reg)
        ld      %f4, (\ofs + 16)(\reg)
        ld      %f6, (\ofs + 24)(\reg)
.endm

.macro SAVE_FLOAT_CALLEESAVED_REGISTERS reg, ofs
        std     %f8, (\ofs)(\reg)
        std     %f9, (\ofs + 8)(\reg)
        std     %f10, (\ofs + 16)(\reg)
        std     %f11, (\ofs + 24)(\reg)
        std     %f12, (\ofs + 32)(\reg)
        std     %f13, (\ofs + 40)(\reg)
        std     %f14, (\ofs + 48)(\reg)
        std     %f15, (\ofs + 56)(\reg)
.endm

.macro RESTORE_FLOAT_CALLEESAVED_REGISTERS reg, ofs
        ld      %f8, (\ofs)(\reg)
        ld      %f9, (\ofs + 8)(\reg)
        ld      %f10, (\ofs + 16)(\reg)
        ld      %f11, (\ofs + 24)(\reg)
        ld      %f12, (\ofs + 32)(\reg)
        ld      %f13, (\ofs + 40)(\reg)
        ld      %f14, (\ofs + 48)(\reg)
        ld      %f15, (\ofs + 56)(\reg)
.endm

.macro EMIT_BREAKPOINT
        .word   0x0001
.endm

.macro InterlockedOperationBarrier
        bcr     14, %r0
.endm

//-----------------------------------------------------------------------------
// The following group of macros assist in implementing prologs and epilogs for methods that set up TransitionFrame.
//
// PROLOG_WITH_TRANSITION_BLOCK should be called first in the method and comprises the entire prolog
// (i.e. don't modify SP after calling this). The locals must be 8 byte aligned.
//
// Stack layout (from low to high address):
//
// register save area for the callees (160 bytes)
// extra locals
// FloatCalleeSavedRegisters (f8 - f15) if pushCalleeSavedFloatRegs=1
// FloatArgumentRegisters (f0, f2, f4, f6) if SaveFPRegs=1
// struct TransitionBlock
// {
//     CalleeSavedRegisters (r6 - r14)
//     ---- stack pointer of the caller ----
//     register save area of the caller, the argument registers r2 - r6 are saved in their slots
// }
// Stack arguments
//
.macro PROLOG_WITH_TRANSITION_BLOCK extraParameters = 0, extraLocals = 0, SaveFPRegs = 1, pushCalleeSavedFloatRegs = 0
        __PWTB_SaveFPArgs = \SaveFPRegs
        __PWTB_PushCalleeSavedFloatRegs = \pushCalleeSavedFloatRegs

        __PWTB_FloatCalleeSavedRegisters = 160 + \extraLocals

        .if (__PWTB_PushCalleeSavedFloatRegs == 1)
        __PWTB_FloatArgumentRegisters = __PWTB_FloatCalleeSavedRegisters + 64
        .else
        __PWTB_FloatArgumentRegisters = __PWTB_FloatCalleeSavedRegisters
        .endif

        __PWTB_TransitionBlock = __PWTB_FloatArgumentRegisters

        .if (__PWTB_SaveFPArgs == 1)
        __PWTB_TransitionBlock = __PWTB_TransitionBlock + SIZEOF__FloatArgumentRegisters
        .endif

        __PWTB_CalleeSavedRegisters = __PWTB_TransitionBlock
        __PWTB_StackAlloc = __PWTB_TransitionBlock + SIZEOF__CalleeSavedRegisters
        __PWTB_ArgumentRegisters = __PWTB_TransitionBlock + OFFSETOF__TransitionBlock__m_argumentRegisters

        PROLOG_STACK_ALLOC __PWTB_StackAlloc
        PROLOG_SAVE_CALLEESAVED_REGISTERS __PWTB_CalleeSavedRegisters

        SAVE_ARGUMENT_REGISTERS %r15, __PWTB_ArgumentRegisters

        .if (__PWTB_SaveFPArgs == 1)
        SAVE_FLOAT_ARGUMENT_REGISTERS %r15, __PWTB_FloatArgumentRegisters
        .endif

        .if (__PWTB_PushCalleeSavedFloatRegs == 1)
        SAVE_FLOAT_CALLEESAVED_REGISTERS %r15, __PWTB_FloatCalleeSavedRegisters
        .endif
.endm

.macro EPILOG_WITH_TRANSITION_BLOCK_RETURN
        EPILOG_RESTORE_CALLEESAVED_REGISTERS __PWTB_CalleeSavedRegisters
        EPILOG_STACK_FREE __PWTB_StackAlloc
        br      %r14
.endm

//-----------------------------------------------------------------------------
// Provides a matching epilog to PROLOG_WITH_TRANSITION_BLOCK and ends by preparing for tail-calling.
// Since this is a tail call argument registers are restored. r6 is restored from the argument registers.
// r0 and r1 are preserved.
//
.macro EPILOG_WITH_TRANSITION_BLOCK_TAILCALL
        .if (__PWTB_SaveFPArgs == 1)
        RESTORE_FLOAT_ARGUMENT_REGISTERS %r15, __PWTB_FloatArgumentRegisters
        .endif

        lmg     %r7, %r14, (__PWTB_CalleeSavedRegisters + 8)(%r15)
        .cfi_restore 7
        .cfi_restore 8
        .cfi_restore 9
        .cfi_restore 10
        .cfi_restore 11
        .cfi_restore 12
        .cfi_restore 13
        .cfi_restore 14

        RESTORE_ARGUMENT_REGISTERS %r15, __PWTB_ArgumentRegisters
        .cfi_restore 6

        EPILOG_STACK_FREE __PWTB_StackAlloc
.endm

// Pushes a TransitionBlock on the stack without saving the argument registers.
// See the PROLOG_WITH_TRANSITION_BLOCK macro for the stack layout.
#define __PCPF_StackAlloc (160 + SIZEOF__CalleeSavedRegisters)
.macro PUSH_COOP_PINVOKE_FRAME target
        PROLOG_STACK_ALLOC __PCPF_StackAlloc
        PROLOG_SAVE_CALLEESAVED_REGISTERS 160
        la      \target, 160(%r15)
.endm

.macro POP_COOP_PINVOKE_FRAME
        EPILOG_RESTORE_CALLEESAVED_REGISTERS 160
        EPILOG_STACK_FREE __PCPF_StackAlloc
.endm

// Pushes a full TransitionBlock on the stack including argument registers, floating point argument
// registers and the floating point callee-saved registers. Used for exception throw helpers where we
// need to capture the complete register state.
//
// Stack layout (from low to high address):
//   sp+0:     register save area for the callees (160 bytes)
//   sp+160:   FloatCalleeSavedRegisters (f8 - f15, 64 bytes)
//   sp+224:   FloatArgumentRegisters (f0, f2, f4, f6, 32 bytes)
//   sp+256:   TransitionBlock
//
// On exit, \target contains the TransitionBlock pointer.
#define __PCPFWF_StackAlloc (256 + SIZEOF__CalleeSavedRegisters)
.macro PUSH_COOP_PINVOKE_FRAME_WITH_FLOATS target
        PROLOG_STACK_ALLOC __PCPFWF_StackAlloc
        PROLOG_SAVE_CALLEESAVED_REGISTERS 256
        SAVE_ARGUMENT_REGISTERS %r15, (256 + OFFSETOF__TransitionBlock__m_argumentRegisters)
        SAVE_FLOAT_ARGUMENT_REGISTERS %r15, 224
        SAVE_FLOAT_CALLEESAVED_REGISTERS %r15, 160
        la      \target, 256(%r15)
.endm

// Calls GetThreadHelper and moves the result to the target register. Trashes the volatile registers.
.macro INLINE_GETTHREAD target
        brasl   %r14, EXTERNAL_C_FUNC(GetThreadHelper)
        .ifnc \target, %r2
        lgr     \target, %r2
        .endif
.endm

// Calls GetThreadEEAllocContext and leaves the result in r2. Trashes the volatile registers.
.macro INLINE_GET_ALLOC_CONTEXT_BASE
        brasl   %r14, EXTERNAL_C_FUNC(GetThreadEEAllocContext)
.endm
