// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#ifndef TARGET_S390X
#error Should only include "cGenCpu.h" for S390X builds
#endif

#ifndef __cgencpu_h__
#define __cgencpu_h__

#define INSTRFMT_K64
#include <stublink.h>
#include <minipal/instructioncache.h>

// Register conventions (z/Architecture ELF ABI):
//   r0        volatile; hidden argument of stubs (MethodDesc, secret stub parameter, VSD indirection cell)
//   r1        volatile; scratch and branch register of stubs
//   r2 - r6   integer arguments (r2 is also the return value); r6 is callee-saved
//   r7 - r13  callee-saved; r11 is the frame pointer
//   r14       return address
//   r15       stack pointer
//   f0,f2,f4,f6  floating point arguments (f0 is also the return value)
//   f8 - f15  callee-saved
//
// Every caller provides a 160 byte register save area at 0(%r15) that is owned by the callee.
// The slot of rN is at N * 8 and the slots of f0, f2, f4, f6 are at 128 - 152. Stack arguments
// start at 160(%r15).

#define ENUM_CALLEE_SAVED_REGISTERS() \
    CALLEE_SAVED_REGISTER(R6) \
    CALLEE_SAVED_REGISTER(R7) \
    CALLEE_SAVED_REGISTER(R8) \
    CALLEE_SAVED_REGISTER(R9) \
    CALLEE_SAVED_REGISTER(R10) \
    CALLEE_SAVED_REGISTER(R11) \
    CALLEE_SAVED_REGISTER(R12) \
    CALLEE_SAVED_REGISTER(R13) \
    CALLEE_SAVED_REGISTER(R14)

#define ENUM_FP_CALLEE_SAVED_REGISTERS() \
    CALLEE_SAVED_REGISTER(F8) \
    CALLEE_SAVED_REGISTER(F9) \
    CALLEE_SAVED_REGISTER(F10) \
    CALLEE_SAVED_REGISTER(F11) \
    CALLEE_SAVED_REGISTER(F12) \
    CALLEE_SAVED_REGISTER(F13) \
    CALLEE_SAVED_REGISTER(F14) \
    CALLEE_SAVED_REGISTER(F15)

class ComCallMethodDesc;

extern PCODE GetPreStubEntryPoint();

#define STACK_ALIGN_SIZE                        8

#define JUMP_ALLOCATE_SIZE                      24  // # bytes to allocate for a jump instruction
#define BACK_TO_BACK_JUMP_ALLOCATE_SIZE         24  // # bytes to allocate for a back to back jump instruction

#define HAS_PINVOKE_IMPORT_PRECODE              1

#define HAS_FIXUP_PRECODE                       1

// ThisPtrRetBufPrecode one is necessary for closed delegates over static methods with return buffer
#define HAS_THISPTR_RETBUF_PRECODE              1

#define CODE_SIZE_ALIGN                         8
#define CACHE_LINE_SIZE                         256
#define LOG2SLOT                                LOG2_PTRSIZE

// Aggregates are always returned through a hidden return buffer.
#define ENREGISTERED_RETURNTYPE_MAXSIZE         8
#define ENREGISTERED_RETURNTYPE_INTEGER_MAXSIZE 8
// Aggregates of size 1, 2, 4 and 8 are passed in a register, all others by reference.
#define ENREGISTERED_PARAMTYPE_MAXSIZE          8

#define HAS_FLOAT_ARGUMENT_REGISTERS            1   // Calling convention has separate floating-point argument registers

#define FLOAT_REGISTER_SIZE 8 // each register in FloatArgumentRegisters is 8 bytes.

// Given a return address retrieved during stackwalk,
// this is the offset by which it should be decremented to arrive at the callsite.
// The shortest call instruction (basr) is 2 bytes.
#define STACKWALK_CONTROLPC_ADJUST_OFFSET 2

//**********************************************************************
// Parameter size
//**********************************************************************

inline unsigned StackElemSize(unsigned parmSize, bool isValueType, bool isFloatHfa)
{
    const unsigned stackSlotSize = 8;
    return ALIGN_UP(parmSize, stackSlotSize);
}

//**********************************************************************
// Frames
//**********************************************************************

//--------------------------------------------------------------------
// This represents the callee saved (non-volatile) integer registers saved as
// of a FramedMethodFrame.
//--------------------------------------------------------------------
typedef DPTR(struct CalleeSavedRegisters) PTR_CalleeSavedRegisters;
struct CalleeSavedRegisters {
    INT64 r6, r7, r8, r9, r10, r11, r12, r13;
    INT64 r14; // return address
};

//--------------------------------------------------------------------
// This represents the arguments that are stored in volatile integer registers.
// r6 is both an argument and a callee-saved register. It is saved separately in
// CalleeSavedRegisters and ArgumentRegisters so that the caller's value and the
// argument are never reported to the GC through the same slot.
//--------------------------------------------------------------------
#define NUM_ARGUMENT_REGISTERS 5
typedef DPTR(struct ArgumentRegisters) PTR_ArgumentRegisters;
struct ArgumentRegisters {
    INT64 r[NUM_ARGUMENT_REGISTERS]; // r2 ... r6
};

#define ARGUMENTREGISTERS_SIZE sizeof(ArgumentRegisters)

//--------------------------------------------------------------------
// This represents the floating point argument registers which are saved
// as part of the NegInfo for a FramedMethodFrame. Note that these
// might not be saved by all stubs: typically only those that call into
// C++ helpers will need to preserve the values in these volatile
// registers.
//--------------------------------------------------------------------
#define NUM_FLOAT_ARGUMENT_REGISTERS 4
typedef DPTR(struct FloatArgumentRegisters) PTR_FloatArgumentRegisters;
struct FloatArgumentRegisters {
    double  f[NUM_FLOAT_ARGUMENT_REGISTERS];  // f0, f2, f4, f6
};

//**********************************************************************
// Profiling
//**********************************************************************

#ifdef PROFILING_SUPPORTED

struct PROFILE_PLATFORM_SPECIFIC_DATA
{
    void*                  Fp;
    void*                  Pc;
    ArgumentRegisters      argumentRegisters;
    FunctionID             functionId;
    FloatArgumentRegisters floatArgumentRegisters;
    void*                  probeSp;
    void*                  profiledSp;
    void*                  hiddenArg;
    UINT64                 flags;
};
#endif  // PROFILING_SUPPORTED

//**********************************************************************
// Exception handling
//**********************************************************************

inline PCODE GetIP(const T_CONTEXT * context) {
    LIMITED_METHOD_DAC_CONTRACT;
    return context->PSWAddr;
}

inline void SetIP(T_CONTEXT *context, PCODE ip) {
    LIMITED_METHOD_DAC_CONTRACT;
    context->PSWAddr = ip;
}

inline TADDR GetSP(const T_CONTEXT * context) {
    LIMITED_METHOD_DAC_CONTRACT;
    return TADDR(context->R15);
}

inline TADDR GetRA(const T_CONTEXT * context) {
    LIMITED_METHOD_DAC_CONTRACT;
    return context->R14;
}

inline void SetRA( T_CONTEXT * context, TADDR ip) {
    LIMITED_METHOD_DAC_CONTRACT;
    context->R14 = ip;
}

inline TADDR GetReg(T_CONTEXT * context, int Regnum)
{
    LIMITED_METHOD_DAC_CONTRACT;
    _ASSERTE(Regnum >= 0 && Regnum < 16);
    return (TADDR)context->Gpr[Regnum];
}

inline void SetReg(T_CONTEXT * context, int Regnum, PCODE RegContent)
{
    LIMITED_METHOD_DAC_CONTRACT;
    _ASSERTE(Regnum >= 0 && Regnum < 16);
    context->Gpr[Regnum] = RegContent;
}

extern "C" void* GetCurrentSP();

inline void SetSP(T_CONTEXT *context, TADDR sp) {
    LIMITED_METHOD_DAC_CONTRACT;
    context->R15 = DWORD64(sp);
}

inline void SetFP(T_CONTEXT *context, TADDR fp) {
    LIMITED_METHOD_DAC_CONTRACT;
    context->R11 = DWORD64(fp);
}

inline TADDR GetFP(const T_CONTEXT * context)
{
    LIMITED_METHOD_DAC_CONTRACT;
    return (TADDR)(context->R11);
}

inline void SetFirstArgReg(T_CONTEXT *context, TADDR value)
{
    LIMITED_METHOD_DAC_CONTRACT;
    context->R2 = DWORD64(value);
}

inline TADDR GetFirstArgReg(T_CONTEXT *context)
{
    LIMITED_METHOD_DAC_CONTRACT;
    return (TADDR)(context->R2);
}

inline void SetSecondArgReg(T_CONTEXT *context, TADDR value)
{
    LIMITED_METHOD_DAC_CONTRACT;
    context->R3 = DWORD64(value);
}

inline TADDR GetSecondArgReg(T_CONTEXT *context)
{
    LIMITED_METHOD_DAC_CONTRACT;
    return (TADDR)(context->R3);
}

inline TADDR GetMem(PCODE address, SIZE_T size, bool signExtend)
{
    TADDR mem;
    LIMITED_METHOD_DAC_CONTRACT;
    EX_TRY
    {
        switch (size)
        {
        case 4:
            if (signExtend)
                mem = *(int32_t*)address;
            else
                mem = *(uint32_t*)address;
            break;
        case 8:
            mem = *(uint64_t*)address;
            break;
        default:
            UNREACHABLE();
        }
    }
    EX_CATCH
    {
        mem = (TADDR)NULL;
        _ASSERTE(!"Memory read within jitted Code Failed, this should not happen!!!!");
    }
    EX_END_CATCH
    return mem;
}

inline void ClrFlushInstructionCache(LPCVOID pCodeAddr, size_t sizeOfCode, bool hasCodeExecutedBefore = false)
{
    minipal_flush_instruction_cache(pCodeAddr, sizeOfCode);
}

//------------------------------------------------------------------------
inline void emitBackToBackJump(LPBYTE pBufferRX, LPBYTE pBufferRW, LPVOID target)
{
    LIMITED_METHOD_CONTRACT;
    BYTE* pCode = (BYTE*)pBufferRW;

    // We require 8-byte alignment so the data slot is aligned properly
    _ASSERTE(((UINT_PTR)pCode & 7) == 0);

    // The stub sits between a call and its target, so it may only use r1, which carries
    // nothing across a call.
    //
    // larl  %r1, 16       ; c0 10 00 00 00 08
    // lg    %r1, 0(%r1)   ; e3 10 10 00 00 04
    // br    %r1           ; 07 f1
    // nopr                ; 07 00
    // .quad target

    static const BYTE code[16] = {
        0xc0, 0x10, 0x00, 0x00, 0x00, 0x08,
        0xe3, 0x10, 0x10, 0x00, 0x00, 0x04,
        0x07, 0xf1,
        0x07, 0x00,
    };
    memcpy(pCode, code, sizeof(code));

    // Ensure that the updated instructions get updated in the I-Cache
    ClrFlushInstructionCache(pBufferRX, 16);

    *((LPVOID *)(pCode + 16)) = target;   // 64-bit target address
}

//------------------------------------------------------------------------
//  Given the same pBuffer that was used by emitBackToBackJump this method
//  decodes the instructions and returns the jump target
inline PCODE decodeBackToBackJump(PCODE pCode)
{
    LIMITED_METHOD_CONTRACT;

    TADDR pInstr = PCODEToPINSTR(pCode);

    return *dac_cast<PTR_PCODE>(pInstr + 16);
}

//----------------------------------------------------------------------

struct IntReg
{
    int reg;
    IntReg(int reg):reg(reg)
    {
        _ASSERTE(0 <= reg && reg < 16);
    }

    operator int () { return reg; }
    operator int () const { return reg; }
    int operator == (IntReg other) { return reg == other.reg; }
    int operator != (IntReg other) { return reg != other.reg; }
    WORD Mask() const { return 1 << reg; }
};

const IntReg RegSp  = IntReg(15);
const IntReg RegFp  = IntReg(11);
const IntReg RegRa  = IntReg(14);

#define GetEEFuncEntryPoint(pfn) GFN_TADDR(pfn)

class StubLinkerCPU : public StubLinker
{
public:
    static void Init();
    static bool isValidSimm16(INT64 value) {
        return -(((INT64)1) << 15) <= value && value < (((INT64)1) << 15);
    }
    static bool isValidSimm20(INT64 value) {
        return -(((INT64)1) << 19) <= value && value < (((INT64)1) << 19);
    }
    static bool isValidSimm32(INT64 value) {
        return -(((INT64)1) << 31) <= value && value < (((INT64)1) << 31);
    }
    void EmitCallManagedMethod(MethodDesc *pMD, BOOL fTailCall);
    void EmitCallLabel(CodeLabel *target, BOOL fTailCall, BOOL fIndirect);

    void EmitShuffleThunk(struct ShuffleEntry *pShuffleEntryArray);

    void EmitComputedInstantiatingMethodStub(MethodDesc* pSharedMD, struct ShuffleEntry *pShuffleEntryArray, void* extraArg);

    void EmitMovConstant(IntReg target, UINT64 constant);
    void EmitJumpRegister(IntReg regTarget);
    void EmitMovReg(IntReg dest, IntReg source);

    void EmitAddImm(IntReg Xd, IntReg Xn, int value);

    void EmitLoad(IntReg dest, IntReg srcAddr, int offset = 0);

    void EmitStore(IntReg src, IntReg destAddr, int offset = 0);
};


// preferred alignment for data
#define DATA_ALIGNMENT 8

// Saved by OnHijackTripThread. The layout matches the stack layout of the stub.
struct HijackArgs
{
    DWORD64 R6, R7, R8, R9, R10, R11, R12, R13;
    union
    {
        DWORD64 R14;
        size_t ReturnAddress;
    };
    union
    {
        DWORD64 R2;
        size_t ReturnValue[1];
    };
    union
    {
        DWORD64 R3;
        size_t AsyncRet;
    };
    union
    {
        DWORD64 F0;
        size_t FPReturnValue[1];
    };
};

#endif // __cgencpu_h__
