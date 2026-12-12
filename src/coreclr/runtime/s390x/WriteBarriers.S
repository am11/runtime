// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "AsmMacros_Shared.h"

// Macro used to copy contents of newly updated GC heap locations to a shadow copy of the heap. This is used
// during garbage collections to verify that object references were never written to the heap without using a
// write barrier. Note that we are potentially racing to update the shadow heap while other threads are writing
// new references to the real heap. Since this cannot be solved perfectly without critical sections around the
// entire update process, we instead update the shadow location and then re-check the real location (as two
// ordered operations) and if there is a disparity we will re-write the shadow location with a special value
// (INVALIDGCVALUE) which disables the check for that location. Since the shadow heap is only validated at GC
// time and these write barrier operations are atomic wrt to GCs this is sufficient to guarantee that the
// shadow heap contains only valid copies of real heap values or INVALIDGCVALUE.
#ifdef WRITE_BARRIER_CHECK

    .global     g_GCShadow
    .global     g_GCShadowEnd

        // On entry:
        //  r2: location to be updated
        //  r3: objectref to be stored
        //
        // On exit:
        //  r1: trashed
        //  other registers are preserved, r11 and r12 are spilled to the register save area of the caller
        //
        .macro UPDATE_GC_SHADOW

        stmg    %r11, %r12, 88(%r15)

        // If g_GCShadow is 0, don't perform the check.
        PREPARE_EXTERNAL_VAR g_GCShadow, %r1
        ltg     %r12, 0(%r1)
        jz      1f

        // Transform the destination into the equivalent address in the shadow heap.
        PREPARE_EXTERNAL_VAR g_lowest_address, %r1
        lgr     %r11, %r2
        sg      %r11, 0(%r1)
        jm      1f
        algr    %r11, %r12

        PREPARE_EXTERNAL_VAR g_GCShadowEnd, %r1
        clg     %r11, 0(%r1)
        jhe     1f

        // Update the shadow heap.
        stg     %r3, 0(%r11)

        // The following read must be strongly ordered with respect to the write we have just performed in order to
        // prevent race conditions.
        bcr     14, %r0

        // Now check that the real heap location still contains the value we just wrote into the shadow heap.
        cg      %r3, 0(%r2)
        je      1f

        // Someone went and updated the real heap. We need to invalidate INVALIDGCVALUE the shadow location since we cannot
        // guarantee whose shadow update won.
        llilf   %r1, INVALIDGCVALUE
        stg     %r1, 0(%r11)

1:
        lmg     %r11, %r12, 88(%r15)
    .endm

#else // WRITE_BARRIER_CHECK

    .macro UPDATE_GC_SHADOW
    .endm

#endif // WRITE_BARRIER_CHECK

        // On entry:
        //   r2: location to be updated
        //   r3: objectref to be stored
        //
        // On exit:
        //   r0, r1: trashed
        //
        .macro INSERT_UNCHECKED_WRITE_BARRIER_CORE

        // Update the shadow copy of the heap with the same value just written to the same heap.
        // (A no-op unless we are in a debug build and write barrier checking has been enabled).
        UPDATE_GC_SHADOW

#ifdef FEATURE_USE_SOFTWARE_WRITE_WATCH_FOR_GC_HEAP
        // Update the write watch table if necessary
        PREPARE_EXTERNAL_VAR g_write_watch_table, %r1
        ltg     %r0, 0(%r1)
        jz      2f
        srlg    %r1, %r2, 12    // SoftwareWriteWatch::AddressToTableByteIndexShift
        algr    %r1, %r0
        cli     0(%r1), 0
        jne     2f
        mvi     0(%r1), 0xFF
2:
#endif

        // We can skip the card table write if the reference is to
        // an object not on the ephemeral segment.
        PREPARE_EXTERNAL_VAR g_ephemeral_low, %r1
        clg     %r3, 0(%r1)
        jl      0f
        PREPARE_EXTERNAL_VAR g_ephemeral_high, %r1
        clg     %r3, 0(%r1)
        jhe     0f

        // Set this object's card, if it has not already been set.
        PREPARE_EXTERNAL_VAR g_card_table, %r1
        srlg    %r0, %r2, 11
        xilf    %r0, 3          // The GC accesses the card table as 32-bit words
        alg     %r0, 0(%r1)
        lgr     %r1, %r0

        // Check that this card has not already been written. Avoiding useless writes
        // is a big win on multi-proc systems since it avoids cache thrashing.
        cli     0(%r1), 0xFF
        je      0f
        mvi     0(%r1), 0xFF

#ifdef FEATURE_MANUALLY_MANAGED_CARD_BUNDLES
        // Check if we need to update the card bundle table
        PREPARE_EXTERNAL_VAR g_card_bundle_table, %r1
        srlg    %r0, %r2, 21
        xilf    %r0, 3          // The GC accesses the card bundle table as 32-bit words
        alg     %r0, 0(%r1)
        lgr     %r1, %r0
        cli     0(%r1), 0xFF
        je      0f
        mvi     0(%r1), 0xFF
#endif

0:
        // Exit label
    .endm

        // On entry:
        //   r2: location to be updated
        //   r3: objectref to be stored
        //
        // On exit:
        //   r0, r1: trashed
        //
        .macro INSERT_CHECKED_WRITE_BARRIER_CORE

        // The "check" of this checked write barrier - is the destination within the heap?
        // If no, early out.
        PREPARE_EXTERNAL_VAR g_lowest_address, %r1
        clg     %r2, 0(%r1)
        jl      3f
        PREPARE_EXTERNAL_VAR g_highest_address, %r1
        clg     %r2, 0(%r1)
        jhe     3f

        INSERT_UNCHECKED_WRITE_BARRIER_CORE

3:
        // Exit label
    .endm

// RhpCheckedAssignRef(Object** dst, Object* src)
//
// Write barrier for writes to objects that may reside
// on the managed heap.
//
// On entry:
//   r2 : the destination address (LHS of the assignment).
//         May not be a heap location (hence the checked).
//   r3 : the object reference (RHS of the assignment).
//
// On exit:
//   r0, r1 : trashed
//   r2     : preserved (the destination address is not modified)
LEAF_ENTRY RhpCheckedAssignRef, _TEXT

        // Check if the destination is within the heap bounds
        PREPARE_EXTERNAL_VAR g_lowest_address, %r1
        clg     %r2, 0(%r1)
        jl      LOCAL_LABEL(NotInHeap)
        PREPARE_EXTERNAL_VAR g_highest_address, %r1
        clg     %r2, 0(%r1)
        jhe     LOCAL_LABEL(NotInHeap)

        jg      C_FUNC(RhpAssignRef)

LOCAL_LABEL(NotInHeap):
        ALTERNATE_ENTRY RhpCheckedAssignRefAVLocation
        stg     %r3, 0(%r2)

        br      %r14

LEAF_END RhpCheckedAssignRef, _TEXT

// RhpAssignRef(Object** dst, Object* src)
//
// Write barrier for writes to objects that are known to
// reside on the managed heap.
//
// On entry:
//  r2 : the destination address (LHS of the assignment).
//  r3 : the object reference (RHS of the assignment).
//
// On exit:
//  r0, r1 : trashed
//  r2 : preserved (the destination address is not modified)
LEAF_ENTRY RhpAssignRef, _TEXT
    ALTERNATE_ENTRY RhpAssignRefAVLocation
        stg     %r3, 0(%r2)

        INSERT_UNCHECKED_WRITE_BARRIER_CORE

        br      %r14

LEAF_END RhpAssignRef, _TEXT


// Interlocked operation helpers where the location is an objectref, thus requiring a GC write barrier upon
// successful updates.

// WARNING: Code in EHHelpers.cpp makes assumptions about write barrier code, in particular:
// - Function "InWriteBarrierHelper" assumes an AV due to passed in null pointer will happen within at RhpCheckedLockCmpXchgAVLocation
// - Function "UnwindSimpleHelperToCaller" assumes no registers were pushed and r14 contains the return address

// RhpCheckedLockCmpXchg(Object** dest, Object* value, Object* comparand)
//
// Interlocked compare exchange on objectref.
//
// On entry:
//  r2: pointer to objectref
//  r3: exchange value
//  r4: comparand
//
// On exit:
//  r2: original value of objectref
//  r0, r1, r5: trashed
//
LEAF_ENTRY RhpCheckedLockCmpXchg, _TEXT

        lgr     %r5, %r4
    ALTERNATE_ENTRY RhpCheckedLockCmpXchgAVLocation
        csg     %r5, %r3, 0(%r2)
        jne     LOCAL_LABEL(CmpXchgNoUpdate)

        // We have successfully updated the value of the objectref so now we need a GC write barrier.
        // The following barrier code takes the destination in r2 and the value in r3 so the arguments are
        // already correctly set up.
        INSERT_CHECKED_WRITE_BARRIER_CORE

LOCAL_LABEL(CmpXchgNoUpdate):
        // r5 contains the original value.
        lgr     %r2, %r5

        br      %r14

LEAF_END RhpCheckedLockCmpXchg, _TEXT

// RhpCheckedXchg(Object** destination, Object* value)
//
// Interlocked exchange on objectref.
//
// On entry:
//  r2: pointer to objectref
//  r3: exchange value
//
// On exit:
//  r2: original value of objectref
//  r0, r1, r5: trashed
//
LEAF_ENTRY RhpCheckedXchg, _TEXT

    ALTERNATE_ENTRY RhpCheckedXchgAVLocation
        lg      %r5, 0(%r2)
LOCAL_LABEL(XchgRetry):
        csg     %r5, %r3, 0(%r2)
        jne     LOCAL_LABEL(XchgRetry)

        // We have successfully updated the value of the objectref so now we need a GC write barrier.
        // The following barrier code takes the destination in r2 and the value in r3 so the arguments are
        // already correctly set up.
        INSERT_CHECKED_WRITE_BARRIER_CORE

        // r5 contains the original value.
        lgr     %r2, %r5

        br      %r14

LEAF_END RhpCheckedXchg, _TEXT
