"""As after a boot: nothing of the engine is in the file cache of Windows."""

import ctypes
from ctypes import wintypes


class Privilege(ctypes.Structure):
    _pack_ = 4
    _fields_ = [("count", wintypes.DWORD), ("luid", wintypes.LARGE_INTEGER), ("attributes", wintypes.DWORD)]


def empty_the_file_cache() -> list[str]:
    advapi, kernel, ntdll = ctypes.WinDLL("advapi32"), ctypes.WinDLL("kernel32"), ctypes.WinDLL("ntdll")
    kernel.GetCurrentProcess.restype = wintypes.HANDLE
    advapi.OpenProcessToken.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.POINTER(wintypes.HANDLE)]
    advapi.AdjustTokenPrivileges.argtypes = [wintypes.HANDLE, wintypes.BOOL, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p, ctypes.c_void_p]
    token = wintypes.HANDLE()
    advapi.OpenProcessToken(kernel.GetCurrentProcess(), 0x28, ctypes.byref(token))
    for name in ("SeProfileSingleProcessPrivilege", "SeIncreaseQuotaPrivilege"):
        privilege = Privilege(1, 0, 2)
        luid = wintypes.LARGE_INTEGER()
        advapi.LookupPrivilegeValueW(None, name, ctypes.byref(luid))
        privilege.luid = luid
        advapi.AdjustTokenPrivileges(token, False, ctypes.byref(privilege), 0, None, None)
    # Working sets, the modified list, the standby list.
    return [hex(ntdll.NtSetSystemInformation(80, ctypes.byref(ctypes.c_int(c)), 4) & 0xFFFFFFFF) for c in (2, 3, 4)]
