"""Local profile operations shared with the game through the native API."""

import ctypes

DEFAULT_PROFILE = "4e534d42554450430100000000000001"


class _Profile(ctypes.Structure):
    _fields_ = [("id", ctypes.c_char * 33), ("name", ctypes.c_char * 32)]


class _Profiles(ctypes.Structure):
    _fields_ = [("count", ctypes.c_uint32), ("active", ctypes.c_uint32), ("profiles", _Profile * 8)]


class Profiles:
    def __init__(self, settings):
        self.api = settings.api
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
            raise ctypes.WinError(ctypes.get_last_error())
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
            raise ctypes.WinError(ctypes.get_last_error())

    def select(self, identity):
        if not self.api.nabbit_profile_select(identity.encode("ascii")):
            raise ctypes.WinError(ctypes.get_last_error())

    def rename(self, identity, name):
        if not self.api.nabbit_profile_rename(identity.encode("ascii"), name.encode("utf-8")):
            raise ctypes.WinError(ctypes.get_last_error())
