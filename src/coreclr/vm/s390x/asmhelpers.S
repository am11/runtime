// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "asmconstants.h"
#include "unixasmmacros.inc"

LEAF_ENTRY GetCurrentIP, _TEXT
        lgr     %r2, %r14
        br      %r14
LEAF_END GetCurrentIP, _TEXT

// void* GetCurrentSP(void)//
LEAF_ENTRY GetCurrentSP, _TEXT
        lgr     %r2, %r15
        br      %r14
LEAF_END GetCurrentSP, _TEXT

//-----------------------------------------------------------------------------
// The following Macros help in WRITE_BARRIER Implementations
// WRITE_BARRIER_ENTRY
//
// Declare the start of a write barrier function. Use similarly to NESTED_ENTRY. This is the only legal way
// to declare a write barrier function.
//
.macro WRITE_BARRIER_ENTRY name
        LEAF_ENTRY \name, _TEXT
.endm

// WRITE_BARRIER_END
//
// The partner to WRITE_BARRIER_ENTRY, used like NESTED_END.
//
.macro WRITE_BARRIER_END name
        LEAF_END_MARKED \name, _TEXT
.endm

#define WBS_card_table          0
#define WBS_card_bundle_table   8
#define WBS_GCShadow            16
#define WBS_GCShadowEnd         24
#define WBS_sw_ww_table         32
#define WBS_ephemeral_low       40
#define WBS_ephemeral_high      48
#define WBS_lowest_address      56
#define WBS_highest_address     64

// void JIT_UpdateWriteBarrierState(bool skipEphemeralCheck, size_t writeableOffset)
//
// Update shadow copies of the various state info required for barrier
//
// State info is contained in a literal pool at the end of the patchable code region, which the barriers
// address relative to the instruction pointer.
//
WRITE_BARRIER_ENTRY JIT_UpdateWriteBarrierState
        // r1 = writeable address of the literal pool in the copy of the write barriers
        PREPARE_EXTERNAL_VAR JIT_WriteBarrier_Table_Loc, %r1
        lg      %r1, 0(%r1)
        algr    %r1, %r3

        PREPARE_EXTERNAL_VAR g_card_table, %r4
        lg      %r4, 0(%r4)
        stg     %r4, WBS_card_table(%r1)

#ifdef FEATURE_MANUALLY_MANAGED_CARD_BUNDLES
        PREPARE_EXTERNAL_VAR g_card_bundle_table, %r4
        lg      %r4, 0(%r4)
        stg     %r4, WBS_card_bundle_table(%r1)
#endif

#ifdef WRITE_BARRIER_CHECK
        PREPARE_EXTERNAL_VAR g_GCShadow, %r4
        lg      %r4, 0(%r4)
        stg     %r4, WBS_GCShadow(%r1)
        PREPARE_EXTERNAL_VAR g_GCShadowEnd, %r4
        lg      %r4, 0(%r4)
        stg     %r4, WBS_GCShadowEnd(%r1)
#endif

#ifdef FEATURE_USE_SOFTWARE_WRITE_WATCH_FOR_GC_HEAP
        PREPARE_EXTERNAL_VAR g_write_watch_table, %r4
        lg      %r4, 0(%r4)
        stg     %r4, WBS_sw_ww_table(%r1)
#endif

        ltgr    %r2, %r2
        jnz     LOCAL_LABEL(EphemeralCheckDisabled)

        PREPARE_EXTERNAL_VAR g_ephemeral_low, %r4
        lg      %r4, 0(%r4)
        PREPARE_EXTERNAL_VAR g_ephemeral_high, %r5
        lg      %r5, 0(%r5)
        j       LOCAL_LABEL(EphemeralCheckDone)

LOCAL_LABEL(EphemeralCheckDisabled):
        lghi    %r4, 0
        lghi    %r5, -1

LOCAL_LABEL(EphemeralCheckDone):
        stg     %r4, WBS_ephemeral_low(%r1)
        stg     %r5, WBS_ephemeral_high(%r1)

        PREPARE_EXTERNAL_VAR g_lowest_address, %r4
        lg      %r4, 0(%r4)
        stg     %r4, WBS_lowest_address(%r1)
        PREPARE_EXTERNAL_VAR g_highest_address, %r4
        lg      %r4, 0(%r4)
        stg     %r4, WBS_highest_address(%r1)

        EPILOG_RETURN

WRITE_BARRIER_END JIT_UpdateWriteBarrierState


        .balign 64  // Align to power of two at least as big as patchable literal pool so that it fits optimally in cache line
// ------------------------------------------------------------------
// Start of the writeable code region
LEAF_ENTRY JIT_PatchedCodeStart, _TEXT
        br      %r14
LEAF_END JIT_PatchedCodeStart, _TEXT

//-----------------------------------------------------------------------------
// Simple WriteBarriers
// void JIT_CheckedWriteBarrier(Object** dst, Object* src)
//
// On entry:
//   r2 : the destination address (LHS of the assignment)
//   r3 : the object reference (RHS of the assignment)
//
// On exit:
//   r0, r1 : trashed
//   r2, r3 : preserved
//
WRITE_BARRIER_ENTRY JIT_CheckedWriteBarrier
        larl    %r1, LOCAL_LABEL(wbs_begin)
        clg     %r2, WBS_lowest_address(%r1)
        jl      LOCAL_LABEL(NotInHeap)
        clg     %r2, WBS_highest_address(%r1)
        jl      LOCAL_LABEL(WriteBarrier)

LOCAL_LABEL(NotInHeap):
        stg     %r3, 0(%r2)
        br      %r14
WRITE_BARRIER_END JIT_CheckedWriteBarrier

// void JIT_WriteBarrier(Object** dst, Object* src)
// On entry:
//   r2 : the destination address (LHS of the assignment)
//   r3 : the object reference (RHS of the assignment)
//
// On exit:
//   r0, r1 : trashed
//   r2, r3 : preserved
//
WRITE_BARRIER_ENTRY JIT_WriteBarrier
LOCAL_LABEL(WriteBarrier):
        stg     %r3, 0(%r2)

#ifdef WRITE_BARRIER_CHECK
        // Update GC Shadow Heap. r11 and r12 are spilled to the register save area of the caller.
        stmg    %r11, %r12, 88(%r15)
        larl    %r1, LOCAL_LABEL(wbs_begin)

        // Do not perform the work if g_GCShadow is 0
        ltg     %r12, WBS_GCShadow(%r1)
        jz      LOCAL_LABEL(ShadowUpdateEnd)

        // Compute address of shadow heap location:
        //   pShadow = g_GCShadow + (r2 - g_lowest_address)
        lgr     %r11, %r2
        sg      %r11, WBS_lowest_address(%r1)
        jm      LOCAL_LABEL(ShadowUpdateEnd)
        algr    %r11, %r12

        // if (pShadow >= g_GCShadowEnd) goto end
        clg     %r11, WBS_GCShadowEnd(%r1)
        jhe     LOCAL_LABEL(ShadowUpdateEnd)

        // *pShadow = r3
        stg     %r3, 0(%r11)

        // Ensure that the write to the shadow heap occurs before the read from the GC heap so that race
        // conditions are caught by INVALIDGCVALUE.
        bcr     14, %r0

        // if (*r2 == r3) goto end
        cg      %r3, 0(%r2)
        je      LOCAL_LABEL(ShadowUpdateEnd)

        // *pShadow = INVALIDGCVALUE (0xcccccccd)
        llilf   %r1, 0xcccccccd
        stg     %r1, 0(%r11)
LOCAL_LABEL(ShadowUpdateEnd):
        lmg     %r11, %r12, 88(%r15)
#endif

#ifdef FEATURE_USE_SOFTWARE_WRITE_WATCH_FOR_GC_HEAP
        // Update the write watch table if necessary
        larl    %r1, LOCAL_LABEL(wbs_begin)
        ltg     %r0, WBS_sw_ww_table(%r1)
        jz      LOCAL_LABEL(CheckCardTable)

        srlg    %r1, %r2, 12    // SoftwareWriteWatch::AddressToTableByteIndexShift
        algr    %r1, %r0
        cli     0(%r1), 0
        jne     LOCAL_LABEL(CheckCardTable)
        mvi     0(%r1), 0xFF

LOCAL_LABEL(CheckCardTable):
#endif
        // Branch to Exit if the reference is not in the Gen0 heap
        larl    %r1, LOCAL_LABEL(wbs_begin)
        ltg     %r0, WBS_ephemeral_low(%r1)
        jz      LOCAL_LABEL(SkipEphemeralCheck)

        clg     %r3, WBS_ephemeral_low(%r1)
        jl      LOCAL_LABEL(Exit)
        clg     %r3, WBS_ephemeral_high(%r1)
        jhe     LOCAL_LABEL(Exit)

LOCAL_LABEL(SkipEphemeralCheck):
        // Check if we need to update the card table
        srlg    %r0, %r2, 11
        xilf    %r0, 3          // The GC accesses the card table as 32-bit words
        alg     %r0, WBS_card_table(%r1)
        lgr     %r1, %r0
        cli     0(%r1), 0xFF
        je      LOCAL_LABEL(Exit)
        mvi     0(%r1), 0xFF

#ifdef FEATURE_MANUALLY_MANAGED_CARD_BUNDLES
        // Check if we need to update the card bundle table
        larl    %r1, LOCAL_LABEL(wbs_begin)
        srlg    %r0, %r2, 21
        xilf    %r0, 3          // The GC accesses the card bundle table as 32-bit words
        alg     %r0, WBS_card_bundle_table(%r1)
        lgr     %r1, %r0
        cli     0(%r1), 0xFF
        je      LOCAL_LABEL(Exit)
        mvi     0(%r1), 0xFF
#endif
LOCAL_LABEL(Exit):
        br      %r14
WRITE_BARRIER_END JIT_WriteBarrier

// Begin patchable literal pool
        .balign 64  // Align to power of two at least as big as patchable literal pool so that it fits optimally in cache line
WRITE_BARRIER_ENTRY JIT_WriteBarrier_Table
LOCAL_LABEL(wbs_begin):
        .quad 0     // card_table
        .quad 0     // card_bundle_table
        .quad 0     // GCShadow
        .quad 0     // GCShadowEnd
        .quad 0     // sw_ww_table
        .quad 0     // ephemeral_low
        .quad 0     // ephemeral_high
        .quad 0     // lowest_address
        .quad 0     // highest_address
WRITE_BARRIER_END JIT_WriteBarrier_Table

// ------------------------------------------------------------------
// End of the writeable code region
LEAF_ENTRY JIT_PatchedCodeLast, _TEXT
        br      %r14
LEAF_END JIT_PatchedCodeLast, _TEXT

NESTED_ENTRY ThePreStub, _TEXT, NoHandler
        PROLOG_WITH_TRANSITION_BLOCK

        lgr     %r3, METHODDESC_REGISTER               // pMethodDesc
        la      %r2, __PWTB_TransitionBlock(%r15)      // pTransitionBlock
        brasl   %r14, EXTERNAL_C_FUNC(PreStubWorker)
        lgr     %r1, %r2

        EPILOG_WITH_TRANSITION_BLOCK_TAILCALL
        EPILOG_BRANCH_REG %r1
NESTED_END ThePreStub, _TEXT

// Saves the argument registers and r14 in their slots of the register save area of the caller and
// allocates a register save area for the callees.
.macro PROLOG_SAVE_ARGUMENT_REGISTERS
        stmg    %r2, %r6, 16(%r15)
        stg     %r14, 112(%r15)
        .cfi_offset 14, -48
        SAVE_FLOAT_ARGUMENT_REGISTERS %r15, 128
        PROLOG_STACK_ALLOC 160
.endm

.macro EPILOG_RESTORE_ARGUMENT_REGISTERS
        EPILOG_STACK_FREE 160
        RESTORE_FLOAT_ARGUMENT_REGISTERS %r15, 128
        lmg     %r2, %r6, 16(%r15)
        lg      %r14, 112(%r15)
        .cfi_restore 14
.endm

// ------------------------------------------------------------------
// The call in PInvokeImportPrecode points to this function.
NESTED_ENTRY PInvokeImportThunk, _TEXT, NoHandler
        PROLOG_SAVE_ARGUMENT_REGISTERS

        lgr     %r2, %r0
        brasl   %r14, EXTERNAL_C_FUNC(PInvokeImportWorker)
        lgr     %r1, %r2

        // pop the stack and restore original register state
        EPILOG_RESTORE_ARGUMENT_REGISTERS

        // If we got back from PInvokeImportWorker, the MD has been successfully
        // linked. Proceed to execute the original DLL call.
        EPILOG_BRANCH_REG %r1
NESTED_END PInvokeImportThunk, _TEXT

// ------------------------------------------------------------------
// ThePreStubPatch()
LEAF_ENTRY ThePreStubPatch, _TEXT
.globl C_FUNC(ThePreStubPatchLabel)
C_FUNC(ThePreStubPatchLabel):
        br      %r14
LEAF_END ThePreStubPatch, _TEXT

NESTED_ENTRY TheUMEntryPrestub, _TEXT, NoHandler
        // Save arguments and return address
        PROLOG_SAVE_ARGUMENT_REGISTERS

        lgr     %r2, %r0
        brasl   %r14, EXTERNAL_C_FUNC(TheUMEntryPrestubWorker)
        lgr     %r1, %r2

        // pop the stack and restore original register state
        EPILOG_RESTORE_ARGUMENT_REGISTERS

        // and tailcall to the actual method
        EPILOG_BRANCH_REG %r1
NESTED_END TheUMEntryPrestub, _TEXT

// The FaultingExceptionFrame follows the register save area for the callees.
#define FaultingExceptionFrame_StackAlloc (160 + SIZEOF__FaultingExceptionFrame)
#define FaultingExceptionFrame_FrameOffset 160

.macro GenerateRedirectedStubWithFrame stub, target

        //
        // This is the primary function to which execution will be redirected to.
        //
        NESTED_ENTRY \stub, _TEXT, NoHandler

        //
        // IN: r14: original IP before redirect
        //

        stmg    %r11, %r14, 88(%r15)
        .cfi_offset 11, -72
        .cfi_offset 12, -64
        .cfi_offset 13, -56
        .cfi_offset 14, -48

        // alloc stack for FaultingExceptionFrame.
        PROLOG_STACK_ALLOC FaultingExceptionFrame_StackAlloc

        // Save pointer to FEF for GetFrameFromRedirectedStubStackFrame
        la      %r2, FaultingExceptionFrame_FrameOffset(%r15)

        // Prepare to initialize to NULL
        mvghi   0(%r2), 0                                         // Initialize vtbl (it is not strictly necessary)
        mvhi    FaultingExceptionFrame__m_fFilterExecuted(%r2), 0  // Initialize BOOL for personality routine

        brasl   %r14, EXTERNAL_C_FUNC(\target)
        // Target should not return.
        EMIT_BREAKPOINT

        NESTED_END \stub, _TEXT

.endm

GenerateRedirectedStubWithFrame RedirectForThreadAbort, ThrowControlForThread

#ifdef FEATURE_VIRTUAL_STUB_DISPATCH
// ------------------------------------------------------------------
// ResolveWorkerChainLookupAsmStub
//
// This method will perform a quick chained lookup of the entry if the
//  initial cache lookup fails.
//
// On Entry:
//   r0         contains the address of the indirection (and the flags in the low two bits)
//   8(%r15)    contains our contract the DispatchToken
//   0(%r15)    contains the pointer to the current ResolveCacheElem, or null
// Must be preserved:
//   r2         contains the instance object ref that we are making an interface call on
//  [r3-r6]     contains any additional register arguments for the interface method
//
// On Exit:
//   r2, [r3-r6] arguments for the interface implementation target
//
// On Exit (to ResolveWorkerAsmStub):
//   r0         contains the address of the indirection and the flags in the low two bits.
//   8(%r15)    contains our contract (DispatchToken) or the ResolveCacheElem to promote
//

#define BACKPATCH_FLAG      1
#define PROMOTE_CHAIN_FLAG  2

NESTED_ENTRY ResolveWorkerChainLookupAsmStub, _TEXT, NoHandler
        tmll    %r0, BACKPATCH_FLAG             // First we check if r0 has the BACKPATCH_FLAG set
        jnz     LOCAL_LABEL(Fail)               // If the BACKPATCH_FLAGS is set we will go directly to the ResolveWorkerAsmStub

        lg      %r1, 0(%r15)                    // r1 <= the current ResolveCacheElem
        ltgr    %r1, %r1
        jz      LOCAL_LABEL(Fail)

        stmg    %r11, %r13, 88(%r15)
        lg      %r12, 0(%r2)                    // retrieve the MethodTable from the object ref in r2
        lg      %r13, 8(%r15)                   // the DispatchToken
LOCAL_LABEL(MainLoop):
        lg      %r1, ResolveCacheElem__pNext(%r1)   // r1 <= the next entry in the chain
        ltgr    %r1, %r1
        jz      LOCAL_LABEL(FailRestore)

        // compare our MT with the one in the ResolveCacheElem
        cg      %r12, ResolveCacheElem__pMT(%r1)
        jne     LOCAL_LABEL(MainLoop)

        // compare our DispatchToken with one in the ResolveCacheElem
        cg      %r13, ResolveCacheElem__token(%r1)
        jne     LOCAL_LABEL(MainLoop)

LOCAL_LABEL(Success):
        PREPARE_EXTERNAL_VAR g_dispatch_cache_chain_success_counter, %r11
        lg      %r12, 0(%r11)
        aghi    %r12, -1
        stg     %r12, 0(%r11)
        jl      LOCAL_LABEL(Promote)

        lg      %r1, ResolveCacheElem__target(%r1)  // get the ImplTarget
        lmg     %r11, %r13, 88(%r15)
        br      %r1                                 // branch to interface implementation target

LOCAL_LABEL(Promote):
        // Move this entry to head position of the chain
        mvghi   0(%r11), 256                    // be quick to reset the counter so we don't get a bunch of contending threads
        oill    %r0, PROMOTE_CHAIN_FLAG         // set PROMOTE_CHAIN_FLAG
        stg     %r1, 8(%r15)                    // We pass the ResolveCacheElem to ResolveWorkerAsmStub instead of the DispatchToken

LOCAL_LABEL(FailRestore):
        lmg     %r11, %r13, 88(%r15)

LOCAL_LABEL(Fail):
        jg      C_FUNC(ResolveWorkerAsmStub)    // call the ResolveWorkerAsmStub method to transition into the VM
NESTED_END ResolveWorkerChainLookupAsmStub, _TEXT

// ------------------------------------------------------------------
// void ResolveWorkerAsmStub(args in regs r2-r6 & stack, r0:IndirectionCellAndFlags, 8(%r15):DispatchToken)
//
// The stub dispatch thunk which transfers control to VSD_ResolveWorker.
NESTED_ENTRY ResolveWorkerAsmStub, _TEXT, NoHandler
        PROLOG_WITH_TRANSITION_BLOCK

        // The DispatchToken is in the reserved slot of the register save area of the caller
        lg      %r4, (__PWTB_TransitionBlock + OFFSETOF__TransitionBlock__m_backChain + 8)(%r15)
        la      %r2, __PWTB_TransitionBlock(%r15)   // pTransitionBlock
        lghi    %r5, 3
        ngr     %r5, %r0                            // flags
        lgr     %r3, %r0
        nill    %r3, 0xfffc                         // indirection cell
        brasl   %r14, EXTERNAL_C_FUNC(VSD_ResolveWorker)
        lgr     %r1, %r2

        EPILOG_WITH_TRANSITION_BLOCK_TAILCALL

        EPILOG_BRANCH_REG %r1
NESTED_END ResolveWorkerAsmStub, _TEXT
#endif // FEATURE_VIRTUAL_STUB_DISPATCH

#ifdef FEATURE_HIJACK
// ------------------------------------------------------------------
// Hijack function for functions which return a scalar type or a struct (value type)
//
// The hijacked method has returned, so the register save area of the caller is free. The HijackArgs are kept
// there, starting at the slot of r6.
NESTED_ENTRY OnHijackTripThread, _TEXT, NoHandler
        stmg    %r6, %r14, 48(%r15)
        .cfi_offset 6, -112
        .cfi_offset 7, -104
        .cfi_offset 8, -96
        .cfi_offset 9, -88
        .cfi_offset 10, -80
        .cfi_offset 11, -72
        .cfi_offset 12, -64
        .cfi_offset 13, -56
        .cfi_offset 14, -48

        // save any integral return value(s) and the async continuation return value
        stg     %r2, 120(%r15)
        stg     %r3, 128(%r15)

        // save any FP return value
        std     %f0, 136(%r15)

        PROLOG_STACK_ALLOC 160

        la      %r2, (160 + 48)(%r15)
        brasl   %r14, EXTERNAL_C_FUNC(OnHijackWorker)

        EPILOG_STACK_FREE 160

        // restore any integral and FP return value(s)
        lg      %r2, 120(%r15)
        lg      %r3, 128(%r15)
        ld      %f0, 136(%r15)

        lmg     %r6, %r14, 48(%r15)
        .cfi_restore 6
        .cfi_restore 7
        .cfi_restore 8
        .cfi_restore 9
        .cfi_restore 10
        .cfi_restore 11
        .cfi_restore 12
        .cfi_restore 13
        .cfi_restore 14
        EPILOG_RETURN
NESTED_END OnHijackTripThread, _TEXT

#endif // FEATURE_HIJACK

#ifdef FEATURE_READYTORUN

// TODO-S390X: The ReadyToRun import thunks are expected to pass the indirection cell in r0, and the section
// index and the module in the 0(%r15) and 8(%r15) slots of the register save area of the caller.

NESTED_ENTRY DelayLoad_MethodCall_FakeProlog, _TEXT, NoHandler
C_FUNC(DelayLoad_MethodCall):
        .global C_FUNC(DelayLoad_MethodCall)
        PROLOG_WITH_TRANSITION_BLOCK

        lgr     %r3, %r0                                                            // Indirection cell
        lg      %r4, (__PWTB_TransitionBlock + OFFSETOF__TransitionBlock__m_backChain)(%r15)     // sectionIndex
        lg      %r5, (__PWTB_TransitionBlock + OFFSETOF__TransitionBlock__m_backChain + 8)(%r15) // Module*

        la      %r2, __PWTB_TransitionBlock(%r15)   // pTransitionBlock
        brasl   %r14, EXTERNAL_C_FUNC(ExternalMethodFixupWorker)
        lgr     %r1, %r2

        EPILOG_WITH_TRANSITION_BLOCK_TAILCALL
        EPILOG_BRANCH_REG %r1
NESTED_END DelayLoad_MethodCall_FakeProlog, _TEXT


.macro DynamicHelper frameFlags, suffix
NESTED_ENTRY DelayLoad_Helper\suffix\()_FakeProlog, _TEXT, NoHandler
C_FUNC(DelayLoad_Helper\suffix):
        .global C_FUNC(DelayLoad_Helper\suffix)

        PROLOG_WITH_TRANSITION_BLOCK

        //DynamicHelperWorker(TransitionBlock * pTransitionBlock, TADDR * pCell,
        //                    DWORD sectionIndex, Module * pModule, INT frameFlags)
        lgr     %r3, %r0                                                            // Indirection cell
        lg      %r4, (__PWTB_TransitionBlock + OFFSETOF__TransitionBlock__m_backChain)(%r15)     // sectionIndex
        lg      %r5, (__PWTB_TransitionBlock + OFFSETOF__TransitionBlock__m_backChain + 8)(%r15) // Module*
        lghi    %r6, \frameFlags

        la      %r2, __PWTB_TransitionBlock(%r15)   // pTransitionBlock
        brasl   %r14, EXTERNAL_C_FUNC(DynamicHelperWorker)

        ltgr    %r2, %r2
        jnz     LOCAL_LABEL(FakeProlog\suffix\()_0)

        lg      %r2, __PWTB_ArgumentRegisters(%r15)
        .cfi_remember_state
        EPILOG_WITH_TRANSITION_BLOCK_RETURN
        .cfi_restore_state

LOCAL_LABEL(FakeProlog\suffix\()_0):
        lgr     %r1, %r2
        EPILOG_WITH_TRANSITION_BLOCK_TAILCALL
        EPILOG_BRANCH_REG %r1

NESTED_END DelayLoad_Helper\suffix\()_FakeProlog, _TEXT
.endm

DynamicHelper DynamicHelperFrameFlags_Default
DynamicHelper DynamicHelperFrameFlags_ObjectArg, _Obj
DynamicHelper DynamicHelperFrameFlags_ObjectArg | DynamicHelperFrameFlags_ObjectArg2, _ObjObj
#endif


#ifdef PROFILING_SUPPORTED

// ------------------------------------------------------------------
LEAF_ENTRY JIT_ProfilerEnterLeaveTailcallStub, _TEXT
        br      %r14
LEAF_END JIT_ProfilerEnterLeaveTailcallStub, _TEXT

// ------------------------------------------------------------------
#define PROFILE_HELPER_STACK_ALLOC (160 + SIZEOF__PROFILE_PLATFORM_SPECIFIC_DATA)
#define PROFILE_DATA(field) (160 + PROFILE_PLATFORM_SPECIFIC_DATA__##field)

.macro GenerateProfileHelper helper, flags
NESTED_ENTRY \helper\()Naked, _TEXT, NoHandler
        // On entry:
        //   r0 = functionIDOrClientID
        //   r1 = profiledSp
        //
        // On exit:
        //   Values of r2-r6, f0, f2, f4, f6, r11 are preserved.
        //   Values of other volatile registers are not preserved.

        stg     %r11, 88(%r15)
        .cfi_offset 11, -72
        stg     %r14, 112(%r15)
        .cfi_offset 14, -48
        PROLOG_STACK_ALLOC PROFILE_HELPER_STACK_ALLOC

        // Fill in PROFILE_PLATFORM_SPECIFIC_DATA struct
        stg     %r11, PROFILE_DATA(Fp)(%r15)
        stg     %r14, PROFILE_DATA(Pc)(%r15)
        SAVE_ARGUMENT_REGISTERS %r15, PROFILE_DATA(argumentRegisters)
        mvghi   PROFILE_DATA(functionId)(%r15), 0
        SAVE_FLOAT_ARGUMENT_REGISTERS %r15, PROFILE_DATA(floatArgumentRegisters)
        la      %r2, PROFILE_HELPER_STACK_ALLOC(%r15)   // Compute probeSp - initial value of Sp on entry to the helper.
        stg     %r2, PROFILE_DATA(probeSp)(%r15)
        stg     %r1, PROFILE_DATA(profiledSp)(%r15)
        mvghi   PROFILE_DATA(hiddenArg)(%r15), 0
        mvghi   PROFILE_DATA(flags)(%r15), \flags

        lgr     %r2, %r0
        la      %r3, PROFILE_DATA(Fp)(%r15)
        brasl   %r14, EXTERNAL_C_FUNC(\helper)

        RESTORE_ARGUMENT_REGISTERS %r15, PROFILE_DATA(argumentRegisters)
        RESTORE_FLOAT_ARGUMENT_REGISTERS %r15, PROFILE_DATA(floatArgumentRegisters)
        EPILOG_STACK_FREE PROFILE_HELPER_STACK_ALLOC
        lg      %r11, 88(%r15)
        .cfi_restore 11
        lg      %r14, 112(%r15)
        .cfi_restore 14
        EPILOG_RETURN

NESTED_END \helper\()Naked, _TEXT
.endm

GenerateProfileHelper ProfileEnter, PROFILE_ENTER
GenerateProfileHelper ProfileLeave, PROFILE_LEAVE
GenerateProfileHelper ProfileTailcall, PROFILE_TAILCALL

#endif // PROFILING_SUPPORTED


#ifdef FEATURE_TIERED_COMPILATION

// The call counting stub passes the address of the call count cell in r0
NESTED_ENTRY OnCallCountThresholdReachedStub, _TEXT, NoHandler
        PROLOG_WITH_TRANSITION_BLOCK

        la      %r2, __PWTB_TransitionBlock(%r15)  // TransitionBlock *
        lgr     %r3, %r0                            // stub-identifying token
        brasl   %r14, EXTERNAL_C_FUNC(OnCallCountThresholdReached)
        lgr     %r1, %r2

        EPILOG_WITH_TRANSITION_BLOCK_TAILCALL
        EPILOG_BRANCH_REG %r1
NESTED_END OnCallCountThresholdReachedStub, _TEXT

#endif // FEATURE_TIERED_COMPILATION

#ifdef FEATURE_ON_STACK_REPLACEMENT

NESTED_ENTRY JIT_Patchpoint, _TEXT, NoHandler
        PROLOG_WITH_TRANSITION_BLOCK

        la      %r2, __PWTB_TransitionBlock(%r15)  // TransitionBlock *
        brasl   %r14, EXTERNAL_C_FUNC(JIT_PatchpointWorkerWorkerWithPolicy)

        EPILOG_WITH_TRANSITION_BLOCK_RETURN
NESTED_END JIT_Patchpoint, _TEXT

// first arg register holds iloffset, which needs to be moved to the second register, and the first register filled with NULL
LEAF_ENTRY JIT_PatchpointForced, _TEXT
        lgr     %r3, %r2
        lghi    %r2, 0
        jg      C_FUNC(JIT_Patchpoint)
LEAF_END JIT_PatchpointForced, _TEXT

#endif // FEATURE_ON_STACK_REPLACEMENT

// ------------------------------------------------------------------
// size_t GetThreadStaticsVariableOffset()

// Load offset of native thread local variable `t_ThreadStatics` relative to the thread pointer and return it in r2.
#if !defined(TARGET_LINUX_MUSL)
// Uses initial-exec TLS model which is faster but incompatible with musl's dynamic loading.
// On musl, this function is not compiled and the optimization is disabled in threadstatics.cpp.
LEAF_ENTRY GetThreadStaticsVariableOffset, _TEXT
        larl    %r1, t_ThreadStatics@INDNTPOFF
        lg      %r2, 0(%r1)
        EPILOG_RETURN
LEAF_END GetThreadStaticsVariableOffset, _TEXT
#endif // !TARGET_LINUX_MUSL

// r2 - This pointer
// r3 - ReturnBuffer
LEAF_ENTRY ThisPtrRetBufPrecodeWorker, _TEXT
        lgr     %r1, METHODDESC_REGISTER
        lg      %r1, ThisPtrRetBufPrecodeData__Target(%r1)
        // Swap the this pointer and the return buffer to move the return buffer to its location in the
        // ABI of static methods
        lgr     %r0, %r2
        lgr     %r2, %r3
        lgr     %r3, %r0
        EPILOG_BRANCH_REG %r1
LEAF_END ThisPtrRetBufPrecodeWorker, _TEXT

// ------------------------------------------------------------------
// Capture a transition block with register values and call the IL_Throw_Impl
// implementation written in C.
//
// Input state:
//   r2 = Pointer to exception object
// ------------------------------------------------------------------
NESTED_ENTRY IL_Throw, _TEXT, NoHandler
        PUSH_COOP_PINVOKE_FRAME_WITH_FLOATS %r3
        // r2 already contains exception object
        // r3 contains pointer to TransitionBlock
        brasl   %r14, EXTERNAL_C_FUNC(IL_Throw_Impl)
        // Should never return
        EMIT_BREAKPOINT
NESTED_END IL_Throw, _TEXT

// ------------------------------------------------------------------
// Capture a transition block with register values and call the IL_ThrowExact_Impl
// implementation written in C.
//
// Input state:
//   r2 = Pointer to exception object
// ------------------------------------------------------------------
NESTED_ENTRY IL_ThrowExact, _TEXT, NoHandler
        PUSH_COOP_PINVOKE_FRAME_WITH_FLOATS %r3
        // r2 already contains exception object
        // r3 contains pointer to TransitionBlock
        brasl   %r14, EXTERNAL_C_FUNC(IL_ThrowExact_Impl)
        // Should never return
        EMIT_BREAKPOINT
NESTED_END IL_ThrowExact, _TEXT

// ------------------------------------------------------------------
// Capture a transition block with register values and call the IL_Rethrow_Impl
// implementation written in C.
// ------------------------------------------------------------------
NESTED_ENTRY IL_Rethrow, _TEXT, NoHandler
        PUSH_COOP_PINVOKE_FRAME_WITH_FLOATS %r2
        // r2 contains pointer to TransitionBlock
        brasl   %r14, EXTERNAL_C_FUNC(IL_Rethrow_Impl)
        // Should never return
        EMIT_BREAKPOINT
NESTED_END IL_Rethrow, _TEXT
