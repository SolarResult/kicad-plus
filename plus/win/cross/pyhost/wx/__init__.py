"""Stand-in for wxPython: CMake asks the (host) Python for the wx versions.
The values come from the MSYS2 packages in the sysroot."""
import re

_lock = open("/clang64.lock").read()
_py = re.search(r"-wxPython-([\d.]+)-", _lock).group(1)
_wx = re.search(r"-wxwidgets3\.\d+-msw-([\d.]+)-", _lock).group(1)
wxWidgets_version = f"wxWidgets {_wx}"


def version():
    return f"{_py} msw (phoenix) wxWidgets {_wx}"
