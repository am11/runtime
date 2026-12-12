// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "unixasmmacros.inc"
#include "asmconstants.h"

// The data of each stub is GetStubCodePageSize() (16KB) after its code.
#define STUB_DATA_OFFSET 0x4000

LEAF_ENTRY StubPrecodeCode
        larl    %r1, . + STUB_DATA_OFFSET
        lg      %r0, StubPrecodeData__SecretParam(%r1)
        lg      %r1, StubPrecodeData__Target(%r1)
        br      %r1
LEAF_END_MARKED StubPrecodeCode

LEAF_ENTRY FixupPrecodeCode
        larl    %r1, . + STUB_DATA_OFFSET
        lg      %r1, FixupPrecodeData__Target(%r1)
        br      %r1

        // FixupPrecode::FixupCodeOffset
        larl    %r1, . + STUB_DATA_OFFSET - 14
        lg      %r0, FixupPrecodeData__MethodDesc(%r1)
        lg      %r1, FixupPrecodeData__PrecodeFixupThunk(%r1)
        br      %r1
LEAF_END_MARKED FixupPrecodeCode

#ifdef FEATURE_TIERED_COMPILATION
LEAF_ENTRY CallCountingStubCode
        larl    %r1, . + STUB_DATA_OFFSET
        lg      %r1, CallCountingStubData__RemainingCallCountCell(%r1)
        lh      %r0, 0(%r1)
        ahi     %r0, -1
        sth     %r0, 0(%r1)
        // The address of the call count cell identifies the stub for OnCallCountThresholdReachedStub
        lgr     %r0, %r1
        larl    %r1, . + STUB_DATA_OFFSET - 28
        je      LOCAL_LABEL(CountReachedZero)
        lg      %r1, CallCountingStubData__TargetForMethod(%r1)
        br      %r1
LOCAL_LABEL(CountReachedZero):
        lg      %r1, CallCountingStubData__TargetForThresholdReached(%r1)
        br      %r1
LEAF_END_MARKED CallCountingStubCode
#endif // FEATURE_TIERED_COMPILATION
