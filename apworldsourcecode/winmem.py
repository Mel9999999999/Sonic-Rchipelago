"""Lecture/écriture mémoire d'un process Windows avec ctypes (aucune dépendance externe).

Le jeu est en 32 bits : un Python 64 bits peut quand même lire/écrire (adresses < 4 Go).
"""
import ctypes
import os

_k32 = None


class _ProcEntry(ctypes.Structure):
    _fields_ = [("dwSize", ctypes.c_uint32), ("cntUsage", ctypes.c_uint32),
                ("th32ProcessID", ctypes.c_uint32), ("th32DefaultHeapID", ctypes.c_size_t),
                ("th32ModuleID", ctypes.c_uint32), ("cntThreads", ctypes.c_uint32),
                ("th32ParentProcessID", ctypes.c_uint32), ("pcPriClassBase", ctypes.c_int32),
                ("dwFlags", ctypes.c_uint32), ("szExeFile", ctypes.c_char * 260)]


class _ModEntry(ctypes.Structure):
    _fields_ = [("dwSize", ctypes.c_uint32), ("th32ModuleID", ctypes.c_uint32),
                ("th32ProcessID", ctypes.c_uint32), ("GlblcntUsage", ctypes.c_uint32),
                ("ProccntUsage", ctypes.c_uint32), ("modBaseAddr", ctypes.c_void_p),
                ("modBaseSize", ctypes.c_uint32), ("hModule", ctypes.c_void_p),
                ("szModule", ctypes.c_char * 256), ("szExePath", ctypes.c_char * 260)]


def _api():
    global _k32
    if _k32 is None:
        k = ctypes.WinDLL("kernel32", use_last_error=True)
        H, V, B, D = ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_uint32
        k.CreateToolhelp32Snapshot.argtypes, k.CreateToolhelp32Snapshot.restype = [D, D], H
        for fn, st in (("Process32First", _ProcEntry), ("Process32Next", _ProcEntry),
                       ("Module32First", _ModEntry), ("Module32Next", _ModEntry)):
            f = getattr(k, fn)
            f.argtypes, f.restype = [H, ctypes.POINTER(st)], B
        k.OpenProcess.argtypes, k.OpenProcess.restype = [D, B, D], H
        k.CloseHandle.argtypes, k.CloseHandle.restype = [H], B
        k.QueryFullProcessImageNameW.argtypes = [H, D, ctypes.c_wchar_p, ctypes.POINTER(D)]
        k.QueryFullProcessImageNameW.restype = B
        for fn in ("ReadProcessMemory", "WriteProcessMemory"):
            f = getattr(k, fn)
            f.argtypes = [H, V, V, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
            f.restype = B
        _k32 = k
    return _k32


def _find_process(name: str):
    k = _api()
    snap = k.CreateToolhelp32Snapshot(0x2, 0)               # TH32CS_SNAPPROCESS
    if not snap or snap == ctypes.c_void_p(-1).value:
        raise OSError("snapshot des process impossible")
    try:
        e = _ProcEntry(); e.dwSize = ctypes.sizeof(e)
        ok = k.Process32First(snap, ctypes.byref(e))
        while ok:
            if e.szExeFile.decode("mbcs", "ignore").lower() == name.lower():
                return e.th32ProcessID
            ok = k.Process32Next(snap, ctypes.byref(e))
    finally:
        k.CloseHandle(snap)
    raise OSError(f"{name} introuvable")


def _module_base(pid: int) -> int:
    k = _api()
    snap = k.CreateToolhelp32Snapshot(0x8 | 0x10, pid)      # MODULE | MODULE32
    if not snap or snap == ctypes.c_void_p(-1).value:
        raise OSError("snapshot des modules impossible")
    try:
        m = _ModEntry(); m.dwSize = ctypes.sizeof(m)
        if not k.Module32First(snap, ctypes.byref(m)):      # 1er module = l'exe
            raise OSError("module principal introuvable")
        return m.modBaseAddr or 0
    finally:
        k.CloseHandle(snap)


class ProcessMemory:
    def __init__(self, name: str):
        k = _api()
        pid = _find_process(name)
        # VM_OPERATION | VM_READ | VM_WRITE | QUERY_INFORMATION
        self.handle = k.OpenProcess(0x0008 | 0x0010 | 0x0020 | 0x0400, False, pid)
        if not self.handle:
            raise OSError("OpenProcess refusé (lance le client en administrateur si le jeu l'est)")
        self.base = _module_base(pid)

    def read_bytes(self, addr: int, size: int) -> bytes:
        buf, n = ctypes.create_string_buffer(size), ctypes.c_size_t(0)
        if not _api().ReadProcessMemory(self.handle, addr, buf, size, ctypes.byref(n)) or n.value != size:
            raise OSError(f"lecture impossible à 0x{addr:X}")
        return buf.raw

    def write_bytes(self, addr: int, data: bytes) -> None:
        n = ctypes.c_size_t(0)
        if not _api().WriteProcessMemory(self.handle, addr, data, len(data), ctypes.byref(n)) \
                or n.value != len(data):
            raise OSError(f"écriture impossible à 0x{addr:X}")

    def exe_dir(self) -> str:
        """Dossier de SonicR.exe (pour retrouver mods\\SonicRArchipelago\\ap_events.txt)."""
        buf, size = ctypes.create_unicode_buffer(1024), ctypes.c_uint32(1024)
        if not _api().QueryFullProcessImageNameW(self.handle, 0, buf, ctypes.byref(size)):
            raise OSError("chemin du process introuvable")
        return os.path.dirname(buf.value)

    def close(self) -> None:
        if self.handle:
            _api().CloseHandle(self.handle)
            self.handle = None
