// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "AsmMacros_Shared.h"

// Saves r11 - r14 in the register save area of the caller and allocates a register save area for the callees
.macro ALLOC_FAST_PROLOGUE
        stmg    %r11, %r14, 88(%r15)
        .cfi_offset 11, -72
        .cfi_offset 12, -64
        .cfi_offset 13, -56
        .cfi_offset 14, -48
        PROLOG_STACK_ALLOC 160
.endm

.macro ALLOC_FAST_EPILOGUE
        EPILOG_STACK_FREE 160
        lmg     %r11, %r14, 88(%r15)
        .cfi_restore 11
        .cfi_restore 12
        .cfi_restore 13
        .cfi_restore 14
.endm

// Allocate non-array, non-finalizable object. If the allocation doesn't fit into the current thread's
// allocation context then automatically fallback to the slow allocation path.
//  r2 == MethodTable
    LEAF_ENTRY RhpNewFast, _TEXT
        ALLOC_FAST_PROLOGUE

        // Save MethodTable pointer
        lgr     %r12, %r2

        // r2 = ee_alloc_context pointer; trashes volatile registers
        INLINE_GET_ALLOC_CONTEXT_BASE

        llgf    %r11, OFFSETOF__MethodTable__m_uBaseSize(%r12)

        //
        // r12: MethodTable pointer
        // r2:  ee_alloc_context pointer
        // r11: base size
        //

        // Load potential new object address into r1.
        lg      %r1, (OFFSETOF__ee_alloc_context + OFFSETOF__ee_alloc_context__alloc_ptr)(%r2)

        // Load and calculate the maximum size of object we can fit.
        lg      %r3, (OFFSETOF__ee_alloc_context + OFFSETOF__ee_alloc_context__combined_limit)(%r2)
        sgr     %r3, %r1

        // Determine whether the end of the object is too big for the current allocation context. If so,
        // we abandon the attempt to allocate the object directly and fall back to the slow helper.
        clgr    %r3, %r11
        jl      LOCAL_LABEL(RhpNewFast_RarePath)

        // Calculate the new alloc pointer to account for the allocation.
        algr    %r11, %r1

        // Set the new object's MethodTable pointer.
        stg     %r12, OFFSETOF__Object__m_pEEType(%r1)

        // Update the alloc pointer to the newly calculated one.
        stg     %r11, (OFFSETOF__ee_alloc_context + OFFSETOF__ee_alloc_context__alloc_ptr)(%r2)

        lgr     %r2, %r1

        .cfi_remember_state
        ALLOC_FAST_EPILOGUE
        br      %r14
        .cfi_restore_state

LOCAL_LABEL(RhpNewFast_RarePath):
        lghi    %r3, 0
        lgr     %r2, %r12

        ALLOC_FAST_EPILOGUE
        jg      C_FUNC(RhpNewObject)
    LEAF_END RhpNewFast, _TEXT

// Allocate non-array object with finalizer.
//  r2 == MethodTable
    LEAF_ENTRY RhpNewFinalizable, _TEXT
        lghi    %r3, GC_ALLOC_FINALIZE
        jg      C_FUNC(RhpNewObject)
    LEAF_END RhpNewFinalizable, _TEXT

// Allocate non-array object.
//  r2 == MethodTable
//  r3 == alloc flags
    NESTED_ENTRY RhpNewObject, _TEXT, NoHandler

        PUSH_COOP_PINVOKE_FRAME %r5

        // r5: transition frame

        // Preserve the MethodTable in r12
        lgr     %r12, %r2

        lghi    %r4, 0 // numElements

        // Call the rest of the allocation helper.
        // void* RhpGcAlloc(MethodTable *pEEType, uint32_t uFlags, intptr_t numElements, void * pTransitionFrame)
        brasl   %r14, EXTERNAL_C_FUNC(RhpGcAlloc)

        ltgr    %r2, %r2
        jz      LOCAL_LABEL(NewOutOfMemory)

        .cfi_remember_state
        POP_COOP_PINVOKE_FRAME
        EPILOG_RETURN

        .cfi_restore_state

LOCAL_LABEL(NewOutOfMemory):
        // This is the OOM failure path. We are going to tail-call to a managed helper that will throw
        // an out of memory exception that the caller of this allocator understands.

        lgr     %r2, %r12               // MethodTable pointer
        lghi    %r3, 0                  // Indicate that we should throw OOM.

        POP_COOP_PINVOKE_FRAME
        jg      EXTERNAL_C_FUNC(RhExceptionHandling_FailedAllocation)

    NESTED_END RhpNewObject, _TEXT

// Shared code for RhNewString, RhpNewArrayFast and RhpNewPtrArrayFast
//  r2 == MethodTable
//  r3 == character/element count
//  r1 == string/array size
    .macro NEW_ARRAY_FAST

        ALLOC_FAST_PROLOGUE

        // Save size, MethodTable pointer and element count
        lgr     %r11, %r1
        lgr     %r12, %r2
        lgr     %r13, %r3

        // r2 = ee_alloc_context pointer; trashes volatile registers
        INLINE_GET_ALLOC_CONTEXT_BASE

        // r11 == string/array size
        // r12 == MethodTable
        // r13 == element count

        // Load potential new object address into r1.
        lg      %r1, (OFFSETOF__ee_alloc_context + OFFSETOF__ee_alloc_context__alloc_ptr)(%r2)

        // Load and calculate the maximum size of object we can fit.
        lg      %r3, (OFFSETOF__ee_alloc_context + OFFSETOF__ee_alloc_context__combined_limit)(%r2)
        sgr     %r3, %r1

        // Determine whether the end of the object is too big for the current allocation context. If so,
        // we abandon the attempt to allocate the object directly and fall back to the slow helper.
        clgr    %r3, %r11
        jl      1f

        // Calculate the new alloc pointer to account for the allocation.
        algr    %r11, %r1

        // Set the new object's MethodTable pointer and the 32-bit length.
        stg     %r12, OFFSETOF__Object__m_pEEType(%r1)
        st      %r13, OFFSETOF__Array__m_Length(%r1)

        // Update the alloc pointer to the newly calculated one.
        stg     %r11, (OFFSETOF__ee_alloc_context + OFFSETOF__ee_alloc_context__alloc_ptr)(%r2)

        // Return the object allocated in r2.
        lgr     %r2, %r1

        .cfi_remember_state
        ALLOC_FAST_EPILOGUE
        br      %r14
        .cfi_restore_state

1:
        lgr     %r2, %r12
        lgr     %r3, %r13

        ALLOC_FAST_EPILOGUE
        jg      C_FUNC(RhpNewVariableSizeObject)

    .endm

// Allocate a string.
//  r2 == MethodTable
//  r3 == element/character count
    LEAF_ENTRY RhNewString, _TEXT

        // Make sure computing the overall allocation size won't overflow
        clgfi   %r3, MAX_STRING_LENGTH
        jh      LOCAL_LABEL(StringSizeOverflow)

        // Compute overall allocation size (align(base size + (element size * elements), 8)).
        sllg    %r1, %r3, 1                         // r1 = r3 * STRING_COMPONENT_SIZE, where STRING_COMPONENT_SIZE == 2
        aghi    %r1, STRING_BASE_SIZE + 7           // r1 = r1 + STRING_BASE_SIZE + 7
        nill    %r1, 0xfff8                         // Clear the bits[2:0] of r1 (align to 8 bytes)

        NEW_ARRAY_FAST

LOCAL_LABEL(StringSizeOverflow):
        // We get here if the length of the final string object cannot be represented as an unsigned
        // 32-bit value. We are going to tail-call to a managed helper that will throw
        // an OOM exception that the caller of this allocator understands.

        lghi    %r3, 1                  // Indicate that we should throw OverflowException
        jg      EXTERNAL_C_FUNC(RhExceptionHandling_FailedAllocation)

    LEAF_END RhNewString, _TEXT

// Allocate one-dimensional, zero-based array (SZARRAY).
//  r2 == MethodTable
//  r3 == element count
    LEAF_ENTRY RhpNewArrayFast, _TEXT

        // We want to limit the element count to the non-negative 32-bit int range.
        // If the element count is <= 0x7FFFFFFF, no overflow is possible because the component
        // size is <= 0xffff (it is an unsigned 16-bit value), and the base size for the worst
        // case (32-dimensional MdArray) is less than 0xffff, and thus the product fits in 64 bits.
        clgfi   %r3, 0x7fffffff
        jh      LOCAL_LABEL(ArraySizeOverflow)

        llgh    %r1, OFFSETOF__MethodTable__m_usComponentSize(%r2) // Load component size
        msgr    %r1, %r3                                            // r1 = r3 * component size
        aghi    %r1, SZARRAY_BASE_SIZE + 7                          // r1 = r1 + SZARRAY_BASE_SIZE + 7
        nill    %r1, 0xfff8                                         // Clear the bits[2:0] of r1 (align to 8 bytes)

        NEW_ARRAY_FAST

LOCAL_LABEL(ArraySizeOverflow):
        // We get here if the size of the final array object cannot be represented as an unsigned
        // 32-bit value. We are going to tail-call to a managed helper that will throw
        // an overflow exception that the caller of this allocator understands.

        lghi    %r3, 1 // Indicate that we should throw OverflowException
        jg      EXTERNAL_C_FUNC(RhExceptionHandling_FailedAllocation)

    LEAF_END RhpNewArrayFast, _TEXT

// Allocate one dimensional, zero based array (SZARRAY) of pointer sized elements.
//  r2 == MethodTable
//  r3 == element count
    LEAF_ENTRY RhpNewPtrArrayFast, _TEXT

        // Delegate overflow handling to the generic helper conservatively
        clgfi   %r3, (0x40000000 / 8) // sizeof(void*)
        jgnl    C_FUNC(RhpNewArrayFast)

        // In this case we know the element size is sizeof(void *), or 8 for s390x.
        // This helps us in two ways - we can shift instead of multiplying, and
        // there's no need to align the size either
        sllg    %r1, %r3, 3
        aghi    %r1, SZARRAY_BASE_SIZE

        // No need for rounding in this case - element size is 8, and m_BaseSize is guaranteed
        // to be a multiple of 8.

        NEW_ARRAY_FAST

    LEAF_END RhpNewPtrArrayFast, _TEXT

// Allocate variable sized object (eg. array, string) using the slow path that calls a runtime helper.
//  r2 == MethodTable
//  r3 == element count
    NESTED_ENTRY RhpNewVariableSizeObject, _TEXT, NoHandler

        PUSH_COOP_PINVOKE_FRAME %r5

        // Preserve data we will need later into the callee saved registers
        lgr     %r12, %r2               // Preserve MethodTable

        lgr     %r4, %r3                // numElements
        lghi    %r3, 0                  // uFlags

        // void* RhpGcAlloc(MethodTable *pEEType, uint32_t uFlags, intptr_t numElements, void * pTransitionFrame)
        brasl   %r14, EXTERNAL_C_FUNC(RhpGcAlloc)

        ltgr    %r2, %r2
        jz      LOCAL_LABEL(RhpNewVariableSizeObject_OutOfMemory)

        .cfi_remember_state
        POP_COOP_PINVOKE_FRAME
        EPILOG_RETURN

        .cfi_restore_state

LOCAL_LABEL(RhpNewVariableSizeObject_OutOfMemory):
        // This is the OOM failure path. We are going to tail-call to a managed helper that will throw
        // an out of memory exception that the caller of this allocator understands.

        lgr     %r2, %r12               // MethodTable Pointer
        lghi    %r3, 0                  // Indicate that we should throw OOM.

        POP_COOP_PINVOKE_FRAME
        jg      EXTERNAL_C_FUNC(RhExceptionHandling_FailedAllocation)

    NESTED_END RhpNewVariableSizeObject, _TEXT
