// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.
//*****************************************************************************
// File: primitives.cpp
//

//
// Platform-specific debugger primitives
//
//*****************************************************************************

#include "primitives.h"

// CopyThreadContext() does an intelligent copy from pSrc to pDst,
// respecting the ContextFlags of both contexts.
//
void CORDbgCopyThreadContext(BYTE* pDstBuffer, ULONG32 cbDst, const BYTE* pSrcBuffer, ULONG32 cbSrc)
{
    _ASSERTE(cbDst >= sizeof(DT_CONTEXT));
    _ASSERTE(cbSrc >= sizeof(DT_CONTEXT));

    DT_CONTEXT* pDst = reinterpret_cast<DT_CONTEXT*>(pDstBuffer);
    const DT_CONTEXT* pSrc = reinterpret_cast<const DT_CONTEXT*>(pSrcBuffer);

    DWORD dstFlags = pDst->ContextFlags;
    DWORD srcFlags = pSrc->ContextFlags;
    LOG((LF_CORDB, LL_INFO1000000,
         "CP::CTC: pDst=%p dstFlags=0x%x, pSrc=%p srcFlags=0x%x\n",
         (void*)pDst, dstFlags, (void*)pSrc, srcFlags));

    // CONTEXT_CONTROL is the PSW and r15, CONTEXT_INTEGER is r0 - r14
    if ((dstFlags & srcFlags & CONTEXT_CONTROL) == CONTEXT_CONTROL)
    {
        pDst->PSWMask = pSrc->PSWMask;
        pDst->PSWAddr = pSrc->PSWAddr;
        pDst->R15 = pSrc->R15;
    }

    if ((dstFlags & srcFlags & CONTEXT_INTEGER) == CONTEXT_INTEGER)
    {
        CopyContextChunk(&pDst->R0, &pSrc->R0, &pDst->R15,
                         CONTEXT_INTEGER);
    }

    if ((dstFlags & srcFlags & CONTEXT_FLOATING_POINT) == CONTEXT_FLOATING_POINT)
    {
        CopyContextChunk(&pDst->Fpr[0], &pSrc->Fpr[0], &pDst->Fpr[16],
                         CONTEXT_FLOATING_POINT);
    }
}
