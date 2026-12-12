// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

//

#ifndef __unwinder_s390x__
#define __unwinder_s390x__

#include "baseunwinder.h"

//---------------------------------------------------------------------------------------
//
// See the comment for the base class code:OOPStackUnwinder.
//

class OOPStackUnwinderS390X : public OOPStackUnwinder
{
public:
    // Unwind the given CONTEXT to the caller CONTEXT.  The CONTEXT will be overwritten.
    BOOL Unwind(T_CONTEXT * pContext);

    static HRESULT VirtualUnwind(_In_ DWORD64 ImageBase,
                                 _In_ DWORD64 ControlPc,
                                 _In_ PT_RUNTIME_FUNCTION FunctionEntry,
                                 __inout PT_CONTEXT ContextRecord,
                                 _Out_ PDWORD64 EstablisherFrame,
                                 __inout_opt PT_KNONVOLATILE_CONTEXT_POINTERS ContextPointers);
};

#endif // __unwinder_s390x__
