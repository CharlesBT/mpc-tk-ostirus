#pragma once

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifndef MEM_COALESCE_PLACEHOLDERS
#define MEM_COALESCE_PLACEHOLDERS 0x00000001
#define MEM_PRESERVE_PLACEHOLDER 0x00000002
#define MEM_REPLACE_PLACEHOLDER 0x00004000
#define MEM_RESERVE_PLACEHOLDER 0x00040000

// Gearmulator resolves these functions dynamically from kernelbase.dll.
struct MEM_EXTENDED_PARAMETER;
extern "C" PVOID WINAPI VirtualAlloc2(HANDLE, PVOID, SIZE_T, ULONG, ULONG,
                                      MEM_EXTENDED_PARAMETER*, ULONG);
extern "C" PVOID WINAPI MapViewOfFile3(HANDLE, HANDLE, PVOID, ULONG64, SIZE_T,
                                       ULONG, ULONG, MEM_EXTENDED_PARAMETER*, ULONG);
#endif
