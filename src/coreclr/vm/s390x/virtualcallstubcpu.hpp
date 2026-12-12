// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.
//
// VirtualCallStubCpu.hpp
//
#ifndef _VIRTUAL_CALL_STUB_S390X_H
#define _VIRTUAL_CALL_STUB_S390X_H

// Conventions of the virtual stub dispatch on s390x:
//
// - The caller passes the address of the indirection cell (and the flags in the low bits) in r0.
// - r0 and r1 are the only volatile registers that do not carry arguments, so the stubs spill r11 - r13
//   to their slots in the register save area of the caller when they need more registers.
// - ResolveWorkerChainLookupAsmStub and ResolveWorkerAsmStub receive the dispatch token at 8(%r15) and
//   the ResolveCacheElem at 0(%r15) in the register save area of the caller.

// The dispatch and resolve stubs start with "lg %r1,0(%r2)", which faults on a null this pointer.
#define DISPATCH_STUB_FIRST_DWORD 0xe3102000
#define RESOLVE_STUB_FIRST_DWORD 0xe3102000
#define VTABLECALL_STUB_FIRST_DWORD 0xe3102000

#define LOOKUP_STUB_FIRST_DWORD 0xc0100000

#define USES_LOOKUP_STUBS   1

namespace S390xStubEmitter
{
    inline BYTE* Emit(BYTE* p, std::initializer_list<BYTE> bytes)
    {
        for (BYTE b : bytes)
            *p++ = b;
        return p;
    }

    // RXY-a format: op1 r1x2 b2dl dl dh op2
    inline BYTE* EmitRXY(BYTE* p, BYTE op1, BYTE op2, int r1, int x2, int b2, int disp)
    {
        _ASSERTE((-0x80000 <= disp) && (disp < 0x80000));
        return Emit(p, { op1, (BYTE)((r1 << 4) | x2), (BYTE)((b2 << 4) | ((disp >> 8) & 0xf)), (BYTE)disp, (BYTE)(disp >> 12), op2 });
    }

    // RIL-b format: op1 r1op2 i32, the immediate is the offset from the instruction in halfwords
    inline BYTE* EmitRIL(BYTE* p, BYTE op1, BYTE op2, int r1, INT32 halfwords)
    {
        return Emit(p, { op1, (BYTE)((r1 << 4) | op2), (BYTE)(halfwords >> 24), (BYTE)(halfwords >> 16), (BYTE)(halfwords >> 8), (BYTE)halfwords });
    }

    // RI-c format (brc): op1 m1op2 i16, the immediate is the offset from the instruction in halfwords
    inline BYTE* EmitBRC(BYTE* p, int mask, int halfwords)
    {
        _ASSERTE((-0x8000 <= halfwords) && (halfwords < 0x8000));
        return Emit(p, { 0xa7, (BYTE)((mask << 4) | 0x4), (BYTE)(halfwords >> 8), (BYTE)halfwords });
    }

    inline BYTE* EmitLG(BYTE* p, int r1, int b2, int disp)  { return EmitRXY(p, 0xe3, 0x04, r1, 0, b2, disp); }
    inline BYTE* EmitSTG(BYTE* p, int r1, int b2, int disp) { return EmitRXY(p, 0xe3, 0x24, r1, 0, b2, disp); }
    inline BYTE* EmitBR(BYTE* p, int r2)                    { return Emit(p, { 0x07, (BYTE)(0xf0 | r2) }); }
    inline BYTE* EmitNOPR(BYTE* p)                          { return Emit(p, { 0x07, 0x00 }); }

    // stmg/lmg %r11,%r13,88(%r15): the save area slots of r11 - r13
    inline BYTE* EmitSaveR11R13(BYTE* p)    { return Emit(p, { 0xeb, 0xbd, 0xf0, 0x58, 0x00, 0x24 }); }
    inline BYTE* EmitRestoreR11R13(BYTE* p) { return Emit(p, { 0xeb, 0xbd, 0xf0, 0x58, 0x00, 0x04 }); }
}

struct LookupStub
{
    inline PCODE entryPoint() { LIMITED_METHOD_CONTRACT; return (PCODE)&_entryPoint[0]; }
    inline size_t token() { LIMITED_METHOD_CONTRACT; return _token; }
    inline size_t size() { LIMITED_METHOD_CONTRACT; return sizeof(LookupStub); }
private :
    friend struct LookupHolder;

    BYTE _entryPoint[24];
    PCODE _resolveWorkerTarget;
    size_t _token;
};

struct LookupHolder
{
private:
    LookupStub _stub;
public:
    static void InitializeStatic() { }

    void  Initialize(LookupHolder* pLookupHolderRX, PCODE resolveWorkerTarget, size_t dispatchToken)
    {
        using namespace S390xStubEmitter;

        // larl  %r1,_resolveWorkerTarget
        // mvc   8(8,%r15),8(%r1)    ; dispatch token
        // lg    %r1,0(%r1)
        // br    %r1
        BYTE* p = _stub._entryPoint;
        p = EmitRIL(p, 0xc0, 0x0, 1, (INT32)(offsetof(LookupStub, _resolveWorkerTarget) / 2));
        p = Emit(p, { 0xd2, 0x07, 0xf0, 0x08, 0x10, 0x08 });
        p = EmitLG(p, 1, 1, 0);
        p = EmitBR(p, 1);
        p = EmitNOPR(p);
        p = EmitNOPR(p);
        _ASSERTE(p == _stub._entryPoint + sizeof(_stub._entryPoint));

        _stub._resolveWorkerTarget = resolveWorkerTarget;
        _stub._token               = dispatchToken;
    }

    LookupStub*    stub()        { LIMITED_METHOD_CONTRACT; return &_stub; }
    static LookupHolder*  FromLookupEntry(PCODE lookupEntry)
    {
        return (LookupHolder*) ( lookupEntry - offsetof(LookupHolder, _stub) - offsetof(LookupStub, _entryPoint)  );
    }
};

struct DispatchStub
{
    inline PCODE entryPoint()         { LIMITED_METHOD_CONTRACT; return (PCODE)&_entryPoint[0]; }

    inline size_t expectedMT()  { LIMITED_METHOD_CONTRACT; return _expectedMT; }
    inline PCODE implTarget()  { LIMITED_METHOD_CONTRACT; return _implTarget; }

    inline TADDR implTargetSlot(EntryPointSlots::SlotType *slotTypeRef) const
    {
        LIMITED_METHOD_CONTRACT;
        _ASSERTE(slotTypeRef != nullptr);

        *slotTypeRef = EntryPointSlots::SlotType_Executable;
        return (TADDR)&_implTarget;
    }

    inline PCODE failTarget()  { LIMITED_METHOD_CONTRACT; return _failTarget; }
    inline size_t size()        { LIMITED_METHOD_CONTRACT; return sizeof(DispatchStub); }

private:
    friend struct DispatchHolder;

    BYTE _entryPoint[32];
    size_t  _expectedMT;
    PCODE _implTarget;
    PCODE _failTarget;
};

struct DispatchHolder
{
    static void InitializeStatic()
    {
        LIMITED_METHOD_CONTRACT;

        // Check that _implTarget is aligned in the DispatchHolder for backpatching
        static_assert(((offsetof(DispatchHolder, _stub) + offsetof(DispatchStub, _implTarget)) % sizeof(void *)) == 0);
    }

    void  Initialize(DispatchHolder* pDispatchHolderRX, PCODE implTarget, PCODE failTarget, size_t expectedMT)
    {
        using namespace S390xStubEmitter;

        //       lg    %r1,0(%r2)          ; MethodTable of the this pointer
        //       clgrl %r1,_expectedMT
        //       jne   fail
        //       lgrl  %r1,_implTarget
        //       br    %r1
        // fail: lgrl  %r1,_failTarget
        //       br    %r1
        BYTE* start = _stub._entryPoint;
        BYTE* p = start;
        p = EmitLG(p, 1, 2, 0);
        p = EmitRIL(p, 0xc6, 0xa, 1, (INT32)((offsetof(DispatchStub, _expectedMT) - (p - start)) / 2));
        p = EmitBRC(p, 7, (24 - (int)(p - start)) / 2);
        p = EmitRIL(p, 0xc4, 0x8, 1, (INT32)((offsetof(DispatchStub, _implTarget) - (p - start)) / 2));
        p = EmitBR(p, 1);
        _ASSERTE(p - start == 24);
        p = EmitRIL(p, 0xc4, 0x8, 1, (INT32)((offsetof(DispatchStub, _failTarget) - (p - start)) / 2));
        p = EmitBR(p, 1);
        _ASSERTE(p == start + sizeof(_stub._entryPoint));

        _stub._expectedMT = expectedMT;
        _stub._implTarget = implTarget;
        _stub._failTarget = failTarget;
    }

    DispatchStub* stub()      { LIMITED_METHOD_CONTRACT; return &_stub; }

    static DispatchHolder*  FromDispatchEntry(PCODE dispatchEntry)
    {
        LIMITED_METHOD_CONTRACT;
        DispatchHolder* dispatchHolder = (DispatchHolder*) ( dispatchEntry - offsetof(DispatchHolder, _stub) - offsetof(DispatchStub, _entryPoint) );
        return dispatchHolder;
    }

private:
    DispatchStub _stub;
};

struct ResolveStub
{
    inline PCODE failEntryPoint()            { LIMITED_METHOD_CONTRACT; return (PCODE)&_code[failEntryOffset]; }
    inline PCODE resolveEntryPoint()         { LIMITED_METHOD_CONTRACT; return (PCODE)&_code[0]; }
    inline PCODE slowEntryPoint()            { LIMITED_METHOD_CONTRACT; return (PCODE)&_code[slowEntryOffset]; }
    inline size_t  token()                   { LIMITED_METHOD_CONTRACT; return _token; }
    inline INT32*  pCounter()                { LIMITED_METHOD_CONTRACT; return _pCounter; }

    inline UINT32  hashedToken()             { LIMITED_METHOD_CONTRACT; return (UINT32)(_hashedToken >> LOG2_PTRSIZE); }
    inline size_t  cacheAddress()            { LIMITED_METHOD_CONTRACT; return _cacheAddress;   }
    inline size_t  size()                    { LIMITED_METHOD_CONTRACT; return sizeof(ResolveStub); }

private:
    friend struct ResolveHolder;
    constexpr static int slowPathOffset = 94;
    constexpr static int slowEntryOffset = 120;
    constexpr static int failEntryOffset = 146;
    constexpr static int codeSize = 200;

    BYTE    _code[codeSize];
    size_t  _hashedToken;
    size_t  _cacheAddress;           // lookupCache
    size_t  _token;
    PCODE   _resolveWorkerTarget;
    INT32*  _pCounter;
};

struct ResolveHolder
{
    static void  InitializeStatic() { }

    void Initialize(ResolveHolder* pResolveHolderRX,
                    PCODE resolveWorkerTarget, PCODE patcherTarget,
                    size_t dispatchToken, UINT32 hashedToken,
                    void * cacheAddr, INT32 * counterAddr)
    {
        using namespace S390xStubEmitter;

        BYTE* start = _stub._code;
        BYTE* p = start;

        constexpr int dataOffset = offsetof(ResolveStub, _hashedToken);
        constexpr int hashedTokenOfs = offsetof(ResolveStub, _hashedToken) - dataOffset;
        constexpr int cacheAddressOfs = offsetof(ResolveStub, _cacheAddress) - dataOffset;
        constexpr int tokenOfs = offsetof(ResolveStub, _token) - dataOffset;
        constexpr int resolveWorkerTargetOfs = offsetof(ResolveStub, _resolveWorkerTarget) - dataOffset;
        constexpr int counterOfs = offsetof(ResolveStub, _pCounter) - dataOffset;
        static_assert(dataOffset == ResolveStub::codeSize);

        auto larlData = [&](BYTE* p) { return EmitRIL(p, 0xc0, 0x0, 13, (dataOffset - (int)(p - start)) / 2); };
        auto branchTo = [&](BYTE* p, int mask, int target) { return EmitBRC(p, mask, (target - (int)(p - start)) / 2); };

        // ResolveStub._resolveEntryPoint(r2:Object*, r3-r6, r0:IndirectionCellAndFlags)
        // {
        //    MethodTable mt = r2.m_pMethTab;
        //    int i = ((mt + mt >> 12) ^ this._hashedToken) & _cacheMask
        //    ResolveCacheElem e = this._cacheAddress + i
        //    if (mt == e.pMT && this._token == e.token)
        //        (e.target)(r2, r3-r6);
        //    else
        //        ResolveWorkerChainLookupAsmStub(r2, r3-r6, r0:IndirectionCellAndFlags, 8(%r15):this._token, 0(%r15):e);
        // }

        p = EmitLG(p, 1, 2, 0);                                          // lg    %r1,0(%r2)
        p = EmitSaveR11R13(p);                                           // stmg  %r11,%r13,88(%r15)
        p = larlData(p);                                                 // larl  %r13,data
        p = Emit(p, { 0xeb, 0xc1, 0x00, 0x0c, 0x00, 0x0c });             // srlg  %r12,%r1,12
        p = Emit(p, { 0xb9, 0x08, 0x00, 0xc1 });                         // agr   %r12,%r1
        p = EmitRXY(p, 0xe3, 0x82, 12, 0, 13, hashedTokenOfs);           // xg    %r12,hashedToken(%r13)
        _ASSERTE(CALL_STUB_CACHE_MASK * sizeof(void*) == 0x7ff8);
        p = Emit(p, { 0xa7, 0xb9, 0x7f, 0xf8 });                         // lghi  %r11,0x7ff8
        p = Emit(p, { 0xb9, 0x80, 0x00, 0xcb });                         // ngr   %r12,%r11
        p = EmitRXY(p, 0xe3, 0x08, 12, 0, 13, cacheAddressOfs);          // ag    %r12,cacheAddress(%r13)
        p = EmitLG(p, 12, 12, 0);                                        // lg    %r12,0(%r12)
        p = EmitLG(p, 11, 13, tokenOfs);                                 // lg    %r11,token(%r13)
        p = EmitRXY(p, 0xe3, 0x20, 1, 0, 12, offsetof(ResolveCacheElem, pMT));   // cg    %r1,pMT(%r12)
        p = branchTo(p, 7, ResolveStub::slowPathOffset);                 // jne   slow
        p = EmitRXY(p, 0xe3, 0x20, 11, 0, 12, offsetof(ResolveCacheElem, token)); // cg    %r11,token(%r12)
        p = branchTo(p, 7, ResolveStub::slowPathOffset);                 // jne   slow
        p = EmitLG(p, 1, 12, offsetof(ResolveCacheElem, target));       // lg    %r1,target(%r12)
        p = EmitRestoreR11R13(p);                                        // lmg   %r11,%r13,88(%r15)
        p = EmitBR(p, 1);                                                // br    %r1

        // slow: r11 = token, r12 = cache element, r13 = data, r0 = indirection cell and flags
        _ASSERTE(p - start == ResolveStub::slowPathOffset);
        p = EmitSTG(p, 11, 15, 8);                                       // stg   %r11,8(%r15)
        p = EmitSTG(p, 12, 15, 0);                                       // stg   %r12,0(%r15)
        p = EmitLG(p, 1, 13, resolveWorkerTargetOfs);                    // lg    %r1,resolveWorkerTarget(%r13)
        p = EmitRestoreR11R13(p);                                        // lmg   %r11,%r13,88(%r15)
        p = EmitBR(p, 1);                                                // br    %r1

        // ResolveStub._slowEntryPoint(r2:Object*, r3-r6, r0:IndirectionCellAndFlags)
        _ASSERTE(p - start == ResolveStub::slowEntryOffset);
        p = EmitSaveR11R13(p);                                           // stmg  %r11,%r13,88(%r15)
        p = larlData(p);                                                 // larl  %r13,data
        p = EmitLG(p, 11, 13, tokenOfs);                                 // lg    %r11,token(%r13)
        p = Emit(p, { 0xa7, 0xc9, 0x00, 0x00 });                         // lghi  %r12,0 (no cache element)
        p = branchTo(p, 15, ResolveStub::slowPathOffset);                // j     slow

        // ResolveStub._failEntryPoint(r2:Object*, r3-r6, r0:IndirectionCellAndFlags)
        // {
        //     if (--*(this._pCounter) >= 0)
        //         return this._resolveEntryPoint(r2, r3-r6, r0);
        //     r0 |= SDF_ResolveBackPatch;
        //     return slow;
        // }
        _ASSERTE(p - start == ResolveStub::failEntryOffset);
        p = EmitSaveR11R13(p);                                           // stmg  %r11,%r13,88(%r15)
        p = larlData(p);                                                 // larl  %r13,data
        p = EmitLG(p, 12, 13, counterOfs);                               // lg    %r12,pCounter(%r13)
        p = Emit(p, { 0xeb, 0xff, 0xc0, 0x00, 0x00, 0x6a });             // asi   0(%r12),-1
        BYTE* pBranchToBackpatch = p;
        p += 4;                                                          // jl    backpatch
        p = EmitRestoreR11R13(p);                                        // lmg   %r11,%r13,88(%r15)
        p = branchTo(p, 15, 0);                                          // j     resolveEntry
        EmitBRC(pBranchToBackpatch, 4, (int)(p - pBranchToBackpatch) / 2);
        static_assert(SDF_ResolveBackPatch == 0x1);
        p = Emit(p, { 0xa5, 0x0b, 0x00, 0x01 });                         // oill  %r0,SDF_ResolveBackPatch
        p = EmitLG(p, 11, 13, tokenOfs);                                 // lg    %r11,token(%r13)
        p = branchTo(p, 15, ResolveStub::slowPathOffset);                // j     slow
        p = EmitNOPR(p);
        _ASSERTE(p == start + ResolveStub::codeSize);

        _stub._hashedToken         = (size_t)hashedToken << LOG2_PTRSIZE;
        _stub._cacheAddress        = (size_t) cacheAddr;
        _stub._token               = dispatchToken;
        _stub._resolveWorkerTarget = resolveWorkerTarget;
        _stub._pCounter            = counterAddr;

        _ASSERTE(resolveWorkerTarget == (PCODE)ResolveWorkerChainLookupAsmStub);
        _ASSERTE(patcherTarget == (PCODE)NULL);
    }

    ResolveStub* stub()      { LIMITED_METHOD_CONTRACT; return &_stub; }

    static ResolveHolder*  FromFailEntry(PCODE failEntry);
    static ResolveHolder*  FromResolveEntry(PCODE resolveEntry);
private:
    ResolveStub _stub;
};


/*VTableCallStub**************************************************************************************
These are jump stubs that perform a vtable-base virtual call. These stubs assume that an object is placed
in the first argument register (this pointer). From there, the stub extracts the MethodTable pointer, followed by the
vtable pointer, and finally jumps to the target method at a given slot in the vtable.
*/
struct VTableCallStub
{
    friend struct VTableCallHolder;

    inline size_t size()
    {
        LIMITED_METHOD_CONTRACT;
        return codeSize + sizeof(DWORD);
    }

    inline PCODE        entryPoint()        const { LIMITED_METHOD_CONTRACT;  return (PCODE)&_entryPoint[0]; }

    inline size_t token()
    {
        LIMITED_METHOD_CONTRACT;
        DWORD slot = *(DWORD*)(reinterpret_cast<BYTE*>(this) + codeSize);
        return DispatchToken::CreateDispatchToken(slot).To_SIZE_T();
    }

private:
    // lg %r1,0(%r2); lg %r1,ofs1(%r1); lg %r1,ofs2(%r1); br %r1
    constexpr static int codeSize = 20;

    BYTE    _entryPoint[0];         // See Initialize() for more details.
};

/* VTableCallHolders are the containers for VTableCallStubs, they provide for any alignment of
stubs as necessary.  */
struct VTableCallHolder
{
    void  Initialize(unsigned slot);

    VTableCallStub* stub() { LIMITED_METHOD_CONTRACT;  return reinterpret_cast<VTableCallStub *>(this); }

    static size_t GetHolderSize(unsigned slot)
    {
        STATIC_CONTRACT_WRAPPER;
        return VTableCallStub::codeSize + sizeof(DWORD);
    }

    static VTableCallHolder* FromVTableCallEntry(PCODE entry) { LIMITED_METHOD_CONTRACT; return (VTableCallHolder*)entry; }
};


#ifdef DECLARE_DATA

#ifndef DACCESS_COMPILE
ResolveHolder* ResolveHolder::FromFailEntry(PCODE failEntry)
{
    LIMITED_METHOD_CONTRACT;
    ResolveHolder* resolveHolder = (ResolveHolder*) ( failEntry - offsetof(ResolveHolder, _stub) - offsetof(ResolveStub, _code) - ResolveStub::failEntryOffset );
    return resolveHolder;
}

ResolveHolder* ResolveHolder::FromResolveEntry(PCODE resolveEntry)
{
    LIMITED_METHOD_CONTRACT;
    ResolveHolder* resolveHolder = (ResolveHolder*) ( resolveEntry - offsetof(ResolveHolder, _stub) - offsetof(ResolveStub, _code) );
    return resolveHolder;
}

void VTableCallHolder::Initialize(unsigned slot)
{
    using namespace S390xStubEmitter;

    unsigned offsetOfIndirection = MethodTable::GetVtableOffset() + MethodTable::GetIndexOfVtableIndirection(slot) * TARGET_POINTER_SIZE;
    unsigned offsetAfterIndirection = MethodTable::GetIndexAfterVtableIndirection(slot) * TARGET_POINTER_SIZE;

    VTableCallStub* pStub = stub();
    BYTE* p = (BYTE*)pStub->entryPoint();

    p = EmitLG(p, 1, 2, 0);                         // lg  %r1,0(%r2) : MethodTable pointer
    p = EmitLG(p, 1, 1, offsetOfIndirection);       // lg  %r1,offsetOfIndirection(%r1)
    p = EmitLG(p, 1, 1, offsetAfterIndirection);    // lg  %r1,offsetAfterIndirection(%r1)
    p = EmitBR(p, 1);                               // br  %r1

    // Store the slot value here for convenience. Not a real instruction (unreachable anyways)
    *(DWORD*)p = slot; p += sizeof(DWORD);

    _ASSERT(p == (BYTE*)stub()->entryPoint() + VTableCallHolder::GetHolderSize(slot));
    _ASSERT(stub()->size() == VTableCallHolder::GetHolderSize(slot));
}

#endif // DACCESS_COMPILE

#endif //DECLARE_DATA

#endif // _VIRTUAL_CALL_STUB_S390X_H
