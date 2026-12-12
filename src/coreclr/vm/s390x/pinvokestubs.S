// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "asmconstants.h"
#include "unixasmmacros.inc"

// ------------------------------------------------------------------
// IN:
// InlinedCallFrame (r2) = pointer to the InlinedCallFrame data
//
//
    NESTED_ENTRY JIT_PInvokeBegin, _TEXT, NoHandler
        stmg    %r13, %r14, 104(%r15)
        .cfi_offset 13, -56
        .cfi_offset 14, -48
        PROLOG_STACK_ALLOC 160

        lgr     %r13, %r2

        // r13 = pFrame
        // set first slot to the value of InlinedCallFrame identifier (checked by runtime code)
        mvghi   0(%r13), FRAMETYPE_InlinedCallFrame

        mvghi   InlinedCallFrame__m_Datum(%r13), 0

        // The call site SP is the SP of the caller
        la      %r1, 160(%r15)
        stg     %r1, InlinedCallFrame__m_pCallSiteSP(%r13)
        stg     %r14, InlinedCallFrame__m_pCallerReturnAddress(%r13)
        stg     %r11, InlinedCallFrame__m_pCalleeSavedFP(%r13)

        // r2 = GetThread()
        INLINE_GETTHREAD %r2

        stg     %r2, InlinedCallFrame__m_pThread(%r13)

        // pFrame->m_Next = pThread->m_pFrame;
        lg      %r1, Thread_m_pFrame(%r2)
        stg     %r1, Frame__m_Next(%r13)

        // pThread->m_pFrame = pFrame;
        stg     %r13, Thread_m_pFrame(%r2)

        // pThread->m_fPreemptiveGCDisabled = 0
        mvhi    Thread_m_fPreemptiveGCDisabled(%r2), 0

        EPILOG_STACK_FREE 160
        lmg     %r13, %r14, 104(%r15)
        .cfi_restore 13
        .cfi_restore 14
        EPILOG_RETURN

    NESTED_END JIT_PInvokeBegin, _TEXT

// ------------------------------------------------------------------
// IN:
// InlinedCallFrame (r2) = pointer to the InlinedCallFrame data
//
//
    LEAF_ENTRY JIT_PInvokeEnd, _TEXT

        lg      %r3, InlinedCallFrame__m_pThread(%r2)
        // r2 = pFrame
        // r3 = pThread

        // pThread->m_fPreemptiveGCDisabled = 1
        mvhi    Thread_m_fPreemptiveGCDisabled(%r3), 1

        // Check return trap
        PREPARE_EXTERNAL_VAR  g_TrapReturningThreads, %r1
        lt      %r1, 0(%r1)
        jnz     LOCAL_LABEL(RarePath)

        // pThread->m_pFrame = pFrame->m_Next
        lg      %r1, Frame__m_Next(%r2)
        stg     %r1, Thread_m_pFrame(%r3)

        br      %r14

LOCAL_LABEL(RarePath):
        jg      EXTERNAL_C_FUNC(JIT_PInvokeEndRarePath)

    LEAF_END JIT_PInvokeEnd, _TEXT
