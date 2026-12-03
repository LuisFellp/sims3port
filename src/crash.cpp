// SPDX-License-Identifier: GPL-2.0-or-later
// Host crash report: on an unhandled exception, print the exception, the faulting host stack with
// symbols (dbghelp + the RelWithDebInfo PDB) and the guest CPU state, then exit.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <cstring>

#include "emu.h"

#pragma comment(lib, "dbghelp.lib")

namespace s3e {

namespace {
Emu* g_emu = nullptr;

void PrintFrame(HANDLE proc, DWORD64 addr) {
    char buf[sizeof(SYMBOL_INFO) + 256] = {};
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    DWORD64 disp = 0;
    IMAGEHLP_LINE64 line{};
    line.SizeOfStruct = sizeof line;
    DWORD ldisp = 0;
    char mod[MAX_PATH] = "?";
    HMODULE hm = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(addr), &hm))
        GetModuleFileNameA(hm, mod, sizeof mod);
    const char* base = std::strrchr(mod, '\\');
    base = base ? base + 1 : mod;
    if (SymFromAddr(proc, addr, &disp, sym)) {
        if (SymGetLineFromAddr64(proc, addr, &ldisp, &line))
            std::fprintf(stderr, "  %016llx %s!%s+0x%llx  (%s:%lu)\n", addr, base, sym->Name, disp, line.FileName,
                         line.LineNumber);
        else
            std::fprintf(stderr, "  %016llx %s!%s+0x%llx\n", addr, base, sym->Name, disp);
    } else {
        std::fprintf(stderr, "  %016llx %s\n", addr, base);
    }
}

LONG WINAPI OnCrash(EXCEPTION_POINTERS* ep) {
    static volatile LONG once = 0;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_EXECUTE_HANDLER;
    const EXCEPTION_RECORD* er = ep->ExceptionRecord;
    std::fprintf(stderr, "\n[E][crash] host exception 0x%08lx at %p", er->ExceptionCode, er->ExceptionAddress);
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        std::fprintf(stderr, " (%s 0x%llx)", er->ExceptionInformation[0] ? "write" : "read",
                     static_cast<unsigned long long>(er->ExceptionInformation[1]));
    std::fprintf(stderr, "\n");
    HANDLE proc = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(proc, nullptr, TRUE);
    CONTEXT ctx = *ep->ContextRecord;
    STACKFRAME64 sf{};
    sf.AddrPC.Offset = ctx.Rip;
    sf.AddrPC.Mode = AddrModeFlat;
    sf.AddrFrame.Offset = ctx.Rbp;
    sf.AddrFrame.Mode = AddrModeFlat;
    sf.AddrStack.Offset = ctx.Rsp;
    sf.AddrStack.Mode = AddrModeFlat;
    std::fprintf(stderr, "[E][crash] host stack:\n");
    for (int i = 0; i < 40; ++i) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, GetCurrentThread(), &sf, &ctx, nullptr,
                         SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
            !sf.AddrPC.Offset)
            break;
        PrintFrame(proc, sf.AddrPC.Offset);
    }
    if (g_emu) g_emu->DumpState("crash");
    std::fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
}  // namespace

void InstallCrashHandler(Emu* emu) {
    g_emu = emu;
    SetUnhandledExceptionFilter(OnCrash);
}

}  // namespace s3e
