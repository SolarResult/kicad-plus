#!/usr/bin/env python3
"""Resolve, download, verify and unpack MSYS2 clang64 packages (stdlib only).

  msys2.py lock <db> <lockfile> <root-pkg>...   resolve dependencies into a lock file
  msys2.py sysroot <lockfile> <dl-dir> <gpg-home> <sysroot>

The lock file has one line per package: "<sha256> <filename>". Every package
is checked against that sha256 and against its detached MSYS2 signature.
"""
import hashlib, os, re, shutil, subprocess, sys, tarfile, urllib.request
from concurrent.futures import ThreadPoolExecutor

URL = "https://repo.msys2.org/mingw/clang64/"
PRE = "mingw-w64-clang-x86_64-"


def read_db(path):
    raw = subprocess.run(["zstd", "-dc", path], check=True, capture_output=True).stdout
    pkgs = {}
    import io
    with tarfile.open(fileobj=io.BytesIO(raw)) as tar:
        for m in tar:
            if not m.name.endswith("/desc"):
                continue
            d = {}
            for block in tar.extractfile(m).read().decode().strip().split("\n\n"):
                key, *vals = block.split("\n")
                d[key.strip("%")] = vals
            pkgs[d["NAME"][0]] = d
    return pkgs


def bare(dep):
    return re.split(r"[<>=]", dep)[0]


def lock(db, lockfile, roots):
    pkgs = read_db(db)
    provides = {}
    for name, d in sorted(pkgs.items()):
        for p in d.get("PROVIDES", []):
            provides.setdefault(bare(p), name)
    todo = [r if r.startswith("mingw-") else PRE + r for r in roots]
    done = {}
    while todo:
        want = bare(todo.pop())
        name = want if want in pkgs else provides.get(want)
        if name is None:
            sys.exit(f"cannot resolve {want}")
        if name in done:
            continue
        done[name] = pkgs[name]
        todo += pkgs[name].get("DEPENDS", [])
    with open(lockfile, "w") as f:
        for name, d in sorted(done.items()):
            f.write(f"{d['SHA256SUM'][0]} {d['FILENAME'][0]}\n")
    size = sum(int(d["ISIZE"][0]) for d in done.values())
    print(f"{len(done)} packages, {size / 1e6:.0f} MB unpacked -> {lockfile}")


def fetch(name, dl):
    out = os.path.join(dl, name)
    if not os.path.exists(out):
        with urllib.request.urlopen(URL + name.replace("~", "%7E")) as r, open(out + ".part", "wb") as f:
            shutil.copyfileobj(r, f)
        os.rename(out + ".part", out)
    return out


def sysroot(lockfile, dl, gpghome, root):
    entries = [line.split() for line in open(lockfile) if line.strip()]

    def verify(e):
        sha, name = e
        path = fetch(name, dl)
        sig = fetch(name + ".sig", dl)
        got = hashlib.sha256(open(path, "rb").read()).hexdigest()
        if got != sha:
            sys.exit(f"sha256 mismatch: {name}")
        r = subprocess.run(["gpgv", "--homedir", gpghome, "--keyring", f"{gpghome}/msys2.gpg", sig, path],
                           capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"bad signature: {name}\n{r.stderr}")
        return path

    with ThreadPoolExecutor(8) as ex:
        paths = list(ex.map(verify, entries))
    print(f"{len(paths)} packages: sha256 and signature OK")
    tmp = root + ".tmp"
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    for p in paths:
        subprocess.run(["bsdtar", "-xf", p, "-C", tmp, "--strip-components", "1",
                        "--exclude", ".[A-Z]*"], check=True)
    shutil.rmtree(root, ignore_errors=True)
    os.rename(tmp, root)
    shutil.copy(lockfile, root + ".lock")


if __name__ == "__main__":
    if sys.argv[1] == "lock":
        lock(sys.argv[2], sys.argv[3], sys.argv[4:])
    elif sys.argv[1] == "sysroot":
        sysroot(*sys.argv[2:6])
    else:
        sys.exit(__doc__)
