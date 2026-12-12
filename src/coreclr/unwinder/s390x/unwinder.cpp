// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

//

#include "stdafx.h"
#include "utilcode.h"
#include "crosscomp.h"
#include "cfi.h"

#include "unwinder.h"

// The unwind info of managed code on s390x is an UNWIND_INFO header followed by the CFI_CODEs that describe
// the prolog of the function. The CFA is the stack pointer of the caller plus the 160 byte register save area
// it provides. The CFI_REL_OFFSET codes describe the save location relative to the CFA register.
//
// The epilog restores all registers including the stack pointer with a single lmg before the final br %r14,
// so the only epilog state that needs to be recognized is the final branch.

#define MEMORY_READ_WORD(addr)       (*dac_cast<PTR_WORD>(addr))
#define MEMORY_READ_DWORD(addr)      (*dac_cast<PTR_DWORD>(addr))
#define MEMORY_READ_QWORD(addr)      (*dac_cast<PTR_UINT64>(addr))

#define REGISTER_SAVE_AREA_SIZE 160

// br %r14
#define BR_R14 0x07fe

// DWARF register numbers 16 - 31 of the floating point registers
static const int DwarfFprMap[16] = { 0, 2, 4, 6, 1, 3, 5, 7, 8, 10, 12, 14, 9, 11, 13, 15 };

static PDWORD64 GetRegisterAddress(T_CONTEXT* pContext, int dwarfReg)
{
    if (dwarfReg >= 0 && dwarfReg < 16)
    {
        return &pContext->Gpr[dwarfReg];
    }
    if (dwarfReg >= 16 && dwarfReg < 32)
    {
        return &pContext->Fpr[DwarfFprMap[dwarfReg - 16]];
    }
    return NULL;
}

static void UpdateContextPointers(PT_KNONVOLATILE_CONTEXT_POINTERS pContextPointers, int dwarfReg, PDWORD64 pAddress)
{
    if (pContextPointers == NULL)
        return;

    if (dwarfReg >= 6 && dwarfReg <= 15)
    {
        (&pContextPointers->R6)[dwarfReg - 6] = pAddress;
    }
}

HRESULT OOPStackUnwinderS390X::VirtualUnwind(
    _In_ DWORD64 ImageBase,
    _In_ DWORD64 ControlPc,
    _In_ PT_RUNTIME_FUNCTION FunctionEntry,
    __inout PT_CONTEXT ContextRecord,
    _Out_ PDWORD64 EstablisherFrame,
    __inout_opt PT_KNONVOLATILE_CONTEXT_POINTERS ContextPointers)
{
    DWORD64 functionStart = ImageBase + FunctionEntry->BeginAddress;
    DWORD offset = (DWORD)(ControlPc - functionStart);

    TADDR unwindInfo = (TADDR)(ImageBase + FunctionEntry->UnwindData);
    DWORD countOfCodes = MEMORY_READ_DWORD(unwindInfo);
    TADDR codes = unwindInfo + sizeof(UNWIND_INFO);

    // A function without a prolog, or a function in its final br %r14, has the caller's
    // register state except for the instruction pointer.
    if ((countOfCodes == 0) || (MEMORY_READ_WORD(ControlPc) == BR_R14))
    {
        ContextRecord->PSWAddr = ContextRecord->R14;
        *EstablisherFrame = ContextRecord->R15;
        return S_OK;
    }

    int cfaRegister = 15;
    int cfaOffset = REGISTER_SAVE_AREA_SIZE;

    // Offsets of the saved registers from the CFA, 0 means not saved
    int savedOffsets[32] = {};

    for (DWORD i = 0; i < countOfCodes; i++)
    {
        TADDR code = codes + i * sizeof(CFI_CODE);
        BYTE codeOffset = *dac_cast<PTR_BYTE>(code + offsetof(CFI_CODE, CodeOffset));
        BYTE cfiOpCode = *dac_cast<PTR_BYTE>(code + offsetof(CFI_CODE, CfiOpCode));
        short dwarfReg = (short)*dac_cast<PTR_UINT16>(code + offsetof(CFI_CODE, DwarfReg));
        int cfiOffset = *dac_cast<PTR_INT32>(code + offsetof(CFI_CODE, Offset));

        // The codes take effect after the instruction they describe
        if (codeOffset > offset)
            break;

        switch (cfiOpCode)
        {
        case CFI_ADJUST_CFA_OFFSET:
            cfaOffset += cfiOffset;
            break;
        case CFI_DEF_CFA_REGISTER:
            cfaRegister = dwarfReg;
            break;
        case CFI_REL_OFFSET:
            _ASSERTE(dwarfReg >= 0 && dwarfReg < 32);
            savedOffsets[dwarfReg] = cfiOffset - cfaOffset;
            break;
        case CFI_DEF_CFA:
            cfaRegister = dwarfReg;
            cfaOffset = cfiOffset;
            break;
        default:
            return E_FAIL;
        }
    }

    PDWORD64 pCfaRegister = GetRegisterAddress(ContextRecord, cfaRegister);
    if (pCfaRegister == NULL)
        return E_FAIL;

    DWORD64 cfa = *pCfaRegister + cfaOffset;

    for (int reg = 0; reg < 32; reg++)
    {
        if (savedOffsets[reg] == 0)
            continue;

        TADDR location = (TADDR)(cfa + savedOffsets[reg]);
        *GetRegisterAddress(ContextRecord, reg) = MEMORY_READ_QWORD(location);
        UpdateContextPointers(ContextPointers, reg, (PDWORD64)location);
    }

    ContextRecord->R15 = cfa - REGISTER_SAVE_AREA_SIZE;
    ContextRecord->PSWAddr = ContextRecord->R14;
    *EstablisherFrame = ContextRecord->R15;

    return S_OK;
}

BOOL OOPStackUnwinderS390X::Unwind(T_CONTEXT * pContext)
{
    DWORD64 ImageBase = 0;
    HRESULT hr = GetModuleBase(pContext->PSWAddr, &ImageBase);
    if (hr != S_OK)
        return FALSE;

    DWORD64 startingPc = pContext->PSWAddr;
    DWORD64 startingSp = pContext->R15;

    T_RUNTIME_FUNCTION Rfe;
    if (FAILED(GetFunctionEntry(pContext->PSWAddr, &Rfe, sizeof(Rfe))))
        return FALSE;

    DWORD64 EstablisherFrame;
    hr = VirtualUnwind(ImageBase, pContext->PSWAddr, &Rfe, pContext, &EstablisherFrame, NULL);
    if (FAILED(hr))
        return FALSE;

    // PC == 0 means unwinding is finished.
    // Same if no forward progress is made
    if (pContext->PSWAddr == 0 || (startingPc == pContext->PSWAddr && startingSp == pContext->R15))
        return FALSE;

    return TRUE;
}

BOOL DacUnwindStackFrame(T_CONTEXT *pContext, T_KNONVOLATILE_CONTEXT_POINTERS* pContextPointers)
{
    OOPStackUnwinderS390X unwinder;
    BOOL res = unwinder.Unwind(pContext);

    if (res && pContextPointers)
    {
        for (int i = 0; i < 10; i++)
        {
            *(&pContextPointers->R6 + i) = &pContext->R6 + i;
        }
    }

    return res;
}

#if defined(HOST_UNIX)
PEXCEPTION_ROUTINE
RtlVirtualUnwind(
    IN ULONG HandlerType,
    IN ULONG64 ImageBase,
    IN ULONG64 ControlPc,
    IN PT_RUNTIME_FUNCTION FunctionEntry,
    IN OUT PCONTEXT ContextRecord,
    OUT PVOID *HandlerData,
    OUT PULONG64 EstablisherFrame,
    IN OUT PT_KNONVOLATILE_CONTEXT_POINTERS ContextPointers
    )
{
    *HandlerData = NULL;

    HRESULT hr = OOPStackUnwinderS390X::VirtualUnwind(ImageBase, ControlPc, FunctionEntry, ContextRecord, EstablisherFrame, ContextPointers);
    _ASSERTE(SUCCEEDED(hr));

    return NULL;
}
#endif
