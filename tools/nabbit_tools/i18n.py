"""Choose the launcher's language independently of the game preference."""

import ctypes
import os

from .locale_en import MESSAGES as ENGLISH
from .locale_zh import MESSAGES as CHINESE


def _windows_locale(api):
    # The first preferred display language can differ from regional formatting
    names = ctypes.create_unicode_buffer(1024)
    count = ctypes.c_ulong()
    size = ctypes.c_ulong(len(names))
    mui_language_name = 0x8
    try:
        if api.GetUserPreferredUILanguages(
            mui_language_name, ctypes.byref(count), names, ctypes.byref(size)
        ):
            if names.value:
                return names.value
    except (AttributeError, OSError):
        pass
    # The low ten bits of a LANGID identify the primary language
    lang_chinese = 0x04
    return "zh" if (api.GetUserDefaultUILanguage() & 0x3FF) == lang_chinese else "en"


def system_language():
    if os.name == "nt":
        try:
            name = _windows_locale(ctypes.windll.kernel32)
        except (OSError, AttributeError):
            return "en"
    else:
        name = (
            os.environ.get("LC_ALL") or os.environ.get("LC_MESSAGES") or os.environ.get("LANG", "")
        )
    tag = name.partition(".")[0].partition("@")[0].replace("_", "-")
    return "zh" if tag.partition("-")[0].lower() == "zh" else "en"


LANGUAGE = system_language()


def tr(key, **values):
    message = ENGLISH[key]
    if LANGUAGE == "zh":
        message = CHINESE.get(key, message)
    return message.format(**values)


def event_label(kind, code):
    key = f"{kind}.{code}"
    return tr(key) if key in ENGLISH else code
