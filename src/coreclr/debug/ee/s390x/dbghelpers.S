// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "asmconstants.h"
#include "unixasmmacros.inc"

//
// hijacking stub used to perform a func-eval, see Debugger::FuncEvalSetup() for use.
//
// on entry:
//   r2  : pointer to DebuggerEval object
//

// @dbgtodo- once we port Funceval, use the ExceptionHijack stub instead of this func-eval stub.
NESTED_ENTRY FuncEvalHijack, _TEXT, UnhandledExceptionHandlerUnix
        // NOTE: FuncEvalHijackPersonalityRoutine is dependent on the stack layout so if
        //       you change the prolog you will also need to update the personality routine.

        // push arg to the stack so our personality routine can find it
        // push r14 to get good stacktrace in debugger
        stg     %r14, 112(%r15)
        .cfi_offset 14, -48
        PROLOG_STACK_ALLOC 168
        stg     %r2, 160(%r15)

        // FuncEvalHijackWorker returns the address we should jump to.
        brasl   %r14, EXTERNAL_C_FUNC(FuncEvalHijackWorker)

        EPILOG_STACK_FREE 168
        lg      %r14, 112(%r15)
        .cfi_restore 14
        EPILOG_BRANCH_REG %r2
NESTED_END FuncEvalHijack, _TEXT

// This is the general purpose hijacking stub. The DacDbi Hijack primitive will
// set up the stack and then set the IP here, and so this just makes the call.
NESTED_ENTRY ExceptionHijack, _TEXT, UnhandledExceptionHandlerUnix
        // make the call
        brasl   %r14, EXTERNAL_C_FUNC(ExceptionHijackWorker)

        // effective NOP to terminate unwind  ???
        nopr

        // *** should never get here ***
        EMIT_BREAKPOINT
// exported label so the debugger knows where the end of this function is
NESTED_END ExceptionHijack, _TEXT
