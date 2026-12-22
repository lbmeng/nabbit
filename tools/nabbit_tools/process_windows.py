"""Own the preparation command and its descendants in a Windows job."""

from contextlib import ExitStack
import ctypes
import math
import time

from .process import PreparationError


class WindowsJob:
    def __init__(self):
        from ctypes import wintypes as w

        class Limits(ctypes.Structure):
            _fields_ = [
                ("process_time", ctypes.c_int64),
                ("job_time", ctypes.c_int64),
                ("flags", w.DWORD),
                ("minimum", ctypes.c_size_t),
                ("maximum", ctypes.c_size_t),
                ("processes", w.DWORD),
                ("affinity", ctypes.c_size_t),
                ("priority", w.DWORD),
                ("scheduling", w.DWORD),
            ]

        class ExtendedLimits(ctypes.Structure):
            _fields_ = [
                ("basic", Limits),
                ("io", ctypes.c_uint64 * 6),
                ("process_memory", ctypes.c_size_t),
                ("job_memory", ctypes.c_size_t),
                ("peak_process", ctypes.c_size_t),
                ("peak_job", ctypes.c_size_t),
            ]

        self.api = ctypes.WinDLL("kernel32", use_last_error=True)
        self.api.CreateJobObjectW.argtypes = [ctypes.c_void_p, w.LPCWSTR]
        self.api.CreateJobObjectW.restype = w.HANDLE
        self.api.SetInformationJobObject.argtypes = [
            w.HANDLE,
            ctypes.c_int,
            ctypes.c_void_p,
            w.DWORD,
        ]
        self.api.SetInformationJobObject.restype = w.BOOL
        self.api.AssignProcessToJobObject.argtypes = [w.HANDLE, w.HANDLE]
        self.api.AssignProcessToJobObject.restype = w.BOOL
        self.api.CloseHandle.argtypes = [w.HANDLE]
        self.api.CloseHandle.restype = w.BOOL
        self.api.QueryInformationJobObject.argtypes = [
            w.HANDLE,
            ctypes.c_int,
            ctypes.c_void_p,
            w.DWORD,
            ctypes.c_void_p,
        ]
        self.api.QueryInformationJobObject.restype = w.BOOL
        self.api.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
        self.api.OpenProcess.restype = w.HANDLE
        self.api.IsProcessInJob.argtypes = [w.HANDLE, w.HANDLE, w.LPBOOL]
        self.api.IsProcessInJob.restype = w.BOOL
        self.api.TerminateProcess.argtypes = [w.HANDLE, w.UINT]
        self.api.TerminateProcess.restype = w.BOOL
        self.api.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
        self.api.WaitForSingleObject.restype = w.DWORD
        self.handle = self.api.CreateJobObjectW(None, None)
        if not self.handle:
            raise ctypes.WinError(ctypes.get_last_error())
        limits = ExtendedLimits()
        limits.basic.flags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        if not self.api.SetInformationJobObject(
            self.handle, 9, ctypes.byref(limits), ctypes.sizeof(limits)
        ):
            error = ctypes.get_last_error()
            self.close()
            raise ctypes.WinError(error)

    def attach(self, process):
        if not self.api.AssignProcessToJobObject(self.handle, int(process._handle)):
            raise ctypes.WinError(ctypes.get_last_error())

    def _process_ids(self):
        capacity = 16
        while True:

            class ProcessList(ctypes.Structure):
                _fields_ = [
                    ("assigned", ctypes.c_uint32),
                    ("count", ctypes.c_uint32),
                    ("ids", ctypes.c_size_t * capacity),
                ]

            members = ProcessList()
            # JobObjectBasicProcessIdList has a variable-length array of ULONG_PTR
            if self.api.QueryInformationJobObject(
                self.handle, 3, ctypes.byref(members), ctypes.sizeof(members), None
            ):
                if members.count == members.assigned:
                    return members.ids[: members.count]
            elif ctypes.get_last_error() != 234:  # ERROR_MORE_DATA
                raise ctypes.WinError(ctypes.get_last_error())
            capacity = max(capacity * 2, members.assigned)

    def _stop_members(self, pids, deadline):
        from ctypes import wintypes as w

        # SYNCHRONIZE | PROCESS_QUERY_INFORMATION | PROCESS_TERMINATE
        access = 0x100000 | 0x0400 | 0x0001
        with ExitStack() as handles:
            pending = []
            for pid in pids:
                process = self.api.OpenProcess(access, False, pid)
                if not process:
                    if ctypes.get_last_error() == 87:  # ERROR_INVALID_PARAMETER for an exited PID
                        continue
                    raise ctypes.WinError(ctypes.get_last_error())
                handles.callback(self.api.CloseHandle, process)
                # A PID can be reused between enumeration and OpenProcess
                member = w.BOOL()
                if not self.api.IsProcessInJob(process, self.handle, ctypes.byref(member)):
                    raise ctypes.WinError(ctypes.get_last_error())
                if not member.value:
                    continue
                if not self.api.TerminateProcess(process, 1):
                    if ctypes.get_last_error() != 5:  # ERROR_ACCESS_DENIED if already terminating
                        raise ctypes.WinError(ctypes.get_last_error())
                pending.append(process)

            for process in pending:
                remaining = max(0, math.ceil((deadline - time.monotonic()) * 1000))
                result = self.api.WaitForSingleObject(process, remaining)
                if result == 258:  # WAIT_TIMEOUT
                    raise PreparationError("Preparation child processes did not finish terminating")
                if result != 0:  # WAIT_OBJECT_0
                    raise ctypes.WinError(ctypes.get_last_error())

    def close(self):
        if self.handle:
            try:
                # A job can report zero active processes before their handles are signaled
                deadline = time.monotonic() + 10
                while pids := self._process_ids():
                    if time.monotonic() >= deadline:
                        raise PreparationError(
                            "Preparation child processes did not finish terminating"
                        )
                    self._stop_members(pids, deadline)
            finally:
                # Kill-on-close also covers failures while collecting or waiting for children
                self.api.CloseHandle(self.handle)
                self.handle = None
