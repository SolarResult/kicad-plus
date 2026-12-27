# Test in a real Windows 11

`plus/kp test-win` uses Wine. That catches most problems, but not how the mouse, the menus and the
drawing behave on Windows. For that there is a virtual machine in a container
([dockurr/windows](https://github.com/dockur/windows)), which downloads Windows from Microsoft.
You need `/dev/kvm`, 8 GB of memory and 64 GB of disk space, and a valid Windows licence.

```sh
D=$HOME/.cache/kicad-plus-vm; mkdir -p $D/storage $D/shared/{cmd,out}
podman run -d --name kicad-plus-vm --device=/dev/kvm --device=/dev/net/tun --cap-add NET_ADMIN \
    --group-add keep-groups --security-opt label=disable --stop-timeout 120 \
    -e VERSION=11 -e NETWORK=user -e RAM_SIZE=8G -e CPU_CORES=4 -e DISK_SIZE=64G \
    -e QMP=/storage/qmp.sock -p 127.0.0.1:8006:8006 -v $D/storage:/storage -v $D/shared:/shared \
    docker.io/dockurr/windows:latest
cp plus/vm/vm.py plus/vm/runner.ps1 $D/shared/
```

The screen is at http://127.0.0.1:8006. Windows sees the folder `shared` as `\\host.lan\Data`.

- **Run scripts:** start the runner once per Windows session, with Win+R:
  `powershell -WindowStyle Minimized -ExecutionPolicy Bypass -File \\host.lan\Data\runner.ps1`.
  A script that is put in `shared/cmd` as `NAME.ps1` is then executed; the output comes in
  `shared/out/NAME.log`, and `NAME.done` appears when it is ready. Write it under another name
  first and rename it, so that the runner never sees half a file.
- **Mouse, keyboard, screenshots:**
  `podman exec kicad-plus-vm python3 /shared/vm.py move 700 400 click 700 400 right sleep 1 shot NAME`.
  The picture is `shared/out/NAME.png`. The coordinates are for a screen of 1920x1080; run
  `fullhd.ps1` in Windows to get that.
- **Install KiCad Plus** silently: `setup.exe /S`.
- **No video card:** set `GALLIUM_DRIVER=llvmpipe` and put the DLLs of MSYS2's Mesa package next to
  `pcbnew.exe`. How smooth it moves can't be judged this way.
- **Stop:** `podman stop -t 120 kicad-plus-vm`.
