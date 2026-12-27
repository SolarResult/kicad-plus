#!/usr/bin/env python3
"""Complete an installed KiCad tree into a self-contained Windows folder.

  bundle.py <stage> <sysroot> <libs-stage>

Adds Python, data files that are loaded at run time and, recursively, every
DLL that is imported (normal and delay-loaded). Fails on an import that is
neither in the sysroot nor a known Windows system DLL. Also writes
install-manifest.txt, which the uninstaller uses.
"""
import glob, os, re, shutil, subprocess, sys

STAGE, SYSROOT, LIBS = sys.argv[1:4]
BIN = f"{STAGE}/bin"

# Python packages in the sysroot that only other MSYS2 packages need.
PY_SKIP = {"test", "idlelib", "tkinter", "turtledemo", "turtle.py", "__pycache__"}
SITE_KEEP = ("wx", "wxPython-", "six")

# The demos are 340 MB; a few small ones are enough to try things out.
DEMOS_KEEP = {"pic_programmer", "complex_hierarchy", "ecc83", "interf_u"}

# Loaded with LoadLibrary, or reached through data files: imports cannot show them.
RUNTIME = [
    "bin/python.exe", "bin/pythonw.exe", "bin/libpython3.dll", "bin/libngspice-0.dll",
    "bin/libssl-*.dll", "bin/libcrypto-*.dll", "bin/WebView2Loader.dll",
    "lib/ngspice/*.cm", "share/ngspice", "lib/ossl-modules",
    "etc/fonts", "share/fontconfig", "etc/ssl", "etc/pki",
    "share/opencascade/resources",
    "share/locale/*/LC_MESSAGES/wxstd*.mo",
]

SYSTEM = re.compile(r"""^(api-ms-win-.*|ext-ms-.*|kernel32|user32|gdi32|advapi32|shell32|ole32|oleaut32|
    comctl32|comdlg32|winspool\.drv|ws2_32|wsock32|crypt32|bcrypt|bcryptprimitives|ncrypt|secur32|winhttp|wininet|
    urlmon|shlwapi|shcore|version|winmm|imm32|uxtheme|dwmapi|oleacc|rpcrt4|opengl32|glu32|gdiplus|msimg32|
    usp10|dwrite|d2d1|d3d9|d3d11|d3d12|dxgi|dxva2|windowscodecs|iphlpapi|userenv|psapi|dbghelp|setupapi|cfgmgr32|
    msvcrt|ntdll|normaliz|wldap32|dnsapi|mswsock|mf|mfplat|mfuuid|mfreadwrite|avicap32|avrt|odbc32|powrprof|
    netapi32|pdh|wtsapi32|propsys|hid|msi|cabinet|synchronization|authz|credui|wintrust|mpr|ucrtbase|
    d3dcompiler_47|dcomp|xinput.*|dsound|dinput8|ksuser|msacm32|msvfw32|cryptui|dbgeng|runtimeobject)(\.dll)?$""", re.X | re.I)


def copy(rel):
    hits = glob.glob(f"{SYSROOT}/{rel}")
    if not hits:
        print(f"note: not in sysroot, skipped: {rel}")
    for src in hits:
        dst = f"{STAGE}/{os.path.relpath(src, SYSROOT)}"
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if os.path.isdir(src):
            shutil.copytree(src, dst, dirs_exist_ok=True)
        else:
            shutil.copy2(src, dst)


def copy_python():
    root = glob.glob(f"{SYSROOT}/lib/python3.*")[0]
    dst = f"{STAGE}/lib/{os.path.basename(root)}"

    def skip(d, names):
        rel = os.path.relpath(d, root)
        out = {n for n in names if n == "__pycache__" or n.endswith((".a", ".pyi"))}
        if rel == ".":
            out |= {n for n in names if n in PY_SKIP or n.startswith("config-")}
        if rel == "site-packages":
            out |= {n for n in names if not n.startswith(SITE_KEEP)}
        if rel == "lib-dynload":
            out |= {n for n in names if n.startswith(("_tkinter", "_test", "xx"))}
        return out

    shutil.copytree(root, dst, ignore=skip, dirs_exist_ok=True)


def imports(path):
    out = subprocess.run(["llvm-readobj", "--coff-imports", path], capture_output=True, text=True, check=True).stdout
    return set(re.findall(r"^\s+Name: (.+)$", out, re.M))


def binaries():
    for d, _, files in os.walk(STAGE):
        for f in files:
            if f.lower().endswith((".exe", ".dll", ".pyd", ".cm", ".kiface", ".vpi")):
                yield os.path.join(d, f)


def copy_dlls():
    have = {f.lower(): f for f in os.listdir(f"{SYSROOT}/bin")}
    todo, seen, unknown = list(binaries()), set(), {}
    # A DLL that sits next to its user (plugins) or in bin counts as present.
    while todo:
        path = todo.pop()
        if path in seen:
            continue
        seen.add(path)
        for name in imports(path):
            low = name.lower()
            here = {f.lower() for f in os.listdir(os.path.dirname(path))}
            if low in here or os.path.exists(f"{BIN}/{name}"):
                continue
            if low in have:
                shutil.copy2(f"{SYSROOT}/bin/{have[low]}", f"{BIN}/{have[low]}")
                todo.append(f"{BIN}/{have[low]}")
            elif not SYSTEM.match(low):
                unknown.setdefault(name, os.path.relpath(path, STAGE))
    if unknown:
        sys.exit(f"unresolved DLL imports: {unknown}")


def copy_licenses():
    """License texts of the MSYS2 packages that ended up in the bundle."""
    src = f"{SYSROOT}/share/licenses"
    if os.path.isdir(src):
        shutil.copytree(src, f"{STAGE}/share/licenses", dirs_exist_ok=True)
    shutil.copy2(f"{SYSROOT}.lock" if os.path.exists(f"{SYSROOT}.lock") else "/clang64.lock",
                 f"{STAGE}/share/licenses/msys2-packages.txt")


def manifest():
    files, dirs = [], []
    for d, sub, names in os.walk(STAGE):
        rel = os.path.relpath(d, STAGE)
        if rel != ".":
            dirs.append(rel)
        files += [n if rel == "." else f"{rel}/{n}" for n in names]
    files.append("install-manifest.txt")
    dirs.sort(key=lambda p: -p.count("/"))
    lines = [f"F{p}" for p in sorted(set(files))] + [f"D{p}" for p in dirs]
    with open(f"{STAGE}/install-manifest.txt", "w", encoding="utf-16-le", newline="") as f:
        f.write("".join(x.replace("/", "\\") + "\r\n" for x in lines))
    return len(files), len(dirs)


# Only KiCad itself is here at this point; MSYS2 files are stripped already.
subprocess.run(["llvm-strip", "--strip-all", *binaries()], check=True)
for demo in os.listdir(f"{STAGE}/share/kicad/demos"):
    if demo not in DEMOS_KEEP:
        shutil.rmtree(f"{STAGE}/share/kicad/demos/{demo}")
for item in RUNTIME:
    copy(item)
copy_python()
shutil.copytree(f"{LIBS}/share", f"{STAGE}/share", dirs_exist_ok=True)
copy_dlls()
copy_licenses()
print("%d files, %d directories" % manifest())
print(f"{len([f for f in os.listdir(BIN) if f.lower().endswith('.dll')])} DLLs in bin")
