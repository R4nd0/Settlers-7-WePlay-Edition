"""Read-only instruction-pointer and module sample of the owned x86 bot-lab client."""
import ctypes as C
from ctypes import wintypes as W
import struct


class Module(C.Structure):
    _fields_ = [('base', W.LPVOID), ('size', W.DWORD), ('entry', W.LPVOID)]


def cpu_ticks(owned):
    kernel = C.WinDLL('kernel32', use_last_error=True)
    expression = C.POINTER(W.FILETIME)
    kernel.GetProcessTimes.argtypes = [W.HANDLE, expression, expression, expression, expression]
    times = [W.FILETIME() for _ in range(4)]
    if not kernel.GetProcessTimes(owned.child.process, *(C.byref(value) for value in times)):
        raise C.WinError(C.get_last_error())
    return sum((value.dwHighDateTime << 32) | value.dwLowDateTime for value in times[2:])


def sample(owned):
    owned.owned()
    kernel = C.WinDLL('kernel32', use_last_error=True)
    psapi = C.WinDLL('psapi', use_last_error=True)
    kernel.SuspendThread.argtypes = kernel.ResumeThread.argtypes = [W.HANDLE]
    kernel.SuspendThread.restype = kernel.ResumeThread.restype = W.DWORD
    kernel.Wow64GetThreadContext.argtypes = [W.HANDLE, W.LPVOID]
    pointer = C.create_string_buffer(716)
    struct.pack_into('<I', pointer, 0, 0x10001)  # WOW64_CONTEXT_CONTROL
    thread = owned.child.thread
    if kernel.SuspendThread(thread) == 0xffffffff:
        raise C.WinError(C.get_last_error())
    try:
        if not kernel.Wow64GetThreadContext(thread, pointer):
            raise C.WinError(C.get_last_error())
    finally:
        if kernel.ResumeThread(thread) == 0xffffffff:
            raise C.WinError(C.get_last_error())
    ip = struct.unpack_from('<I', pointer, 184)[0]
    modules = (W.HMODULE * 256)()
    size = W.DWORD()
    psapi.EnumProcessModulesEx.argtypes = [W.HANDLE, C.POINTER(W.HMODULE), W.DWORD, C.POINTER(W.DWORD), W.DWORD]
    psapi.GetModuleInformation.argtypes = [W.HANDLE, W.HMODULE, C.POINTER(Module), W.DWORD]
    psapi.GetModuleBaseNameW.argtypes = [W.HANDLE, W.HMODULE, W.LPWSTR, W.DWORD]
    process = owned.child.process
    if not psapi.EnumProcessModulesEx(process, modules, C.sizeof(modules), C.byref(size), 1) or size.value > C.sizeof(modules):
        return {'ip': f'0x{ip:08x}', 'module_query_error': C.get_last_error()}
    for handle in modules[:size.value // C.sizeof(W.HMODULE)]:
        module = Module()
        if psapi.GetModuleInformation(process, handle, C.byref(module), C.sizeof(module)) and module.base <= ip < module.base + module.size:
            name = C.create_unicode_buffer(260)
            psapi.GetModuleBaseNameW(process, handle, name, len(name))
            return {'module': name.value, 'offset': f'0x{ip-module.base:x}'}
    return {'ip': f'0x{ip:08x}'}
