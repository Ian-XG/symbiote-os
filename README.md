<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/img/wordmark-dark.png">
    <img src="docs/img/wordmark.png" width="460" alt="Symbiote OS">
  </picture>
</p>

<p align="center">
  A Debian live distribution for security work and programming, with a desktop
  of its own: black on white, clear glass, and a spider in the signal.<br>
  <sub>MIT OR GPL-3.0-or-later · Qt 6 / QML · Wayland</sub>
</p>

<p align="center">
  <a href="https://github.com/Ian-XG/symbiote-os/releases/latest"><b>Download the ISO</b></a>
</p>

![The desktop](docs/img/desktop.png)

Every number on that screen is measured. There is no placeholder data anywhere
in the interface: where a value cannot be read, the panel says so rather than
inventing one. The spider walks faster as the processor gets busier and breathes
deeper as memory fills, the static thickens with network traffic, and the
caption underneath gives the figures — an interface that encodes data without
naming it is just a prettier kind of noise.

Free software, dual licensed under MIT or GPL-3.0-or-later at your option. The
desktop shell, the live-build configuration and the session scripts here are
all original work; the system underneath is Debian and the daemons the shell
talks to — NetworkManager, BlueZ, UPower, PipeWire — are theirs, not
reimplemented here.

**Dual-use.** The image ships penetration-testing tools. They are for systems
you own or have written permission to test. The software does not and cannot
know what you are authorised to touch.

## What it looks like

Black on white from the boot menu to the lock screen. No colour carries a
meaning anywhere: what needs attention is printed white on black.

| | |
| --- | --- |
| ![Applications](docs/img/launcher.png) | ![Tools](docs/img/tools.png) |
| Applications: what the machine has installed, read from its own desktop entries. | Tools: the security kit, grouped by the phase of an attack. |
| ![Settings](docs/img/settings.png) | ![Taskbar](docs/img/taskbar.png) |
| Fourteen sections down the side, a search over all of them, and every control acts on something. | The bar goes on any edge. Bottom by default. |
| ![Windows](docs/img/windows.png) | ![Dock](docs/img/dock.png) |
| Every window has the same title bar and the same three buttons. | On the side it is a slim dock — a strip of icons, not a sideways taskbar. |

Drawn with shaders: the glass bends the scan lines behind it and the static
moves. The picture with the two windows is what a machine without a GPU draws:
the same layout, with translucent panels and a still picture. The shell picks by
itself, and Settings → Appearance → Effects overrules it.

The screenshots are taken in a build container, so the applications listed are
the container's, and the tools drawer is shown as it is with the image's
packages present.

### Applications and tools are different questions

A launcher that puts a text editor and a password cracker on the same
alphabetical wall makes both harder to find. **Applications** is what you use;
**Tools** is what you point at a target, divided into Reconnaissance, Initial
access, Credential access, Discovery, Wireless, Command and control, Reversing,
Forensics, Defense and Local AI — the phases of an
attack, in the order they happen. Search crosses both, since
knowing the name is the one case where categories are in the way.

Most of the security kit ships no desktop entry — nmap, sqlmap, hydra and
aircrack-ng are programs you type — so they are looked up on PATH and given a
terminal that stays open after the command exits. A tool the image does not
have is simply absent rather than advertised.

### The taskbar goes where you want it

Bottom, top, left or right, from Settings → Taskbar or by right-clicking the
desktop. Bottom is the default. On a 16:9 laptop panel the vertical pixels
are the scarce ones, and a bar down the side gives back sixty of them.

The bar is three zones — the mark and what is pinned, programs first and hacking
tools after a line; then the open windows; then the tray, with connections,
sound, battery, the time, and the way out at the very end. Maximised windows stop at
the bar, whichever edge it is on. The window list takes whatever is left between the two fixed
ends and scrolls inside itself, so it can no longer be squeezed out by pinning
one more thing.

### Dark, and easy on the eyes at night

It starts light. The moon in the tray turns the whole system dark: the shell,
window frames, terminals already open, GTK apps, the lock screen. Settings →
Night also has:

- **Night shift**, which warms the screen, always or between two times.
- **Low blue** and **No blue**, stronger filters for late hours.
- **Night mode**, which goes dark, warms and dims together.

The filter adjusts the screen's own colour curves. Where a graphics driver does
not allow that, as in most virtual machines, a tinted layer stands in for it
and Settings says so.

### Its own programs

Drawn with the same glass as the desktop, each in a process of its own. What is
not saved yet is kept aside every few seconds and offered back if the machine, or
the program, ends before it was; shutting down asks about it first.

- **Files**: search, archives, drives, phones, cameras, folders of other
  computers and checksums; moving, renaming and the
  trash can be undone.
- **Editor**: highlighting, find and replace.
- **Calculator**: basic, scientific, programmer and conversions, exact to
  hundreds of digits.
- **Scan**: nmap with a face, and the command it runs always in sight.
- **Clock**: the time in other cities, alarms, a stopwatch and timers.
- **Calendar**, by month and by week, with reminders. It reads and writes the
  `.ics` files that other calendars use.
- **Reader**, for PDF, DjVu and comics: search, contents, highlighting, a pen,
  notes, forms, two pages at once, dark pages.
- **Archives**: zip, 7z, rar, tar and the rest, opened like a folder, and made,
  with a password if wanted.
- **Fonts**: the ones there are, every letter they have, and putting in new ones.
- **Disks**: what is on each drive and how it is doing, emptying one, locking it
  with a password, and writing an image to a stick.
- **Camera**: pictures and films, on only while it is looked at.
- **Paper Scanner**: papers and photos, from the glass or the feeder, on a cable or
  on the network, to PDF, to pictures or straight to the printer; straightened,
  cropped and with the paper made white.
- **Move in**: brings the files and bookmarks of a Windows or a Mac, which is only read.
- **Survival**: guides for a power cut, first aid, water and the rest, each with
  the official page it was read on ([how they are kept](docs/guides.md)); a mode
  that makes the battery last; tools that need no network; and whole books, up
  to all of Wikipedia, to download and read without a connection.
- **Maps**: an area of OpenStreetMap to download, from a few streets to a
  country, and then look at, search, measure and pin with no connection; where
  one is, with a GPS receiver on USB.
- **Models**: language models that run on this computer, with what each size
  takes and whether it fits its memory. They are suggested, searched for on
  Hugging Face or added from a `.gguf` file, and talked to in the terminal.
- **Player**, for films and music: subtitles and sound tracks, chapters, speed,
  a list that goes on by itself, the picture on the record, and the place where
  a long film was left. The keys with a triangle on them work, locked or not.
- **Notes** that save themselves, with things to do to tick off: a text file each,
  in Documents.
- **Pictures**, which also reads HEIC, AVIF and camera raw, and **Monitor**.
- **Store**: programs that do not come with the system, from
  [Flathub](https://flathub.org): Discord, Spotify, Steam, Chrome and a few
  thousand more. Each goes into your own folder, in a box that says what it may
  reach. Opening an installer made for another system finds the same program
  made for this one, and opening a file that nothing here knows finds what opens
  it.
- **Backup**: encrypted copies of the home folder on any drive, made by
  [restic](https://restic.net). One file comes back, or everything, or only what
  is missing, and never over something you have now. When the drive is plugged
  in and the last copy is old, it offers to make another.

### Documents, tables and slides

Three programs for everyday papers. Their files are the usual ones, so they go
to and come from anybody, and what a file has that cannot be written back is
said before it is saved over.

| | |
| --- | --- |
| ![Writer](docs/img/writer.png) | ![Sheet](docs/img/sheet.png) |
| **Writer**: pages, styles, tables, footnotes and contents, with a report to begin with. `.docx`, Markdown, HTML and text; reads `.odt`, `.rtf`, `.doc` and `.pages`. | **Sheet**: three hundred functions, charts, filters and colours that depend on the value. `.xlsx`, `.csv` and `.tsv`; reads `.ods`, `.xls` and `.numbers`. |
| ![Slides](docs/img/slides.png) | ![The findings of a scan](docs/img/sheet-dark.png) |
| **Slides**: thirteen templates, none of which carries a mark of ours, charts, transitions, and a window with the notes and the next slide for whoever talks. `.pptx`; reads `.odp`, `.ppt` and `.key`. | All three in the dark as well, and all three export PDF. |

Thirty free font families come with the system, listed in their own letters and
by kind, and any other that is installed joins them.

### Copy, paste and pictures of the screen

What is copied stays when the program it came from is closed. Super+V shows
what was copied before, to search and paste again; it is kept in memory only,
and what a password manager marks as a secret is not read.

| Key | |
| --- | --- |
| Print | The whole screen, at once |
| Super+Shift+S | A part of it, with arrows, boxes, words, numbers and black bars to draw on it |
| Super+Shift+R | Record the screen, and stop |

A small card over the windows then leads on: draw on it, show it, send it, or
throw it away.

### For programming

Python 3 with pip, venv, pipx and IPython; gcc, make, gdb and git. Local
models with Ollama, and two assistants for the terminal, `pentai` and `hermes`.
None of them starts by itself.

### Drop

Files to and from the phone on the table: the arrows in the tray, or right-click
in Files → Send with Drop.

- **Nothing to install:** the phone's camera reads the code on the screen and
  opens a page that sends and receives. That page is plain HTTP, so use it on a
  network you trust.
- **With [LocalSend](https://localsend.org)**, free for iPhone, Android, Mac,
  Windows and Linux: devices find each other, and the transfer is encrypted.

Nothing arrives without a yes on this machine. The port is closed until Drop is
switched on, opens to local addresses only, and closes again after ten minutes.

## Architecture

```
  greetd  ──autologin──▶  labwc (Wayland compositor)
                              │
                              ▼
                     Symbiote Shell (Qt 6 / QML)
                     ├── QtDBus ──▶ NetworkManager   (Wi-Fi)
                     │              BlueZ            (Bluetooth + pairing agent)
                     │              UPower           (battery)
                     │              logind           (shutdown / restart)
                     └── procfs ──▶ /proc, /sys      (CPU, RAM, thermal, processes)
```

**Wi-Fi and Bluetooth are not reimplemented.** Linux already has NetworkManager
and BlueZ. The shell is a *client* of those daemons over D-Bus, which is what
makes the project tractable at all.

`labwc` was chosen over `cage` once the shell needed to host other windows:
cage displays exactly one fullscreen surface, so a file manager or a browser
had nowhere to go.

### Why Qt instead of Electron

The first shell was Electron. It worked, and it cost 331 MB of RAM across two
processes and a full CPU core to animate the picture in the middle. The Qt port does the
same job in a 3.8 MB binary at ~118 MB. The Electron tree is still in `shell/`
and will be removed once Qt has been proven on real hardware for a while.

## Layout

| Path | What |
| --- | --- |
| `shell-qt/` | The desktop shell: C++ services, QML interface |
| `distro/` | live-build configuration — packages, hooks, session scripts |
| `shell/` | The retired Electron shell, kept until the Qt one is trusted |
| `branding/` | The spider, and `build.py`, which renders every icon and splash from it |
| `build.sh` | Runs inside the build container; produces the ISO |
| `Makefile` | Everything you actually invoke |
| `docs/img/` | The screenshots above, rendered headlessly |

## Building

Requires Docker. live-build mounts loop devices and bind-mounts inside a
chroot, so the build container is `--privileged`; nothing persists from it but
the ISO.

```sh
make iso          # full ISO, ~25 min
make qt-check     # compile the shell and confirm the QML loads, ~3 min
make qt-shot      # render the shell headlessly to shot.png, ~3 min
make vm-run       # boot the ISO in VirtualBox
```

`make qt-shot` exists because looking at the design used to mean building an
ISO and booting a VM — 25 minutes to discover something was invisible. It
renders the same scene graph offscreen in about three.

GitHub builds both. `.github/workflows/shell.yml` compiles the shell, confirms
the QML loads and renders the screenshots on every push that touches
`shell-qt/`; `.github/workflows/iso.yml` builds the ISO on a tag, or on demand
from the Actions tab, and attaches it to a draft release with its `SHA256SUMS`.
A release is something people download and trust, so it waits for a human to
publish it. Before this, the only way to produce an image was `make iso` on
somebody's laptop, which meant the ISO on the releases page could be several
commits behind the source with no way to tell.

```sh
QTSCALE=2 SIZE=1440x900 make qt-shot   # as it looks on a HiDPI panel
OPEN=settings make qt-shot             # with a panel open
OPEN=settings:TASKBAR make qt-shot     # on a particular section
OPEN=launcher:tools make qt-shot       # in the tools drawer
OPEN=media make qt-shot                # volume, brightness and night
OPEN=drop make qt-shot                 # Drop
```

### Changing the mark

`branding/spider.png` is the only drawing. After editing it:

```sh
python3 branding/build.py    # Pillow, numpy, scipy, potrace, fonts-inter
```

That rewrites the icons at every size, the boot splashes, the installer's
images, the lock screen and the wordmark above. The results are committed, so building the ISO
needs none of those tools.

The icons are text: eleven by eleven, in `shell-qt/src/PixelIcons.h`. The window
buttons are drawn on the same grid by `branding/window_buttons.py`.

## Running it

Ready-made images are on the [releases
page](https://github.com/Ian-XG/symbiote-os/releases). Verify what you
downloaded before writing it to anything:

```sh
shasum -a 256 -c SHA256SUMS
```

Flash the ISO to a USB stick (Balena Etcher works; the image is isohybrid).
Secure Boot can stay on: the image starts through Debian's signed loader, from
the stick and once installed.

The desktop opens by itself. The user is `symbiote` and has no password, so the
lock screen opens on Enter. Set one in Settings → Account and it asks for it
from then on; it lasts past a restart if the stick has storage of its own.

### Installing it

**Install System**, in Applications, puts it on a disk, encrypted if you say so.
The passphrase is asked for on the keyboard you chose, and the files the system
starts from are on a partition of their own outside the encryption.
An installed system asks who you are on a screen of its own, and Settings →
Updates looks for what Debian has fixed and installs it. It looks when you press
the button and never by itself: a machine that is used to look at networks
should not talk on one without being asked. A newer Symbiote OS is installed
from the same page, without touching your files, if it is signed by the project.

[Coming from Windows](docs/from-windows.md) and [coming from a Mac](docs/from-mac.md)
go through the whole move, step by step.

**Next to Windows.** Choose *Install alongside*, press the partition to make
smaller in the first bar and move the divider in the second. Windows stays in
the menu the machine starts with, for five seconds. Before that, in Windows:

1. Copy what you cannot lose to another drive.
2. Turn off fast startup (Control Panel → Power Options → Choose what the power
   buttons do) and shut down. With it on, Windows only sleeps, and its partition
   must not be touched.
3. If BitLocker or device encryption is on, have the recovery key at hand, or
   turn it off: a change in how the machine starts can make Windows ask for it.

Kernel command line options, for when the defaults guess wrong:

| Option | Effect |
| --- | --- |
| `symbiote.gl=sw` | Force software rendering (blank screen on boot) |
| `symbiote.gl=hw` | Force hardware rendering |
| `symbiote.scale=2` | Force the interface scale |
| `symbiote.drm=card1` | Pick a specific GPU on a dual-GPU machine |

If the desktop does not appear, Ctrl+Alt+F2 gives a terminal. The logs are
`/tmp/symbiote-session.log` (which GPU was chosen, at what scale) and
`/tmp/symbiote-shell.log`.

## Persistence

A live image forgets everything on reboot. To keep settings and files, give it
the space that is left on the USB stick it runs from, and restart:

```sh
sudo symbiote-persist auto
```

Or a partition of your choosing:

```sh
sudo symbiote-persist list
sudo symbiote-persist init /dev/sdX3          # or --luks to encrypt it
```

Settings state plainly whether persistence is active, because settings that
quietly evaporate are worse than settings that tell you they will.

## Security posture

- Inbound traffic is denied by default (`nftables`); outbound is unrestricted,
  since the toolset exists to reach out. Established connections come back in.
- Drop opens one port to local addresses while it is on. polkit lets the
  operator start and stop that one unit, and no other.
- AppArmor profiles are enabled.
- What opens files from strangers (Reader, Pictures, Player, Archives, Fonts,
  Writer, Sheet, Slides) runs apart: no network, no keys or passwords, no
  browser data, nothing that changes how the session starts, and no starting
  other programs. "Open with" and links are asked of the desktop, which starts
  only what is installed. They can still read and change your documents.
- SSH is masked. There is no remote entry point.
- polkit grants the operator NetworkManager, BlueZ, mounting and ejecting
  drives, installing signed updates, and shutdown — action by action, not a
  blanket yes. Without it the desktop could scan for Wi-Fi networks and never
  join one, because greetd starts the session through seatd rather than logind
  and polkit saw no active session.
- Wi-Fi uses a private address for each network, made up and not the card's own,
  and does not send the machine's name. Each network has a switch for it.
- Live, the desktop opens by itself and the user has no password until you set
  one. Installed, the desktop and the text consoles ask for the one you chose.

## Known gaps

What is left, and what has been seen to work and where, is in
[docs/plan.md](docs/plan.md).

- APFS-formatted drives cannot be read. exFAT and NTFS work.
- Some built-in Bluetooth radios need a firmware blob that Debian cannot
  redistribute; a USB dongle works without it.
- Wi-Fi profiles live in `/etc/NetworkManager/system-connections`, which on a
  live boot is RAM. Networks joined are remembered for the session and lost on
  reboot unless there is a persistence partition. The panel states this rather
  than letting it look like a bug.

## Licence

`SPDX-License-Identifier: MIT OR GPL-3.0-or-later` — take it under either, at
your option. See [LICENSE](LICENSE) for what that covers and what it does not.

Worth knowing before you rely on the GPL half: when a work is offered under
*either* licence, a recipient can simply choose MIT. Dual licensing this way
does not keep derivatives open — it permits closed ones. That is a fine
choice; it is just not copyleft.
