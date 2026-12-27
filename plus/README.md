# Building KiCad Plus

What KiCad Plus is and does is in the [main README](../README.md).

## Build everything

You need a Linux computer (x86-64) with `git`, `curl` and rootless `podman`, about 60 GB of free
disk space and 16 GB of memory. Windows is not needed, not even for the Windows installer.

```sh
git clone https://github.com/SolarResult/kicad-plus.git
cd kicad-plus
plus/kp all
```

`all` runs the unit tests, makes both packages and tests those too. The parts separately:

| Command | Does |
|---|---|
| `plus/kp qa` | Build and run the unit tests |
| `plus/kp win`, `plus/kp test-win` | Windows 11 installer, and try it under Wine |
| `plus/kp deb`, `plus/kp test-deb` | Debian 13 package, and try it in a bare Debian |
| `plus/kp help` | Everything else |

- Results are in `~/.cache/kicad-plus-build/out`. Set `KP_DATA` to use another disk.
- The first build takes long; after that only changed files are compiled.
- Use a full clone, not `--depth 1`: the version number comes from the git tags.
- To build a release again, check out its tag first.

## How reproducible is it?

- **Fixed:** the Windows compiler (dated Arch Linux snapshot), every Windows library (version and
  sha256 in `win/msys2.lock`, signatures are checked) and the KiCad libraries (git tag).
- **Not fixed:** the Debian packages. Those are the current ones of Debian 13, just like on the
  computer where the package gets installed. The Wine image is the latest one as well.
- The same source gives a program that works the same, but not a file that is identical byte for
  byte: KiCad stores the build date.
- MSYS2 removes old packages after some time. Keep `$KP_DATA/win/dl`, or move to newer ones with
  `plus/kp lock-win`.

## In this folder

| | |
|---|---|
| `kp` | The build command |
| `deb/`, `win/` | Containers, packaging and tests per system |
| `vm/` | Tools to operate a real Windows 11 in a virtual machine, see `vm/README.md` |
| `example/` | Small board for trying things out and for screenshots. Not meant to be manufactured |
| `media/` | Screenshots on the release pages |

## Licence

GPL 3 or later, like KiCad itself; see `LICENSE.README` in the main folder. The symbol, footprint
and template libraries in the packages are CC-BY-SA 4.0 with the KiCad library exception.
