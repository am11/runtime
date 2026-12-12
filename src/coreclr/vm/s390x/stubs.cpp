// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.
//
// File: stubs.cpp
//
// This file contains stub functions for unimplemented features need to
// run on the S390X platform.

#include "common.h"
#include "dllimportcallback.h"
#include "comdelegate.h"
#include "asmconstants.h"
#include "virtualcallstub.h"
#include "jitinterface.h"
#include "ecall.h"

#include "perfmap.h"

using namespace S390xStubEmitter;

#ifndef DACCESS_COMPILE
//-----------------------------------------------------------------------
// InstructionFormat for calls and jumps through r1
//-----------------------------------------------------------------------
class BranchInstructionFormat : public InstructionFormat
{
    // Encoding of the VariationCode:
    // bit(0) indicates whether this is a direct or an indirect jump.
    // bit(1) indicates whether this is a branch with link -a.k.a call-

    public:
        enum VariationCodes
        {
            BIF_VAR_INDIRECT           = 0x00000001,
            BIF_VAR_CALL               = 0x00000002,

            BIF_VAR_JUMP               = 0x00000000,
            BIF_VAR_INDIRECT_CALL      = 0x00000003
        };
    private:
        BOOL IsIndirect(UINT variationCode)
        {
            return (variationCode & BIF_VAR_INDIRECT) != 0;
        }
        BOOL IsCall(UINT variationCode)
        {
            return (variationCode & BIF_VAR_CALL) != 0;
        }


    public:
        BranchInstructionFormat() : InstructionFormat(InstructionFormat::k64)
        {
            LIMITED_METHOD_CONTRACT;
        }

        virtual UINT GetSizeOfInstruction(UINT refSize, UINT variationCode)
        {
            LIMITED_METHOD_CONTRACT;
            _ASSERTE(refSize == InstructionFormat::k64);

            // lgrl %r1,data; [lg %r1,0(%r1);] br/basr
            if (IsIndirect(variationCode))
                return 14;
            else
                return 8;
        }

        virtual UINT GetSizeOfData(UINT refSize, UINT variationCode)
        {
            WRAPPER_NO_CONTRACT;
            return 8;
        }


        virtual UINT GetHotSpotOffset(UINT refsize, UINT variationCode)
        {
            WRAPPER_NO_CONTRACT;
            return 0;
        }

        virtual BOOL CanReach(UINT refSize, UINT variationCode, BOOL fExternal, INT_PTR offset)
        {
            if (fExternal)
            {
                // Note that the parameter 'offset' is not an offset but the target address itself (when fExternal is true)
                return refSize == InstructionFormat::k64;
            }
            else
            {
                return (offset >= -0x80000000L && offset <= 0x7fffffff) || (refSize == InstructionFormat::k64);
            }
        }

        virtual VOID EmitInstruction(UINT refSize, int64_t fixedUpReference, BYTE *pOutBufferRX, BYTE *pOutBufferRW, UINT variationCode, BYTE *pDataBuffer)
        {
            LIMITED_METHOD_CONTRACT;

            // lgrl requires a doubleword aligned operand
            _ASSERTE(((UINT_PTR)pDataBuffer & 7) == 0);

            int64_t dataOffset = pDataBuffer - pOutBufferRW;

            if ((dataOffset < -(0x80000000L)) || (dataOffset > 0x7fffffff))
                COMPlusThrow(kNotSupportedException);

            BYTE* p = pOutBufferRW;
            p = EmitRIL(p, 0xc4, 0x8, 1, (INT32)(dataOffset / 2));     // lgrl  %r1,data
            if (IsIndirect(variationCode))
            {
                p = EmitLG(p, 1, 1, 0);                                 // lg    %r1,0(%r1)
            }
            if (IsCall(variationCode))
            {
                p = Emit(p, { 0x0d, 0xe1 });                            // basr  %r14,%r1
            }
            else
            {
                p = EmitBR(p, 1);                                       // br    %r1
            }

            if (IsIndirect(variationCode))
            {
                *((int64_t*)pDataBuffer) = fixedUpReference + (int64_t)pOutBufferRX;
            }
            else
            {
                if (!ClrSafeInt<int64_t>::addition(fixedUpReference, (int64_t)pOutBufferRX, fixedUpReference))
                    COMPlusThrowArithmetic();
                *((int64_t*)pDataBuffer) = fixedUpReference;
            }
        }
};

static BYTE gBranchIF[sizeof(BranchInstructionFormat)];

#endif

void ClearRegDisplayArgumentAndScratchRegisters(REGDISPLAY * pRD)
{
    pRD->volatileCurrContextPointers.R0 = NULL;
    pRD->volatileCurrContextPointers.R1 = NULL;
    pRD->volatileCurrContextPointers.R2 = NULL;
    pRD->volatileCurrContextPointers.R3 = NULL;
    pRD->volatileCurrContextPointers.R4 = NULL;
    pRD->volatileCurrContextPointers.R5 = NULL;
}

void UpdateRegDisplayFromCalleeSavedRegisters(REGDISPLAY * pRD, CalleeSavedRegisters * pCalleeSaved)
{
    LIMITED_METHOD_CONTRACT;
    pRD->pCurrentContext->R6 = pCalleeSaved->r6;
    pRD->pCurrentContext->R7 = pCalleeSaved->r7;
    pRD->pCurrentContext->R8 = pCalleeSaved->r8;
    pRD->pCurrentContext->R9 = pCalleeSaved->r9;
    pRD->pCurrentContext->R10 = pCalleeSaved->r10;
    pRD->pCurrentContext->R11 = pCalleeSaved->r11;
    pRD->pCurrentContext->R12 = pCalleeSaved->r12;
    pRD->pCurrentContext->R13 = pCalleeSaved->r13;
    pRD->pCurrentContext->R14 = pCalleeSaved->r14;

    T_KNONVOLATILE_CONTEXT_POINTERS * pContextPointers = pRD->pCurrentContextPointers;
    pContextPointers->R6 = (PDWORD64)&pCalleeSaved->r6;
    pContextPointers->R7 = (PDWORD64)&pCalleeSaved->r7;
    pContextPointers->R8 = (PDWORD64)&pCalleeSaved->r8;
    pContextPointers->R9 = (PDWORD64)&pCalleeSaved->r9;
    pContextPointers->R10 = (PDWORD64)&pCalleeSaved->r10;
    pContextPointers->R11 = (PDWORD64)&pCalleeSaved->r11;
    pContextPointers->R12 = (PDWORD64)&pCalleeSaved->r12;
    pContextPointers->R13 = (PDWORD64)&pCalleeSaved->r13;
    pContextPointers->R14 = (PDWORD64)&pCalleeSaved->r14;
}

void TransitionFrame::UpdateRegDisplay_Impl(const PREGDISPLAY pRD, bool updateFloats)
{
#ifndef DACCESS_COMPILE
    if (updateFloats)
    {
        UpdateFloatingPointRegisters(pRD, GetSP());
    }
#endif // DACCESS_COMPILE

    pRD->IsCallerContextValid = FALSE;

    // copy the callee saved regs
    CalleeSavedRegisters *pCalleeSaved = GetCalleeSavedRegisters();
    UpdateRegDisplayFromCalleeSavedRegisters(pRD, pCalleeSaved);

    ClearRegDisplayArgumentAndScratchRegisters(pRD);

    // copy the control registers
    pRD->pCurrentContext->PSWAddr = GetReturnAddress();
    pRD->pCurrentContext->R15 = this->GetSP();

    // Finally, syncup the regdisplay with the context
    SyncRegDisplayToCurrentContext(pRD);

    LOG((LF_GCROOTS, LL_INFO100000, "STACKWALK    TransitionFrame::UpdateRegDisplay_Impl(pc:%p, sp:%p)\n",
         reinterpret_cast<void*>(pRD->ControlPC), reinterpret_cast<void*>(pRD->SP)));
}

void FaultingExceptionFrame::UpdateRegDisplay_Impl(const PREGDISPLAY pRD, bool updateFloats)
{
    LIMITED_METHOD_DAC_CONTRACT;

    // Copy the context to regdisplay
    memcpy(pRD->pCurrentContext, &m_ctx, sizeof(T_CONTEXT));

    pRD->ControlPC = ::GetIP(&m_ctx);
    pRD->SP = ::GetSP(&m_ctx);

    // Update the integer registers in KNONVOLATILE_CONTEXT_POINTERS from
    // the exception context we have.
#ifdef DACCESS_COMPILE
    // &m_ctx.Xxx resolves through the DAC cache and the entry can be evicted
    // before context pointers are consumed. Point at the local copy in
    // pCurrentContext instead (values were already copied above).
    T_CONTEXT *pContext = pRD->pCurrentContext;
#else
    T_CONTEXT *pContext = &m_ctx;
#endif

    pRD->pCurrentContextPointers->R6 = (PDWORD64)&pContext->R6;
    pRD->pCurrentContextPointers->R7 = (PDWORD64)&pContext->R7;
    pRD->pCurrentContextPointers->R8 = (PDWORD64)&pContext->R8;
    pRD->pCurrentContextPointers->R9 = (PDWORD64)&pContext->R9;
    pRD->pCurrentContextPointers->R10 = (PDWORD64)&pContext->R10;
    pRD->pCurrentContextPointers->R11 = (PDWORD64)&pContext->R11;
    pRD->pCurrentContextPointers->R12 = (PDWORD64)&pContext->R12;
    pRD->pCurrentContextPointers->R13 = (PDWORD64)&pContext->R13;
    pRD->pCurrentContextPointers->R14 = (PDWORD64)&pContext->R14;

    ClearRegDisplayArgumentAndScratchRegisters(pRD);

    pRD->IsCallerContextValid = FALSE;

    LOG((LF_GCROOTS, LL_INFO100000, "STACKWALK    FaultingExceptionFrame::UpdateRegDisplay_Impl(pc:%p, sp:%p)\n",
         reinterpret_cast<void*>(pRD->ControlPC), reinterpret_cast<void*>(pRD->SP)));
}

void InlinedCallFrame::UpdateRegDisplay_Impl(const PREGDISPLAY pRD, bool updateFloats)
{
    CONTRACTL
    {
        NOTHROW;
        GC_NOTRIGGER;
#ifdef PROFILING_SUPPORTED
        PRECONDITION(CORProfilerStackSnapshotEnabled() || InlinedCallFrame::FrameHasActiveCall(this));
#endif
        MODE_ANY;
        SUPPORTS_DAC;
    }
    CONTRACTL_END;

    if (!InlinedCallFrame::FrameHasActiveCall(this))
    {
        LOG((LF_CORDB, LL_ERROR, "WARNING: InlinedCallFrame::UpdateRegDisplay called on inactive frame %p\n", this));
        return;
    }

#ifndef DACCESS_COMPILE
    if (updateFloats)
    {
        UpdateFloatingPointRegisters(pRD, dac_cast<TADDR>(GetCallSiteSP()));
    }
#endif // DACCESS_COMPILE

    pRD->IsCallerContextValid = FALSE;

    pRD->pCurrentContext->PSWAddr = *(DWORD64 *)&m_pCallerReturnAddress;
    pRD->pCurrentContext->R15 = *(DWORD64 *)&m_pCallSiteSP;
    pRD->pCurrentContext->R11 = *(DWORD64 *)&m_pCalleeSavedFP;

    pRD->pCurrentContextPointers->R6 = NULL;
    pRD->pCurrentContextPointers->R7 = NULL;
    pRD->pCurrentContextPointers->R8 = NULL;
    pRD->pCurrentContextPointers->R9 = NULL;
    pRD->pCurrentContextPointers->R10 = NULL;
    pRD->pCurrentContextPointers->R12 = NULL;
    pRD->pCurrentContextPointers->R13 = NULL;

    pRD->ControlPC = m_pCallerReturnAddress;
    pRD->SP = (DWORD64) dac_cast<TADDR>(m_pCallSiteSP);

    // reset pContext; it's only valid for active (top-most) frame
    pRD->pContext = NULL;

    ClearRegDisplayArgumentAndScratchRegisters(pRD);

    // Update the frame pointer in the current context.
    pRD->pCurrentContextPointers->R11 = &m_pCalleeSavedFP;

    LOG((LF_GCROOTS, LL_INFO100000, "STACKWALK    InlinedCallFrame::UpdateRegDisplay_Impl(pc:%p, sp:%p)\n",
         reinterpret_cast<void*>(pRD->ControlPC), reinterpret_cast<void*>(pRD->SP)));
}

#ifdef FEATURE_HIJACK
TADDR ResumableFrame::GetReturnAddressPtr_Impl(void)
{
    LIMITED_METHOD_DAC_CONTRACT;
    return dac_cast<TADDR>(m_Regs) + offsetof(T_CONTEXT, PSWAddr);
}

void ResumableFrame::UpdateRegDisplay_Impl(const PREGDISPLAY pRD, bool updateFloats)
{
    CONTRACTL
    {
        NOTHROW;
        GC_NOTRIGGER;
        MODE_ANY;
        SUPPORTS_DAC;
    }
    CONTRACTL_END;

    CopyMemory(pRD->pCurrentContext, m_Regs, sizeof(T_CONTEXT));

    pRD->ControlPC = m_Regs->PSWAddr;
    pRD->SP = m_Regs->R15;

    pRD->pCurrentContextPointers->R6 = &m_Regs->R6;
    pRD->pCurrentContextPointers->R7 = &m_Regs->R7;
    pRD->pCurrentContextPointers->R8 = &m_Regs->R8;
    pRD->pCurrentContextPointers->R9 = &m_Regs->R9;
    pRD->pCurrentContextPointers->R10 = &m_Regs->R10;
    pRD->pCurrentContextPointers->R11 = &m_Regs->R11;
    pRD->pCurrentContextPointers->R12 = &m_Regs->R12;
    pRD->pCurrentContextPointers->R13 = &m_Regs->R13;
    pRD->pCurrentContextPointers->R14 = &m_Regs->R14;

    pRD->volatileCurrContextPointers.R0 = &m_Regs->R0;
    pRD->volatileCurrContextPointers.R1 = &m_Regs->R1;
    pRD->volatileCurrContextPointers.R2 = &m_Regs->R2;
    pRD->volatileCurrContextPointers.R3 = &m_Regs->R3;
    pRD->volatileCurrContextPointers.R4 = &m_Regs->R4;
    pRD->volatileCurrContextPointers.R5 = &m_Regs->R5;

    pRD->IsCallerContextValid = FALSE;

    LOG((LF_GCROOTS, LL_INFO100000, "STACKWALK    ResumableFrame::UpdateRegDisplay_Impl(pc:%p, sp:%p)\n",
         reinterpret_cast<void*>(pRD->ControlPC), reinterpret_cast<void*>(pRD->SP)));
}

void HijackFrame::UpdateRegDisplay_Impl(const PREGDISPLAY pRD, bool updateFloats)
{
    LIMITED_METHOD_CONTRACT;

    pRD->IsCallerContextValid = FALSE;

    pRD->pCurrentContext->PSWAddr = m_ReturnAddress;

    // OnHijackTripThread keeps the HijackArgs in the register save area of the caller, starting at
    // the slot of r6.
    pRD->pCurrentContext->R15 = PTR_TO_TADDR(m_Args) - 6 * sizeof(DWORD64);

    pRD->pCurrentContext->R2 = m_Args->R2;
    pRD->pCurrentContext->R3 = m_Args->R3;

    pRD->volatileCurrContextPointers.R2 = &m_Args->R2;
    pRD->volatileCurrContextPointers.R3 = &m_Args->R3;

    pRD->pCurrentContext->R6 = m_Args->R6;
    pRD->pCurrentContext->R7 = m_Args->R7;
    pRD->pCurrentContext->R8 = m_Args->R8;
    pRD->pCurrentContext->R9 = m_Args->R9;
    pRD->pCurrentContext->R10 = m_Args->R10;
    pRD->pCurrentContext->R11 = m_Args->R11;
    pRD->pCurrentContext->R12 = m_Args->R12;
    pRD->pCurrentContext->R13 = m_Args->R13;
    pRD->pCurrentContext->R14 = m_Args->R14;

    pRD->pCurrentContextPointers->R6 = &m_Args->R6;
    pRD->pCurrentContextPointers->R7 = &m_Args->R7;
    pRD->pCurrentContextPointers->R8 = &m_Args->R8;
    pRD->pCurrentContextPointers->R9 = &m_Args->R9;
    pRD->pCurrentContextPointers->R10 = &m_Args->R10;
    pRD->pCurrentContextPointers->R11 = &m_Args->R11;
    pRD->pCurrentContextPointers->R12 = &m_Args->R12;
    pRD->pCurrentContextPointers->R13 = &m_Args->R13;
    pRD->pCurrentContextPointers->R14 = NULL;
    SyncRegDisplayToCurrentContext(pRD);

    LOG((LF_GCROOTS, LL_INFO100000, "STACKWALK    HijackFrame::UpdateRegDisplay_Impl(pc:%p, sp:%p)\n",
         reinterpret_cast<void*>(pRD->ControlPC), reinterpret_cast<void*>(pRD->SP)));
}
#endif // FEATURE_HIJACK

#if !defined(DACCESS_COMPILE)
EXTERN_C void JIT_UpdateWriteBarrierState(bool skipEphemeralCheck, size_t writeableOffset);

extern "C" void STDCALL JIT_PatchedCodeStart();
extern "C" void STDCALL JIT_PatchedCodeLast();

static void UpdateWriteBarrierState(bool skipEphemeralCheck)
{
    // Without the copy, the JIT uses RhpAssignRef, which reads the GC globals directly
    if (IsWriteBarrierCopyEnabled())
    {
        BYTE *writeBarrierCodeStart = GetWriteBarrierCodeLocation((void*)JIT_PatchedCodeStart);
        ExecutableWriterHolderNoLog<BYTE> writeBarrierWriterHolder;
        writeBarrierWriterHolder.AssignExecutableWriterHolder(writeBarrierCodeStart, (BYTE*)JIT_PatchedCodeLast - (BYTE*)JIT_PatchedCodeStart);
        BYTE *writeBarrierCodeStartRW = writeBarrierWriterHolder.GetRW();
        JIT_UpdateWriteBarrierState(GCHeapUtilities::IsServerHeap(), writeBarrierCodeStartRW - writeBarrierCodeStart);
    }
}

void InitJITWriteBarrierHelpers()
{
    STANDARD_VM_CONTRACT;

    UpdateWriteBarrierState(GCHeapUtilities::IsServerHeap());
}

#else
void UpdateWriteBarrierState(bool) {}
#endif // !defined(DACCESS_COMPILE)

PTR_CONTEXT GetCONTEXTFromRedirectedStubStackFrame(T_CONTEXT * pContext)
{
    LIMITED_METHOD_DAC_CONTRACT;

    DWORD64 stackSlot = pContext->R15 + REDIRECTSTUB_SP_OFFSET_CONTEXT;
    PTR_PTR_CONTEXT ppContext = dac_cast<PTR_PTR_CONTEXT>((TADDR)stackSlot);
    return *ppContext;
}

#if !defined(DACCESS_COMPILE)

// The PSW address of a fault may point at the faulting instruction or after it, depending on whether the
// operation was nullified or suppressed. The first instruction of the stubs is 6 bytes long.
static bool IsStubFaultLocation(PCODE f_IP, TADDR stubStart, DWORD firstDword)
{
    return ((f_IP == stubStart) || (f_IP == stubStart + 6)) && (*PTR_DWORD(stubStart) == firstDword);
}

BOOL
AdjustContextForVirtualStub(
        EXCEPTION_RECORD *pExceptionRecord,
        CONTEXT *pContext)
{
    LIMITED_METHOD_CONTRACT;

    Thread * pThread = GetThreadNULLOk();

    // We may not have a managed thread object. Example is an AV on the helper thread.
    // (perhaps during StubManager::IsStub)
    if (pThread == NULL)
    {
        return FALSE;
    }

    PCODE f_IP = GetIP(pContext);

    bool isVirtualStubNullCheck = false;
#ifdef FEATURE_CACHED_INTERFACE_DISPATCH
    if (VirtualCallStubManager::isCachedInterfaceDispatchStubAVLocation(f_IP))
    {
        isVirtualStubNullCheck = true;
    }
#endif // FEATURE_CACHED_INTERFACE_DISPATCH
#ifdef FEATURE_VIRTUAL_STUB_DISPATCH
    if (!isVirtualStubNullCheck)
    {
        StubCodeBlockKind sk = RangeSectionStubManager::GetStubKind(f_IP);

        if (sk == STUB_CODE_BLOCK_VSD_DISPATCH_STUB)
        {
            DispatchHolder* pHolder = DispatchHolder::FromDispatchEntry(f_IP - (*PTR_DWORD(f_IP) == DISPATCH_STUB_FIRST_DWORD ? 0 : 6));
            if (!IsStubFaultLocation(f_IP, (TADDR)pHolder->stub()->entryPoint(), DISPATCH_STUB_FIRST_DWORD))
            {
                _ASSERTE(!"AV in DispatchStub at unknown instruction");
            }
            else
            {
                isVirtualStubNullCheck = true;
            }
        }
        else if (sk == STUB_CODE_BLOCK_VSD_RESOLVE_STUB)
        {
            ResolveHolder* pHolder = ResolveHolder::FromResolveEntry(f_IP - (*PTR_DWORD(f_IP) == RESOLVE_STUB_FIRST_DWORD ? 0 : 6));
            if (!IsStubFaultLocation(f_IP, (TADDR)pHolder->stub()->resolveEntryPoint(), RESOLVE_STUB_FIRST_DWORD))
            {
                _ASSERTE(!"AV in ResolveStub at unknown instruction");
            }
            else
            {
                isVirtualStubNullCheck = true;
            }
        }
    }
#endif // FEATURE_VIRTUAL_STUB_DISPATCH

    if (!isVirtualStubNullCheck)
    {
        return FALSE;
    }

    PCODE callsite = GetAdjustedCallAddress(GetRA(pContext));

    // r14 must already have been saved before calling so it should not be necessary to restore it

    if (pExceptionRecord != NULL)
    {
        pExceptionRecord->ExceptionAddress = (PVOID)callsite;
    }
    SetIP(pContext, callsite);

    return TRUE;
}
#endif // !DACCESS_COMPILE

#if !defined(DACCESS_COMPILE)
VOID ResetCurrentContext()
{
    LIMITED_METHOD_CONTRACT;
}
#endif

LONG CLRNoCatchHandler(EXCEPTION_POINTERS* pExceptionInfo, PVOID pv)
{
    return EXCEPTION_CONTINUE_SEARCH;
}

void FlushWriteBarrierInstructionCache()
{
    // this wouldn't be called in s390x, just to comply with gchelpers.h
}

int StompWriteBarrierEphemeral(bool isRuntimeSuspended)
{
    UpdateWriteBarrierState(GCHeapUtilities::IsServerHeap());
    return SWB_PASS;
}

int StompWriteBarrierResize(bool isRuntimeSuspended, bool bReqUpperBoundsCheck)
{
    UpdateWriteBarrierState(GCHeapUtilities::IsServerHeap());
    return SWB_PASS;
}

#ifdef FEATURE_USE_SOFTWARE_WRITE_WATCH_FOR_GC_HEAP
int SwitchToWriteWatchBarrier(bool isRuntimeSuspended)
{
    UpdateWriteBarrierState(GCHeapUtilities::IsServerHeap());
    return SWB_PASS;
}

int SwitchToNonWriteWatchBarrier(bool isRuntimeSuspended)
{
    UpdateWriteBarrierState(GCHeapUtilities::IsServerHeap());
    return SWB_PASS;
}
#endif // FEATURE_USE_SOFTWARE_WRITE_WATCH_FOR_GC_HEAP

#ifndef DACCESS_COMPILE
// ----------------------------------------------------------------
// StubLinkerCPU methods
// ----------------------------------------------------------------

static const char* intRegNames[] = {
    "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7",
    "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"
};

void StubLinkerCPU::EmitMovConstant(IntReg reg, UINT64 imm)
{
    BYTE code[12];
    BYTE* p = code;
    if (isValidSimm32((INT64)imm))
    {
        p = EmitRIL(p, 0xc0, 0x1, reg, (INT32)imm);              // lgfi  reg,imm
        LOG((LF_STUBS, LL_EVERYTHING, "lgfi %s, %lld\n", intRegNames[reg], (long long)imm));
    }
    else
    {
        p = EmitRIL(p, 0xc0, 0xe, reg, (INT32)(imm >> 32));      // llihf reg,imm>>32
        p = EmitRIL(p, 0xc0, 0x9, reg, (INT32)imm);              // iilf  reg,imm
        LOG((LF_STUBS, LL_EVERYTHING, "llihf/iilf %s, 0x%llx\n", intRegNames[reg], (unsigned long long)imm));
    }
    EmitBytes(code, (UINT)(p - code));
}

void StubLinkerCPU::EmitJumpRegister(IntReg regTarget)
{
    BYTE code[2] = { 0x07, (BYTE)(0xf0 | regTarget) };        // br regTarget
    EmitBytes(code, sizeof(code));
    LOG((LF_STUBS, LL_EVERYTHING, "br %s\n", intRegNames[regTarget]));
}

void StubLinkerCPU::EmitLoad(IntReg dest, IntReg srcAddr, int offset)
{
    BYTE code[6];
    EmitLG(code, dest, srcAddr, offset);
    EmitBytes(code, sizeof(code));
    LOG((LF_STUBS, LL_EVERYTHING, "lg %s, %i(%s)\n", intRegNames[dest], offset, intRegNames[srcAddr]));
}

void StubLinkerCPU::EmitStore(IntReg src, IntReg destAddr, int offset)
{
    BYTE code[6];
    EmitSTG(code, src, destAddr, offset);
    EmitBytes(code, sizeof(code));
    LOG((LF_STUBS, LL_EVERYTHING, "stg %s, %i(%s)\n", intRegNames[src], offset, intRegNames[destAddr]));
}

void StubLinkerCPU::EmitMovReg(IntReg Xd, IntReg Xm)
{
    BYTE code[4] = { 0xb9, 0x04, 0x00, (BYTE)((Xd << 4) | Xm) };    // lgr Xd,Xm
    EmitBytes(code, sizeof(code));
    LOG((LF_STUBS, LL_EVERYTHING, "lgr %s, %s\n", intRegNames[Xd], intRegNames[Xm]));
}

void StubLinkerCPU::EmitAddImm(IntReg Xd, IntReg Xn, int value)
{
    BYTE code[6];
    EmitRXY(code, 0xe3, 0x71, Xd, 0, Xn, value);                    // lay Xd,value(Xn)
    EmitBytes(code, sizeof(code));
    LOG((LF_STUBS, LL_EVERYTHING, "lay %s, %i(%s)\n", intRegNames[Xd], value, intRegNames[Xn]));
}

void StubLinkerCPU::Init()
{
    new (gBranchIF) BranchInstructionFormat();
}

static bool InRegister(UINT16 ofs)
{
    _ASSERTE(ofs != ShuffleEntry::SENTINEL);
    return ofs & ShuffleEntry::REGMASK;
}
static bool IsRegisterFloating(UINT16 ofs)
{
    _ASSERTE(InRegister(ofs));
    return ofs & ShuffleEntry::FPREGMASK;
}

static const int argRegBase = 2;  // first argument register: r2
static const IntReg lastIntArgReg = argRegBase + NUM_ARGUMENT_REGISTERS - 1; // r6
static const int stackArgsOffset = 160; // stack arguments follow the register save area

static int GetRegister(UINT16 ofs)
{
    _ASSERTE(InRegister(ofs));
    return (ofs & ShuffleEntry::OFSREGMASK) + argRegBase;
}
static unsigned GetStackSlot(UINT16 ofs)
{
    _ASSERTE(!InRegister(ofs));
    return ofs;
}

// Emits code to adjust arguments for static delegate target.
VOID StubLinkerCPU::EmitShuffleThunk(ShuffleEntry *pShuffleEntryArray)
{
    static const IntReg r0 = 0, r1 = 1, r2 = argRegBase + 0;
    // On entry r2 holds the delegate instance. Look up the real target address stored in the MethodPtrAux
    // field and save it in r1. Tailcall to the target method after re-arranging the arguments.
    EmitLoad(r1, r2, DelegateObject::GetOffsetOfMethodPtrAux());
    // load the indirection cell into r0 used by ResolveWorkerAsmStub
    EmitAddImm(r0, r2, DelegateObject::GetOffsetOfMethodPtrAux());

    const ShuffleEntry* entry = pShuffleEntryArray;
    // Shuffle integer argument registers
    for (; entry->srcofs != ShuffleEntry::SENTINEL && InRegister(entry->dstofs) && InRegister(entry->srcofs); ++entry)
    {
        _ASSERTE(!IsRegisterFloating(entry->srcofs));
        _ASSERTE(!IsRegisterFloating(entry->dstofs));
        IntReg src = GetRegister(entry->srcofs);
        IntReg dst = GetRegister(entry->dstofs);
        _ASSERTE((src - dst) == 1 || (src - dst) == 2);
        EmitMovReg(dst, src);
    }

    if (entry->srcofs != ShuffleEntry::SENTINEL)
    {
        _ASSERTE(!IsRegisterFloating(entry->dstofs));
        _ASSERTE(GetStackSlot(entry->srcofs) == 0);
        _ASSERTE(lastIntArgReg == GetRegister(entry->dstofs));
        EmitLoad(lastIntArgReg, RegSp, stackArgsOffset);
        ++entry;

        // All further shuffling is (stack) <- (stack+1), moved memory to memory since r0 and r1 are in use
        for (unsigned dst = 0; entry->srcofs != ShuffleEntry::SENTINEL; ++entry, ++dst)
        {
            unsigned src = dst + 1;
            _ASSERTE(src == GetStackSlot(entry->srcofs));
            _ASSERTE(dst == GetStackSlot(entry->dstofs));
            unsigned srcOfs = stackArgsOffset + src * sizeof(void*);
            unsigned dstOfs = stackArgsOffset + dst * sizeof(void*);
            _ASSERTE(srcOfs < 0x1000);
            // mvc dstOfs(8,%r15),srcOfs(%r15)
            BYTE code[6] = { 0xd2, 0x07, (BYTE)(0xf0 | (dstOfs >> 8)), (BYTE)dstOfs, (BYTE)(0xf0 | (srcOfs >> 8)), (BYTE)srcOfs };
            EmitBytes(code, sizeof(code));
        }
    }

    EmitJumpRegister(r1); // Tailcall to target
}

// Emits code to adjust arguments for static delegate target.
VOID StubLinkerCPU::EmitComputedInstantiatingMethodStub(MethodDesc* pSharedMD, struct ShuffleEntry *pShuffleEntryArray, void* extraArg)
{
    STANDARD_VM_CONTRACT;

    for (ShuffleEntry* pEntry = pShuffleEntryArray; pEntry->srcofs != ShuffleEntry::SENTINEL; pEntry++)
    {
        _ASSERTE(!IsRegisterFloating(pEntry->srcofs));
        _ASSERTE(!IsRegisterFloating(pEntry->dstofs));
        _ASSERTE(pEntry->dstofs != ShuffleEntry::HELPERREG);
        _ASSERTE(pEntry->srcofs != ShuffleEntry::HELPERREG);
        EmitMovReg(IntReg(GetRegister(pEntry->dstofs)), IntReg(GetRegister(pEntry->srcofs)));
    }

    MetaSig msig(pSharedMD);
    ArgIterator argit(&msig);

    static const IntReg r2 = argRegBase + 0;
    if (argit.HasParamType())
    {
        ArgLocDesc sInstArgLoc;
        argit.GetParamTypeLoc(&sInstArgLoc);
        int regHidden = sInstArgLoc.m_idxGenReg;
        _ASSERTE(regHidden != -1);
        regHidden += argRegBase;

        if (extraArg == NULL)
        {
            if (pSharedMD->RequiresInstMethodTableArg())
            {
                // Unboxing stub case
                // Fill param arg with methodtable of this pointer
                EmitLoad(IntReg(regHidden), r2);
            }
        }
        else
        {
            EmitMovConstant(IntReg(regHidden), (UINT64)extraArg);
        }
    }

    if (extraArg == NULL)
    {
        // Unboxing stub case
        // Address of the value type is address of the boxed instance plus sizeof(MethodDesc*).
        EmitAddImm(r2, r2, sizeof(MethodDesc*));
    }

    // Tail call the real target.
    EmitCallManagedMethod(pSharedMD, TRUE /* tail call */);
    SetTargetMethod(pSharedMD);
}

void StubLinkerCPU::EmitCallLabel(CodeLabel *target, BOOL fTailCall, BOOL fIndirect)
{
    STANDARD_VM_CONTRACT;

    BranchInstructionFormat::VariationCodes variationCode = BranchInstructionFormat::VariationCodes::BIF_VAR_JUMP;
    if (!fTailCall)
        variationCode = static_cast<BranchInstructionFormat::VariationCodes>(variationCode | BranchInstructionFormat::VariationCodes::BIF_VAR_CALL);
    if (fIndirect)
        variationCode = static_cast<BranchInstructionFormat::VariationCodes>(variationCode | BranchInstructionFormat::VariationCodes::BIF_VAR_INDIRECT);

    EmitLabelRef(target, reinterpret_cast<BranchInstructionFormat&>(gBranchIF), (UINT)variationCode);
}

void StubLinkerCPU::EmitCallManagedMethod(MethodDesc *pMD, BOOL fTailCall)
{
    STANDARD_VM_CONTRACT;

    PCODE multiCallableAddr = pMD->TryGetMultiCallableAddrOfCode(CORINFO_ACCESS_PREFER_SLOT_OVER_TEMPORARY_ENTRYPOINT);

    // Use direct call if possible.
    if (multiCallableAddr != (PCODE)NULL)
    {
        EmitCallLabel(NewExternalCodeLabel((LPVOID)multiCallableAddr), fTailCall, FALSE);
    }
    else
    {
        EmitCallLabel(NewExternalCodeLabel((LPVOID)pMD->GetAddrOfSlot()), fTailCall, TRUE);
    }
}


#ifdef FEATURE_READYTORUN

//
// Allocation of dynamic helpers
//
#ifndef FEATURE_STUBPRECODE_DYNAMIC_HELPERS

#define DYNAMIC_HELPER_ALIGNMENT sizeof(TADDR)

#define BEGIN_DYNAMIC_HELPER_EMIT_WORKER(size) \
    SIZE_T cb = size; \
    SIZE_T cbAligned = ALIGN_UP(cb, DYNAMIC_HELPER_ALIGNMENT); \
    BYTE * pStartRX = (BYTE *)(void*)pAllocator->GetDynamicHelpersHeap()->AllocAlignedMem(cbAligned, DYNAMIC_HELPER_ALIGNMENT); \
    ExecutableWriterHolder<BYTE> startWriterHolder(pStartRX, cbAligned); \
    BYTE * pStart = startWriterHolder.GetRW(); \
    size_t rxOffset = pStartRX - pStart; \
    BYTE * p = pStart;

#define BEGIN_DYNAMIC_HELPER_EMIT(size) \
    BEGIN_DYNAMIC_HELPER_EMIT_WORKER(size) \
    PerfMap::LogStubs(__FUNCTION__, "DynamicHelper", (PCODE)p, size, PerfMapStubType::Individual);

#define END_DYNAMIC_HELPER_EMIT() \
    _ASSERTE(pStart + cb == p); \
    while (p < pStart + cbAligned) { p = EmitNOPR(p); }\
    ClrFlushInstructionCache(pStart, cbAligned); \
    return (PCODE)pStartRX

// Emits "larl %r1,data; lg <loads>...; lg %r1,<target>(%r1); br %r1" followed by the 8-byte aligned data.
// The data offset is rounded up so that the data is 8-byte aligned relative to the 8-byte aligned start.
static BYTE* EmitLoadsAndBranch(BYTE* pStart, BYTE* p, std::initializer_list<int> argRegs, int ret = -1)
{
    int numData = (int)argRegs.size() + ((ret == -1) ? 1 : 0);
    int codeSize = 6 + 6 * numData + 2;
    int dataOffset = (int)ALIGN_UP((p - pStart) + codeSize, 8);
    BYTE* larl = p;
    p = EmitRIL(p, 0xc0, 0x0, 1, (dataOffset - (int)(larl - pStart)) / 2);    // larl  %r1,data
    int i = 0;
    for (int reg : argRegs)
    {
        p = EmitLG(p, reg, 1, i * 8);                                         // lg    reg,i*8(%r1)
        i++;
    }
    if (ret == -1)
    {
        p = EmitLG(p, 1, 1, i * 8);                                           // lg    %r1,target(%r1)
        p = EmitBR(p, 1);                                                     // br    %r1
    }
    else
    {
        p = EmitBR(p, 14);                                                    // br    %r14
    }
    while ((p - pStart) < dataOffset)
        p = EmitNOPR(p);
    return p;
}

static int SizeOfLoadsAndBranch(int offset, int numArgRegs, bool isReturn)
{
    int numData = numArgRegs + (isReturn ? 0 : 1);
    int codeSize = 6 + 6 * numData + 2;
    return (int)ALIGN_UP(offset + codeSize, 8) - offset + 8 * numData;
}

PCODE DynamicHelpers::CreateHelper(LoaderAllocator * pAllocator, TADDR arg, PCODE target)
{
    STANDARD_VM_CONTRACT;

    BEGIN_DYNAMIC_HELPER_EMIT(SizeOfLoadsAndBranch(0, 1, false));

    p = EmitLoadsAndBranch(pStart, p, { 2 });
    *(TADDR*)p = arg; p += 8;
    *(PCODE*)p = target; p += 8;

    END_DYNAMIC_HELPER_EMIT();
}

// Caller must ensure sufficient byte are allocated including padding (if applicable)
void DynamicHelpers::EmitHelperWithArg(BYTE*& p, size_t rxOffset, LoaderAllocator * pAllocator, TADDR arg, PCODE target)
{
    STANDARD_VM_CONTRACT;

    // The data must be 8-byte aligned, which holds when p is 8-byte aligned.
    _ASSERTE(((UINT_PTR)p & 7) == 0);
    p = EmitLoadsAndBranch(p, p, { 3 });
    *(TADDR*)p = arg; p += 8;
    *(PCODE*)p = target; p += 8;
}

PCODE DynamicHelpers::CreateHelperWithArg(LoaderAllocator * pAllocator, TADDR arg, PCODE target)
{
    STANDARD_VM_CONTRACT;

    BEGIN_DYNAMIC_HELPER_EMIT(SizeOfLoadsAndBranch(0, 1, false));

    EmitHelperWithArg(p, rxOffset, pAllocator, arg, target);

    END_DYNAMIC_HELPER_EMIT();
}

PCODE DynamicHelpers::CreateHelper(LoaderAllocator * pAllocator, TADDR arg, TADDR arg2, PCODE target)
{
    STANDARD_VM_CONTRACT;

    BEGIN_DYNAMIC_HELPER_EMIT(SizeOfLoadsAndBranch(0, 2, false));

    p = EmitLoadsAndBranch(pStart, p, { 2, 3 });
    *(TADDR*)p = arg; p += 8;
    *(TADDR*)p = arg2; p += 8;
    *(PCODE*)p = target; p += 8;

    END_DYNAMIC_HELPER_EMIT();
}

PCODE DynamicHelpers::CreateHelperArgMove(LoaderAllocator * pAllocator, TADDR arg, PCODE target)
{
    STANDARD_VM_CONTRACT;

    BEGIN_DYNAMIC_HELPER_EMIT(4 + SizeOfLoadsAndBranch(4, 1, false));

    p = Emit(p, { 0xb9, 0x04, 0x00, 0x32 });    // lgr %r3,%r2
    p = EmitLoadsAndBranch(pStart, p, { 2 });
    *(TADDR*)p = arg; p += 8;
    *(PCODE*)p = target; p += 8;

    END_DYNAMIC_HELPER_EMIT();
}

PCODE DynamicHelpers::CreateReturn(LoaderAllocator * pAllocator)
{
    STANDARD_VM_CONTRACT;

    BEGIN_DYNAMIC_HELPER_EMIT(2);

    p = EmitBR(p, 14);                          // br %r14

    END_DYNAMIC_HELPER_EMIT();
}

PCODE DynamicHelpers::CreateReturnConst(LoaderAllocator * pAllocator, TADDR arg)
{
    STANDARD_VM_CONTRACT;

    BEGIN_DYNAMIC_HELPER_EMIT(SizeOfLoadsAndBranch(0, 1, true));

    p = EmitLoadsAndBranch(pStart, p, { 2 }, 14);
    *(TADDR*)p = arg; p += 8;

    END_DYNAMIC_HELPER_EMIT();
}

PCODE DynamicHelpers::CreateReturnIndirConst(LoaderAllocator * pAllocator, TADDR arg, INT8 offset)
{
    STANDARD_VM_CONTRACT;

    // larl %r1,data; lg %r2,0(%r1); lg %r2,0(%r2); lay %r2,offset(%r2); br %r14
    BEGIN_DYNAMIC_HELPER_EMIT(32);

    p = EmitRIL(p, 0xc0, 0x0, 1, 24 / 2);       // larl  %r1,data
    p = EmitLG(p, 2, 1, 0);                     // lg    %r2,0(%r1)
    p = EmitLG(p, 2, 2, 0);                     // lg    %r2,0(%r2)
    p = EmitRXY(p, 0xe3, 0x71, 2, 0, 2, offset);// lay   %r2,offset(%r2)
    p = EmitBR(p, 14);                          // br    %r14
    p = EmitNOPR(p);
    *(TADDR*)p = arg; p += 8;

    END_DYNAMIC_HELPER_EMIT();
}

PCODE DynamicHelpers::CreateHelperWithTwoArgs(LoaderAllocator * pAllocator, TADDR arg, PCODE target)
{
    STANDARD_VM_CONTRACT;

    BEGIN_DYNAMIC_HELPER_EMIT(SizeOfLoadsAndBranch(0, 1, false));

    p = EmitLoadsAndBranch(pStart, p, { 4 });
    *(TADDR*)p = arg; p += 8;
    *(PCODE*)p = target; p += 8;

    END_DYNAMIC_HELPER_EMIT();
}

PCODE DynamicHelpers::CreateHelperWithTwoArgs(LoaderAllocator * pAllocator, TADDR arg, TADDR arg2, PCODE target)
{
    STANDARD_VM_CONTRACT;

    BEGIN_DYNAMIC_HELPER_EMIT(SizeOfLoadsAndBranch(0, 2, false));

    p = EmitLoadsAndBranch(pStart, p, { 4, 5 });
    *(TADDR*)p = arg; p += 8;
    *(TADDR*)p = arg2; p += 8;
    *(PCODE*)p = target; p += 8;

    END_DYNAMIC_HELPER_EMIT();
}

PCODE DynamicHelpers::CreateDictionaryLookupHelper(LoaderAllocator * pAllocator, CORINFO_RUNTIME_LOOKUP * pLookup, DWORD dictionaryIndexAndSlot, Module * pModule)
{
    STANDARD_VM_CONTRACT;

    PCODE helperAddress = GetDictionaryLookupHelper(pLookup->helper);

    GenericHandleArgs * pArgs = (GenericHandleArgs *)(void *)pAllocator->GetDynamicHelpersHeap()->AllocAlignedMem(sizeof(GenericHandleArgs), DYNAMIC_HELPER_ALIGNMENT);
    ExecutableWriterHolder<GenericHandleArgs> argsWriterHolder(pArgs, sizeof(GenericHandleArgs));
    argsWriterHolder.GetRW()->dictionaryIndexAndSlot = dictionaryIndexAndSlot;
    argsWriterHolder.GetRW()->signature = pLookup->signature;
    argsWriterHolder.GetRW()->module = (CORINFO_MODULE_HANDLE)pModule;

    WORD slotOffset = (WORD)(dictionaryIndexAndSlot & 0xFFFF) * sizeof(Dictionary*);

    // It's available only via the run-time helper function
    if (pLookup->indirections == CORINFO_USEHELPER)
    {
        BEGIN_DYNAMIC_HELPER_EMIT(SizeOfLoadsAndBranch(0, 1, false));

        // r2 already contains generic context parameter
        // r3 <- pArgs
        // branch to helperAddress
        EmitHelperWithArg(p, rxOffset, pAllocator, (TADDR)pArgs, helperAddress);

        END_DYNAMIC_HELPER_EMIT();
    }
    else
    {
        // The generic context is kept in r0 for the helper call. The size check uses r1.
        int codeSize = 0;
        if (pLookup->testForNull || pLookup->sizeOffset != CORINFO_NO_SIZE_CHECK)
        {
            codeSize += 4;                          // lgr %r0,%r2
        }
        for (WORD i = 0; i < pLookup->indirections; i++)
        {
            if (i == pLookup->indirections - 1 && pLookup->sizeOffset != CORINFO_NO_SIZE_CHECK)
            {
                codeSize += 6 + 6 + 6;              // lg %r1,sizeOffset(%r2); clgfi %r1,slotOffset; jgle helper
            }
            codeSize += 6;                          // lg %r2,offset(%r2)
        }
        int helperOffset = 0;
        if (pLookup->testForNull)
        {
            codeSize += 4 + 4 + 2;                  // ltgr %r2,%r2; jz helper; br %r14
            helperOffset = codeSize;
            codeSize += 4;                          // lgr %r2,%r0
            codeSize = (int)ALIGN_UP(codeSize, 8);  // EmitHelperWithArg requires 8-byte alignment
            codeSize += SizeOfLoadsAndBranch(0, 1, false);
        }
        else
        {
            codeSize += 2;                          // br %r14
        }

        BEGIN_DYNAMIC_HELPER_EMIT(codeSize);

        if (pLookup->testForNull || pLookup->sizeOffset != CORINFO_NO_SIZE_CHECK)
        {
            p = Emit(p, { 0xb9, 0x04, 0x00, 0x02 });                                // lgr   %r0,%r2
        }

        for (WORD i = 0; i < pLookup->indirections; i++)
        {
            if (i == pLookup->indirections - 1 && pLookup->sizeOffset != CORINFO_NO_SIZE_CHECK)
            {
                _ASSERTE(pLookup->testForNull && i > 0);
                p = EmitLG(p, 1, 2, (int)pLookup->sizeOffset);                       // lg    %r1,sizeOffset(%r2)
                p = EmitRIL(p, 0xc2, 0xe, 1, (INT32)slotOffset);                    // clgfi %r1,slotOffset
                p = EmitRIL(p, 0xc0, 0x4, 12, (INT32)(helperOffset - (p - pStart)) / 2); // jgle  helper
            }

            _ASSERTE(pLookup->offsets[i] >= 0);
            p = EmitLG(p, 2, 2, (int)pLookup->offsets[i]);                           // lg    %r2,offset(%r2)
        }

        if (!pLookup->testForNull)
        {
            _ASSERTE(pLookup->sizeOffset == CORINFO_NO_SIZE_CHECK);
            p = EmitBR(p, 14);                                                      // br    %r14
        }
        else
        {
            p = Emit(p, { 0xb9, 0x02, 0x00, 0x22 });                                // ltgr  %r2,%r2
            p = EmitBRC(p, 8, (helperOffset - (int)(p - pStart)) / 2);              // jz    helper
            p = EmitBR(p, 14);                                                      // br    %r14

            _ASSERTE(p - pStart == helperOffset);
            p = Emit(p, { 0xb9, 0x04, 0x00, 0x20 });                                // lgr   %r2,%r0
            while (((p - pStart) & 7) != 0)
                p = EmitNOPR(p);

            // r3 <- pArgs
            // branch to helperAddress
            EmitHelperWithArg(p, rxOffset, pAllocator, (TADDR)pArgs, helperAddress);
        }

        END_DYNAMIC_HELPER_EMIT();
    }
}
#endif // FEATURE_STUBPRECODE_DYNAMIC_HELPERS
#endif // FEATURE_READYTORUN


#endif // #ifndef DACCESS_COMPILE
