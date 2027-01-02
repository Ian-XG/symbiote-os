# Security tools: what is in the image, and what is not

The image ships the security tools that Debian trixie packages in `main` and
`non-free-firmware`. That is most of the everyday kit — scanners, crackers,
sniffers, the wireless suite — and it installs with no third-party archive and
no vendor blob, which is the whole reason to prefer it.

Some well-known tools are **not in Debian at all**. They are left
out of the package lists rather than named, because live-build hands every line
to `apt` verbatim and one unknown name fails the build a long way from the line
that caused it. `.github/workflows/packages.yml` resolves every list against the
real trixie archive on each change, so a name that has been renamed or removed
is caught in a minute instead of twenty.

## The ones that need root

Wireshark and `tshark` record as the ordinary user, who is in the `wireshark`
group. The other tools that open the network or a disk directly (`tcpdump`,
`masscan`, `bettercap`, `airodump-ng`, `nft` and so on) are run through `sudo`
when typed in a terminal: `/usr/share/symbiote/root-tools.sh` has the list. In a
script, write the `sudo` yourself.

## Wi-Fi and the country

Which 5 GHz channels a radio looks at depends on the country it is in.
`symbiote-country.service` takes it from what the access points in reach
announce, or else from the time zone. Settings, Network, Region shows the one in
use and lets you choose another; so does `sudo symbiote-country --set XX`, with
the two letters of the country, or `auto`.

## Wordlists

`/usr/share/wordlists` gathers the ones that come with the tools: `passwords.txt`
(203,000 of the most used), `john.lst`, `web.txt`, `dirb`, `wfuzz`, `dns.txt` and
`subdomains.txt`.

## Not packaged by Debian — install by hand

These want a vendor installer, a language package manager, or a `git
clone`. None is hard; none is something the image can ship cleanly.

| Tool | How to get it |
| --- | --- |
| **Metasploit** | Rapid7's installer. Not redistributable in Debian. |
| **Burp Suite** | PortSwigger's installer (the Community edition is free). |
| **theHarvester** | `pipx install theHarvester`. |
| **Responder** | `git clone https://github.com/lgandx/Responder`. |
| **CrackMapExec / NetExec** | `pipx install netexec` (NetExec is the maintained fork). |
| **radare2 / rizin** | Neither is in trixie; the image ships `objdump`, `gdb`, `ltrace`, `strace`, `binwalk`. Get radare2 from `git clone https://github.com/radareorg/radare2` or rizin from its `.deb` releases. |
| **wapiti** | `pipx install wapiti3`. |
| **mitmproxy** | `pipx install mitmproxy`. |
| **SecLists** | `git clone https://github.com/danielmiessler/SecLists` — wordlists, not a program. |

## Removed or renamed in trixie

These were named in the original package lists and have since disappeared from
the archive as trixie froze. The build was updated to match — coverage is kept
where another package provides the same files.

| Was | Now |
| --- | --- |
| `bluez-firmware` | adapter firmware now comes from the `firmware-*` packages |

## The two assistants

Neither is a Debian package; both are installed by a hook under
`distro/config/hooks/normal/`, and both need network **at build time** to fetch
their source. A build with no network leaves them out with a warning rather than
shipping a launcher entry that fails when clicked.

- **PentAI** — `0500-pentai.hook.chroot` clones it into a virtualenv at
  `/opt/pentai`.
- **Ollama** — `0600-ollama.hook.chroot` installs the upstream release in
  `/opt/ollama`, checked against its sum, without the CUDA and ROCm runners: it
  uses the processor, or the graphics card through Vulkan. Nothing runs until
  `ollama` or the Models app is used, and then it is confined to the models'
  folder. No model is shipped: Models downloads them and says how large each is.
  Without a persistence partition they are in RAM and gone on reboot.
