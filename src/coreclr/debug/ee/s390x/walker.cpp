// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

//*****************************************************************************
//
// S390X instruction decoding/stepping logic
//
//*****************************************************************************

#include "stdafx.h"
#include "walker.h"
#include "frames.h"
#include "openum.h"

#ifdef TARGET_S390X

uint64_t NativeWalker::GetReg(uint64_t reg)
{
    _ASSERTE(reg <= 15);

    return m_registers->pCurrentContext->Gpr[reg];
}

void NativeWalker::Decode()
{
    // Reset so that we do not provide bogus info
    m_nextIP = NULL;
    m_skipIP = NULL;
    m_type = WALK_UNKNOWN;

    if (m_registers == NULL)
    {
       // Walker does not use WALK_NEXT
       // Without registers decoding will work only for handful of instructions
       return;
    }

    // Fetch the first halfword of the current instruction. If the current instruction is a break instruction,
    // we'll need to check the patch table to get the correct instruction.
    PRD_TYPE opcode = CORDbgGetInstruction(m_ip);
    PRD_TYPE unpatchedOpcode;
    if (DebuggerController::CheckGetPatchedOpcode(m_ip, &unpatchedOpcode))
    {
        opcode = unpatchedOpcode;
    }

    LOG((LF_CORDB, LL_INFO100000, "S390XWalker::Decode instruction at %p, opcode: %x\n", m_ip, opcode));

    if ((opcode & 0xff00) == 0x0d00) // basr r1,r2
    {
        uint64_t R1 = (opcode >> 4) & 0xf;
        uint64_t R2 = opcode & 0xf;
        if ((R1 == 14) && (R2 != 0))
        {
            m_nextIP = (BYTE*)GetReg(R2);
            m_skipIP = m_ip + 2;
            m_type = WALK_CALL;
        }
    }
    else if (opcode == 0x07fe) // br %r14
    {
        m_type = WALK_RETURN;
    }
    else if ((opcode & 0xfff0) == 0x07f0) // br r2
    {
        uint64_t R2 = opcode & 0xf;
        if (R2 != 0)
        {
            m_nextIP = (BYTE*)GetReg(R2);
            m_skipIP = m_nextIP;
            m_type = WALK_BRANCH;
        }
    }
    else if ((opcode & 0xff0f) == 0xc005) // brasl r1,ri2
    {
        INT32 halfwords = (INT32)((*(PTR_UINT16)(m_ip + 2) << 16) | *(PTR_UINT16)(m_ip + 4));
        m_nextIP = m_ip + 2 * (INT64)halfwords;
        m_skipIP = m_ip + 6;
        m_type = WALK_CALL;
    }
    else if (opcode == 0xc0f4) // jg ri2
    {
        INT32 halfwords = (INT32)((*(PTR_UINT16)(m_ip + 2) << 16) | *(PTR_UINT16)(m_ip + 4));
        m_nextIP = m_ip + 2 * (INT64)halfwords;
        m_skipIP = m_nextIP;
        m_type = WALK_BRANCH;
    }
    // TODO-S390X: Conditional branches depend on the condition code, which is not part of the CONTEXT
}

#endif
