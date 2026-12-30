# What is left before this counts as finished

The desktop is finished when somebody who has never seen it can put it on a
machine, use it every day and keep it safe without opening a terminal, and when
everything below has been seen to work on a real machine and not only in a
virtual one.

A line is ticked when it has been watched happening, and the words after it say
where. Being written is not enough.

## 1. Start

- [x] Starts from a stick with Secure Boot on — virtual machine
- [x] Says its own version everywhere — read from the image by the build
- [ ] Starts with Secure Boot on, on a real machine
- [ ] Wi-Fi on 5 GHz, on the machine it was missing on

## 2. Install

- [x] A whole disk, encrypted — virtual machine
- [x] Its passphrase is asked for on the keyboard that was chosen, and a mistake
      can be made — virtual machine, with symbols in it
- [x] The same on the screen that asks for it now, in a system installed from
      the image — virtual machine
- [x] The installer types on the keyboard chosen in it, so that the password and
      the passphrase are the ones on the keys — virtual machine
- [x] Beside another system that is already there, encrypted, with the files of
      the other one the same afterwards and both in the menu — virtual machine,
      on a disk laid out as Windows leaves it
- [ ] The same beside a real Windows
- [x] The menu of an installed system is ours, put there by the installer, and
      black and white where it is only text — virtual machine
- [x] The installed system starts with Secure Boot on — virtual machine
- [x] It asks who you are, and signs out and in again — virtual machine
- [x] The password is changed from Settings, and the lock screen takes the new
      one — virtual machine
- [x] The text consoles ask for a password, on the keyboard that was chosen —
      virtual machine

## 3. Every day

- [x] Files, Editor, Calculator, Pictures, Monitor, Scan, Writer, Sheet and
      Slides open, work and close without an error — build container
- [x] Copy history, pictures of the screen, night colours — build container
- [x] Other scripts and emoji have letters — in the package lists
- [x] What was not saved is asked about before logging out, restarting or
      shutting down, and offered back after a crash — build container
- [x] A full disk, a low battery and a session that keeps nothing say so before
      something is lost — build container
- [x] Copies on a drive, encrypted, and getting one file or all of them back —
      build container, with the real restic
- [x] The same from a live session onto a stick as it comes from the shop
      (FAT) — virtual machine
- [x] The button on the machine opens the session menu — virtual machine
- [ ] Sleep and wake with the lid, on a real machine
- [ ] Two screens, plugged in and out while working
- [ ] A phone's hotspot, headphones and a mouse over Bluetooth
- [x] An encrypted stick opened from Files — virtual machine

## 4. Keep it safe

- [x] Looking for updates and installing them from Settings — against a
      stand-in for apt
- [ ] The same on an installed machine with Debian's own servers
- [x] Permissions given one action at a time — 32 cases against the rules
- [x] The desktop updates itself too, from the releases, if they are signed —
      53 checks on a copy of the system, with 13 things that must be refused,
      and once on the running 2.8 image, started by the ordinary user
- [ ] The signing key is made and kept by the owner: see docs/signing.md. Until
      then a new version is announced and not installed.

## 5. The kit

- [ ] Each wireless tool with a card that can listen
- [ ] hashcat with a graphics card
- [ ] Every entry in Tools opens and shows its help

## Decided against, for now

- **Printing.** It would bring a service that listens and a few dozen packages,
  on an image whose promise is that nothing listens. `sudo apt install cups`
  adds it to an installed system.
- **Reading APFS drives.** What there is for it on Linux is experimental.

## How a version gets out

1. The change goes to a branch, and the checks on GitHub pass.
2. An image is built from it, and started: live, installed, and with Secure Boot.
3. The branch is joined to `main`, and the image is built again as a draft
   release with its checksum.
4. A person downloads the draft, starts a machine with it, and publishes it.
