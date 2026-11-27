#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
#
# Checks that executables only import functions Windows 2000 has.
#
#   check-imports.sh app.exe...
#       flags imports from a list of functions known to be newer than Windows 2000
#
#   WIN2K_SYSTEM32=/path/to/copied/system32 check-imports.sh app.exe...
#       exact check: every import must be exported by the real Windows 2000 DLLs
#       (copy C:\WINNT\system32\*.dll from the target machine or VM)

OBJDUMP=i686-w64-mingw32-objdump

# Functions MinGW-w64, libstdc++ or wx are known to import that arrived after Windows 2000
NEWER='AddVectoredExceptionHandler|RemoveVectoredExceptionHandler|GetModuleHandleEx[AW]|EncodePointer|DecodePointer|GetTickCount64|InitializeConditionVariable|SleepConditionVariable(CS|SRW)|WakeConditionVariable|WakeAllConditionVariable|InitializeSRWLock|(Acquire|Release|TryAcquire)SRWLock(Exclusive|Shared)|GetNativeSystemInfo|IsWow64Process|GetLogicalProcessorInformation|InitOnceExecuteOnce|Fls(Alloc|Free|GetValue|SetValue)|CreateSymbolicLink[AW]|GetFinalPathNameByHandle[AW]|GetFileInformationByHandleEx|SetFileInformationByHandle|GetProcessId|GetThreadId|AttachConsole|GetConsoleWindow|SetDllDirectory[AW]|RtlCaptureContext|SetThreadStackGuarantee|CreateWaitableTimerEx[AW]|SetWaitableTimerEx|GetErrorMode|GetSystemTimePreciseAsFileTime|SetThreadDescription|_fseeki64|_ftelli64|_aligned_malloc|_aligned_free|_wfopen_s|_get_output_format|_set_output_format|_lock_file|_unlock_file|___lc_codepage_func|__lc_codepage|_create_locale|_free_locale'

imports() { # exe -> "DLL function" lines
    $OBJDUMP -p "$1" | awk '/DLL Name:/{dll=toupper($3)} /^\t[0-9a-f]+\t +[0-9]+ +[A-Za-z_]/{print dll" "$3}'
}

status=0
for exe in "$@"; do
    list=$(imports "$exe")
    echo "$(basename "$exe"): $(echo "$list" | wc -l) imports from $(echo "$list" | cut -d' ' -f1 | sort -u | tr '\n' ' ')"
    if [ -n "$WIN2K_SYSTEM32" ]; then
        missing=""
        for dll in $(echo "$list" | cut -d' ' -f1 | sort -u); do
            dllfile=$(ls "$WIN2K_SYSTEM32" | grep -ix "$dll" | head -1)
            if [ -z "$dllfile" ]; then
                missing="$missing\n  $dll (whole DLL missing)"
                continue
            fi
            exports=$($OBJDUMP -p "$WIN2K_SYSTEM32/$dllfile" | awk '/\[Ordinal\/Name Pointer\] Table/{t=1;next} t&&/^\t\[/{print $NF} t&&/^$/{t=0}')
            for fn in $(echo "$list" | awk -v d="$dll" '$1==d{print $2}'); do
                echo "$exports" | grep -qx "$fn" || missing="$missing\n  $dll $fn"
            done
        done
    else
        missing=$(echo "$list" | grep -E " ($NEWER)\$" | sed 's/^/  /')
    fi
    if [ -n "$missing" ]; then
        echo "  NOT AVAILABLE ON WINDOWS 2000:"
        printf "%b\n" "$missing" | grep -v '^$'
        status=1
    else
        echo "  ok"
    fi
done
exit $status
