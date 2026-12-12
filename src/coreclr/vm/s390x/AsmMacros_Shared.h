// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

// This file is used to allow sharing of assembly code between NativeAOT and CoreCLR, which have different conventions about how to ensure that constants offsets are accessible


#include "asmconstants.h"
#include "unixasmmacros.inc"

.macro TAILCALL_GC_POLL_RARE
        PREPARE_EXTERNAL_VAR g_pPollGC, %r1
        lg      %r1, 0(%r1)
        br      %r1
.endm

// CallEHFunclet and CallEHFilterFunclet load the preserved registers of the parent frame from the CONTEXT.
.macro LOAD_FUNCLET_REGISTERS base
        lmg     %r6, %r13, (OFFSETOF__CONTEXT__R0 + 6 * 8)(\base)
.endm

.macro LOAD_FUNCLET_FP_REGISTERS base
        ld      %f8, (OFFSETOF__CONTEXT__F0 + 8 * 8)(\base)
        ld      %f9, (OFFSETOF__CONTEXT__F0 + 9 * 8)(\base)
        ld      %f10, (OFFSETOF__CONTEXT__F0 + 10 * 8)(\base)
        ld      %f11, (OFFSETOF__CONTEXT__F0 + 11 * 8)(\base)
        ld      %f12, (OFFSETOF__CONTEXT__F0 + 12 * 8)(\base)
        ld      %f13, (OFFSETOF__CONTEXT__F0 + 13 * 8)(\base)
        ld      %f14, (OFFSETOF__CONTEXT__F0 + 14 * 8)(\base)
        ld      %f15, (OFFSETOF__CONTEXT__F0 + 15 * 8)(\base)
.endm

// The frame pointer of the parent frame for filter funclets
.macro LOAD_FUNCLET_FRAME_POINTER base
        lg      %r11, (OFFSETOF__CONTEXT__R0 + 11 * 8)(\base)
.endm
