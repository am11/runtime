// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "AsmMacros_Shared.h"

// TODO-S390X: NativeAOT support (TSF_DoNotTriggerGc handling and writing back the preserved registers)

//
// Prologue of the funclet calling helpers. They save all callee-saved registers since the funclets do not
// preserve them. r6 - r15 are saved in the register save area of the caller and f8 - f15 in the frame.
//
#define FUNCLET_CALL_FRAME_SIZE (160 + 64)

.macro FUNCLET_CALL_PROLOGUE
        stmg    %r6, %r15, 48(%r15)
        .cfi_offset 6, -112
        .cfi_offset 7, -104
        .cfi_offset 8, -96
        .cfi_offset 9, -88
        .cfi_offset 10, -80
        .cfi_offset 11, -72
        .cfi_offset 12, -64
        .cfi_offset 13, -56
        .cfi_offset 14, -48
        .cfi_offset 15, -40
        PROLOG_STACK_ALLOC FUNCLET_CALL_FRAME_SIZE
        SAVE_FLOAT_CALLEESAVED_REGISTERS %r15, 160
.endm

//
// Epilogue of the funclet calling helpers
//
.macro FUNCLET_CALL_EPILOGUE
        RESTORE_FLOAT_CALLEESAVED_REGISTERS %r15, 160
        EPILOG_STACK_FREE FUNCLET_CALL_FRAME_SIZE
        lmg     %r6, %r15, 48(%r15)
        .cfi_restore 6
        .cfi_restore 7
        .cfi_restore 8
        .cfi_restore 9
        .cfi_restore 10
        .cfi_restore 11
        .cfi_restore 12
        .cfi_restore 13
        .cfi_restore 14
        .cfi_restore 15
.endm

//////////////////////////////////////////////////////////////////////////////////////////////////////////////
//
// UINT_PTR CallEHFunclet(Object* pThrowable, PCODE pFunclet, void* pRegs, UINT_PTR* pFuncletCallerSP)
//
// Calls a catch or finally funclet with the preserved registers of the parent frame loaded from pRegs.
//
// INPUT:  r2:  exception object (null for finally funclets)
//         r3:  funclet address
//         r4:  CONTEXT*
//         r5:  address where the SP of this helper (the funclet's caller) is saved
//
// OUTPUT: r2:  resume address for catch funclets
//
//////////////////////////////////////////////////////////////////////////////////////////////////////////////
NESTED_ENTRY CallEHFunclet, _TEXT, NoHandler

        FUNCLET_CALL_PROLOGUE

        stg     %r15, 0(%r5)

        LOAD_FUNCLET_FP_REGISTERS %r4
        LOAD_FUNCLET_REGISTERS %r4

        basr    %r14, %r3

ALTERNATE_ENTRY CallEHFunclet2

        FUNCLET_CALL_EPILOGUE
        EPILOG_RETURN

NESTED_END CallEHFunclet, _TEXT

//////////////////////////////////////////////////////////////////////////////////////////////////////////////
//
// int CallEHFilterFunclet(Object* pThrowable, void* pRegs, PCODE pFilter, UINT_PTR* pFuncletCallerSP)
//
// Calls a filter funclet with the frame pointer of the parent frame loaded from pRegs.
//
// INPUT:  r2:  exception object
//         r3:  CONTEXT*
//         r4:  filter funclet address
//         r5:  address where the SP of this helper (the funclet's caller) is saved
//
// OUTPUT: r2:  result of the filter execution
//
//////////////////////////////////////////////////////////////////////////////////////////////////////////////
NESTED_ENTRY CallEHFilterFunclet, _TEXT, NoHandler

        FUNCLET_CALL_PROLOGUE

        stg     %r15, 0(%r5)

        LOAD_FUNCLET_FRAME_POINTER %r3

        basr    %r14, %r4

ALTERNATE_ENTRY CallEHFilterFunclet2

        FUNCLET_CALL_EPILOGUE
        EPILOG_RETURN

NESTED_END CallEHFilterFunclet, _TEXT
