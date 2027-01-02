# Coming from a Mac

The order matters: nothing of macOS is erased until the last step, and up to
there you can always go back.

## 1. Which Mac

| | |
| --- | --- |
| With an Intel processor, up to 2017 | Yes. Wi-Fi, the camera and sound depend on the model: look at them from the stick first |
| With an Intel processor and the T2 chip, 2018 to 2020 | Not yet as your only system. The keyboard, the touchpad, Wi-Fi and sound of the laptops need drivers that Debian does not have |
| With an M1, M2 or later | No. The system is for Intel and AMD processors |

The Apple menu → *About This Mac* says which one it is. Another computer is fine too: your
things come over on a drive.

On a Mac with a T2, starting from a stick has to be allowed first, in
*Startup Security Utility*, which is in the recovery system (Command + R while it
starts).

## 2. Before anything

- **Copy what you cannot lose** to an external drive, and open a few of the files
  from there: Documents, Desktop, Pictures, Downloads.
- **iCloud**: what is only there is not on the disk. Turn off *Optimize Mac
  Storage* and wait for it all to come down, or download it from `icloud.com`.
- **Photos**: in the Photos app, *File → Export → Export Unmodified Originals*
  gives plain files with their names and dates.
- **Passwords**: export them from Passwords or from the browser. Nothing outside
  macOS can read its keychain.
- **Mail, Contacts and Calendar**: with an account (iCloud, Google, Outlook) they
  are there when you sign in. Otherwise export them: `.mbox`, `.vcf` and `.ics`.

## 3. Look at your programs

| You use | Here |
| --- | --- |
| Pages, Numbers, Keynote | **Writer**, **Sheet** and **Slides** open them, and save as `.docx`, `.xlsx` and `.pptx` |
| Preview | **Reader** and **Pictures** |
| Finder, Spotlight | **Files**, and the search of the launcher |
| Notes, Calendar, Clock, Calculator, Photo Booth | **Notes**, **Calendar**, **Clock**, **Calculator**, **Camera** |
| Image Capture, scanning in Preview | **Paper Scanner** |
| QuickTime Player, Music with your own files | **Player** |
| Time Machine | **Backup**, which makes copies of its own. Those of Time Machine are not read |
| Disk Utility, Activity Monitor, Screenshot, TextEdit | **Disks**, **Monitor**, **Capture**, **Editor** |
| AirDrop | LocalSend, free for iPhone and everything else |
| Touch ID | The password: the reader of a Mac has no driver here |
| Safari | Firefox. **Move in** brings the bookmarks |
| Mail | Thunderbird, in the Store |
| iMovie, Final Cut | Kdenlive, Shotcut |
| GarageBand, Logic | Ardour, LMMS: other programs, not the same ones |
| iMessage, FaceTime | There is none. A FaceTime link opens in Chrome |

**The keys.** *Settings → Keyboard → As on a Mac*: Command copies, pastes,
saves and closes, and in a terminal Control is still Control.

## 4. Live from the stick for a few days

Everything works without touching the disk. Check, on your own machine: Wi-Fi,
Bluetooth, sound and microphone, camera, the light of the screen, closing the lid
and a second screen. What does not work here will not work installed either.
*Settings → Hardware* says which part has no driver, and its *Save* writes the
list in Documents, to send when asking for help.

## 5. Bring your things

**Move in** finds the disk of the Mac, or one you plug in, and copies from it
Desktop, Documents, Pictures, Movies, Music, Downloads and the bookmarks of
Safari and the other browsers.

- The disk is only read, in HFS+ or APFS.
- One locked with FileVault asks for the password you sign in with on that Mac.
- The disk inside a Mac with a T2 or an M1 or later is tied to that machine.
  Copy your things to an external drive, from macOS.

Do it in the installed system. What is brought to a stick is gone when it is
turned off.

## 6. Next to macOS first

In macOS, *Disk Utility → Partition*, add a **partition** (not a volume) of 50 GB
or more, in *MS-DOS (FAT)*. In the installer choose *Replace a partition* and
press that one, and no other. Holding Option while the Mac starts asks which
system. When you notice that you have not started macOS for some weeks, install
again with *Erase disk*, with your copy made.

This last step has not been tried by the project on a real Mac yet.
