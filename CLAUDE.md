# KiCad Plus

A fork of KiCad with Eagle-like tools for board layout. Branch `master` holds the whole product:
KiCad 11.0.0-rc1 (tag `11.0.0-rc1`) plus our commits. `git diff 11.0.0-rc1` shows all of our work.
The history of KiCad itself is not in here: the first commit is its source as released. For the history of a
line of KiCad, look in its own repository, https://gitlab.com/kicad/code/kicad.

KiCad's own rules for code are in `AGENTS.md`: follow its code style. Its rules about merge requests
and issues are for contributions to KiCad itself. Never post anything there on your own.

## Build and test

Everything goes through `plus/kp`, in containers. Read `plus/README.md` first; `plus/kp help` lists the
commands. Do not install build packages on the computer itself.

- `plus/kp qa` after every change of code. Faster while working: `plus/kp qa-one qa_pcbnew 'RipupTool*'`.
- `plus/kp win` and `plus/kp test-win`, `plus/kp deb` and `plus/kp test-deb` before a release.
- Set `KP_DATA` to a disk with 60 GB free. Lower `JOBS` when something else is running.
- The Windows build uses libc++ and Linux libstdc++. That once made nets look connected that were
  not. The check `connectivity` in `plus/win/test.sh` guards this: never remove it.

## Where things are

| Part | Files in `pcbnew/`, unless given |
|---|---|
| Ripup, Show | `tools/ripup_tool.*`, `tools/show_tool.*`, clickable width in `tools/track_hit_area.*` |
| Change | `tools/change_tool.*` (clicks), `change_form.*` (state), `change_parameters.*` (what can be changed), `dialogs/dialog_change.*` |
| Corner shapes | `router/pns_line_placer.*`, `router/pns_routing_settings.*`, `router/router_tool.*`, `widgets/corner_shape_selector.*` |
| Leftover stubs | `track_stub.*` |
| Hatching of collisions | `copper_collisions.*` (finds them), `collision_hatch.*` (draws them) |
| Crosshair | `plus_crosshair.*`, `common/draw_panel_gal.cpp`, `common/gal/cursors.cpp`, `include/gal/crosshair.h` |
| Settings | `plus_settings.h`, `dialogs/panel_plus_options.*` |
| Blue dots at new settings | `common/widgets/new_setting_dot.cpp`, `include/widgets/new_setting_dot.h` |
| Updating itself | `include/plus_update.h`, `common/plus_update.cpp` (rules), `kicad/plus_updater.*` (windows, download, install), `/UPDATE` in `plus/win/installer.nsi` |
| Buttons and icons | `toolbars_pcb_editor.cpp`, `tools/pcb_actions.cpp`, `resources/bitmaps_png/` |
| Own settings folder, next to a normal KiCad | `include/paths.h`, `common/settings/` |
| Tests | `qa/tests/pcbnew/`, `qa/tests/common/`: one file per part |

Keep changes in KiCad's own files small and put new code in new files: that keeps updating easy.

## Make a release

1. Raise `CURRENT_RELEASE` in `include/widgets/new_setting_dot.h` and add the new settings to the table in
   `new_setting_dot.cpp`. The number of the Debian package comes from here too.
2. Commit, then `plus/kp all`. The commit is in the name of the installer; `-dirty` means that there were
   changes that are not committed. Never publish such a file.
3. Try the new parts in a real Windows 11 (`plus/vm/README.md`), with the board in `plus/example`. Take
   screenshots of 1920x1080 and put them in `plus/media/v<number>/`.
4. Ask before you push or publish. Tag: `v<KiCad version>-plus<number>`. Every release has four files:
   the `.exe`, the `.deb` and the `.sha256` of both.
   Everyone who has KiCad Plus is offered it from that moment. So make it a draft first, upload the files, look
   at them again and only then publish it. The updater depends on the form of the tag and the file names
   (`common/plus_update.cpp`): never change those.
5. Link the pictures in the text as
   `https://github.com/SolarResult/kicad-plus/blob/master/plus/media/v<number>/NAME.png?raw=true`.

To try the updater without a release: `plus/update-server.py <file> <number>` offers a file as if it were on
GitHub. Start KiCad Plus with `KICAD_PLUS_UPDATE_SERVER=http://127.0.0.1:8099/`.

## Move to a newer KiCad

1. Get the new source without its history, and put it on top of the KiCad that we have now. That makes the merge
   see only what KiCad changed in between:

   ```sh
   old=11.0.0-rc1 new=<tag>
   git fetch --depth 1 --no-tags https://gitlab.com/kicad/code/kicad.git "refs/tags/$new"
   base=$(git commit-tree 'FETCH_HEAD^{tree}' -p "$old^{commit}" -m "KiCad $new")
   git tag -a "$new" "$base" -m "KiCad $new"
   ```

2. `git switch -c update-$new`, `git merge $new`. Push that tag here too: the version number needs it.
3. Adapt `11.0.0-rc1` in `plus/kp` (`KP_LIBS_TAG`) and in this file. For a new major version also look at
   the versions of the settings folder in `plus/win/test.sh` and `plus/deb/test.sh`.
4. `plus/kp all`. A changed `win/msys2.lock` can need another `protoc` in `win/Containerfile` (same version as
   protobuf) and another clang version in `win/cross/toolchain.cmake`; then run `plus/kp images`.

## Keep it fit for the outside world

No names of people, private paths, e-mail addresses, keys or customer designs in code, commit messages,
branch names, tags, screenshots or release texts.

Commit as `SolarResult <noreply@solarresult.nl>`. Set this once in every new clone:

```sh
git config user.name SolarResult; git config user.email noreply@solarresult.nl
```
