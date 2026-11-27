/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-CLA-applies
 *
 * MuseScore
 * Music Composition & Notation
 *
 * Copyright (C) 2026 MuseScore Limited and others
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

//! Windows 2000 compatibility for the MinGW-w64 runtime.
//!
//! Windows refuses to start a program that imports a function its DLLs don't
//! export. The MinGW-w64 runtime imports a few that appeared in Windows XP:
//! - winpthreads (behind std::thread / std::mutex): AddVectoredExceptionHandler,
//!   RemoveVectoredExceptionHandler (kernel32.dll)
//! - libstdc++'s C++17 aligned operator new / delete: _aligned_malloc,
//!   _aligned_free (msvcrt.dll; Windows 2000's msvcrt.dll predates them)
//!
//! This file defines those import table pointers (__imp_...) itself, so the
//! linker takes these instead of real imports. The kernel32 ones look the real
//! function up at run time and report "not available" where it's missing; the
//! msvcrt ones are implemented here on malloc/free.
//!
//! Link this file into every Windows 2000 executable, as an object (not from
//! a static library, where nothing would pull it in).
//! check-imports.sh verifies the result.

#ifdef _WIN32

#include <windows.h>

#include <cerrno>
#include <cstdint>
#include <cstdlib>

namespace {
// Declared here: <windows.h> only declares XP functions for _WIN32_WINNT >= 0x0501
using VectoredHandler = LONG(WINAPI*)(EXCEPTION_POINTERS*);
using AddVectoredHandlerFn = PVOID(WINAPI*)(ULONG, VectoredHandler);
using RemoveVectoredHandlerFn = ULONG(WINAPI*)(PVOID);

FARPROC kernel32Function(const char* name)
{
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    return kernel32 ? GetProcAddress(kernel32, name) : nullptr;
}

PVOID WINAPI addVectoredExceptionHandler(ULONG first, VectoredHandler handler)
{
    static const auto real = reinterpret_cast<AddVectoredHandlerFn>(kernel32Function("AddVectoredExceptionHandler"));
    return real ? real(first, handler) : nullptr;
}

ULONG WINAPI removeVectoredExceptionHandler(PVOID handle)
{
    static const auto real = reinterpret_cast<RemoveVectoredHandlerFn>(kernel32Function("RemoveVectoredExceptionHandler"));
    return real && handle ? real(handle) : 0;
}

// Over-allocates with malloc and keeps the original pointer just before the
// aligned block. Every caller goes through these (none can reach msvcrt's),
// so blocks are always freed by the matching function.
void* __cdecl alignedMalloc(size_t size, size_t alignment)
{
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
        errno = EINVAL;
        return nullptr;
    }
    if (alignment < sizeof(void*)) {
        alignment = sizeof(void*);
    }
    if (size > SIZE_MAX - alignment - sizeof(void*)) {
        errno = ENOMEM;
        return nullptr;
    }
    void* raw = std::malloc(size + alignment - 1 + sizeof(void*));
    if (!raw) {
        return nullptr;
    }
    const uintptr_t start = reinterpret_cast<uintptr_t>(raw) + sizeof(void*);
    void** aligned = reinterpret_cast<void**>((start + alignment - 1) & ~(uintptr_t(alignment) - 1));
    aligned[-1] = raw;
    return aligned;
}

void __cdecl alignedFree(void* block)
{
    if (block) {
        std::free(static_cast<void**>(block)[-1]);
    }
}
}

// The symbol names are those of the import pointers in libkernel32.a (i686
// stdcall: _Name@bytes) and libmsvcrt.a (cdecl: _name)
extern "C" {
void* win2kImpAddVectoredExceptionHandler __asm__("__imp__AddVectoredExceptionHandler@8")
    = reinterpret_cast<void*>(&addVectoredExceptionHandler);
void* win2kImpRemoveVectoredExceptionHandler __asm__("__imp__RemoveVectoredExceptionHandler@4")
    = reinterpret_cast<void*>(&removeVectoredExceptionHandler);
void* win2kImpAlignedMalloc __asm__("__imp___aligned_malloc") = reinterpret_cast<void*>(&alignedMalloc);
void* win2kImpAlignedFree __asm__("__imp___aligned_free") = reinterpret_cast<void*>(&alignedFree);
}

#endif
