# KiCad Plus

**KiCad with the board layout tools that Eagle users miss.**

KiCad is a great free program for designing circuit boards. People who come from Eagle still miss a few
things in its PCB editor: rip up a track with one click, change something by clicking on it, light up a net
to see where it goes, and decide yourself how a track bends. KiCad Plus adds those tools to KiCad 11.

It installs next to your normal KiCad, with its own settings, so you can try it without risk to your setup.
The files are ordinary KiCad 11 files.

![Show: one click lights up the whole net](plus/media/v1/08-show.png)

## Download

Installers for **Windows 11** and **Debian 13** (both 64 bits) are on the
[releases page](https://github.com/SolarResult/kicad-plus/releases). They are based on the
release candidate KiCad 11.0.0-rc1. Work on a copy of your project: KiCad 10 can't open files that were
saved by version 11.

## What it adds

- **Ripup:** a click removes a track up to the next junction, a double click goes one step further. You see
  beforehand what will go.
- **Change:** a window that stays open. Tick what has to change, then click the tracks, vias, pads or texts.
- **Show:** click or search a net, part or value and see it light up on the board.
- **Corner shapes:** nine fixed shapes for routing. A right click while routing goes to the next one.
- **Leftover stubs:** a dead end that is left after routing is pointed out; Enter marks it, Delete removes it.
- **Collisions:** copper that touches or is too close is hatched right away.
- **Crosshair:** moves smoothly, snaps to the grid while you hold Shift, and a dot shows where a click lands.
- **Grid lock:** one switch that keeps everything on the grid.
- **Updates:** tells you at the start when there is a new version, and installs it if you want.

| | |
|---|---|
| ![Change](plus/media/v1/06-change-track-width.png) | ![Corner shapes](plus/media/v1/02-nine-corners.png) |
| Change: click a track to give it the chosen width | The nine corner shapes |
| ![Collisions](plus/media/v1/10-collisions.png) | ![Settings](plus/media/v1/11-settings.png) |
| VDD crosses SDA and SCL: the overlap is hatched | All settings on one page |

## Updates

KiCad Plus asks GitHub for the newest release every time the project manager starts, and nothing else is sent
along. It never installs anything by itself: you choose to update, to wait or to skip that version. The download
is checked against the checksum that GitHub gives. Turn it off in Preferences > Packages and Updates, or look
yourself with Help > Check for Updates.

## Build it yourself

One command builds and tests both installers on a Linux computer. See **[plus/README.md](plus/README.md)**.
[CLAUDE.md](CLAUDE.md) describes the code and the release steps, for people and for coding agents.

## Versions

A version is called `v<KiCad version>-plus<number>`: `v11.0.0-rc1-plus1` is our first release, built on
KiCad 11.0.0-rc1.

## Relation to KiCad

This is an independent modification. It is not made, supported or endorsed by the KiCad project. Please
report problems with KiCad Plus here and not at KiCad. KiCad's own introduction is in
[README.kicad.md](README.kicad.md); the program itself is at [kicad.org](https://www.kicad.org), where you can
also support its makers.

## Licence

GPL 3 or later, like KiCad. See [LICENSE.README](LICENSE.README).
