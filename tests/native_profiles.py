"""Exercise the public settings and profile ABI from integration tests."""

import ctypes
import errno
import os

DEFAULT_PROFILE = "4e534d42554450430100000000000001"


class Settings:
    def __init__(self, path):
        self.api = ctypes.CDLL(str(path), use_last_error=True, use_errno=True)
        self.api.nabbit_setting_get.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_size_t]
        self.api.nabbit_setting_get.restype = ctypes.c_bool
        self.api.nabbit_setting_set.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
        self.api.nabbit_setting_set.restype = ctypes.c_bool

    @staticmethod
    def error():
        if os.name == "nt":
            return ctypes.WinError(ctypes.get_last_error())
        code = ctypes.get_errno()
        return OSError(code, os.strerror(code))

    def get(self, key, default=""):
        value = ctypes.create_string_buffer(1024)
        if self.api.nabbit_setting_get(key.encode("ascii"), value, len(value)):
            return value.value.decode("utf-8")
        if (
            ctypes.get_last_error() == 1168
            if os.name == "nt"
            else ctypes.get_errno() == errno.ENODATA
        ):
            return default
        raise self.error()

    def set(self, key, value):
        if not self.api.nabbit_setting_set(key.encode("ascii"), value.encode("utf-8")):
            raise self.error()


class _Profile(ctypes.Structure):
    _fields_ = [("id", ctypes.c_char * 33), ("name", ctypes.c_char * 32)]


class _Profiles(ctypes.Structure):
    _fields_ = [("count", ctypes.c_uint32), ("active", ctypes.c_uint32), ("profiles", _Profile * 8)]


class Profiles:
    def __init__(self, settings):
        self.api = settings.api
        self.error = settings.error
        signatures = {
            "load": [ctypes.POINTER(_Profiles)],
            "create": [ctypes.c_char_p],
            "select": [ctypes.c_char_p],
            "rename": [ctypes.c_char_p, ctypes.c_char_p],
        }
        for name, arguments in signatures.items():
            function = getattr(
                self.api, "nabbit_profiles_load" if name == "load" else "nabbit_profile_" + name
            )
            function.argtypes, function.restype = arguments, ctypes.c_bool

    def read(self):
        result = _Profiles()
        if not self.api.nabbit_profiles_load(ctypes.byref(result)):
            raise self.error()
        entries = [
            {
                "id": result.profiles[i].id.decode("ascii"),
                "name": result.profiles[i].name.decode("utf-8"),
            }
            for i in range(result.count)
        ]
        return {"profiles": entries, "active": entries[result.active]["id"]}

    def create(self, name):
        if not self.api.nabbit_profile_create(name.encode("utf-8")):
            raise self.error()

    def select(self, identity):
        if not self.api.nabbit_profile_select(identity.encode("ascii")):
            raise self.error()

    def rename(self, identity, name):
        if not self.api.nabbit_profile_rename(identity.encode("ascii"), name.encode("utf-8")):
            raise self.error()
