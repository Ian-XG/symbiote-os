# Read by every interactive bash, from /etc/bash.bashrc.
#
# These open the network or a disk directly, which only root may do. Typed as
# every guide writes them they stopped at "Operation not permitted", so they are
# run through sudo, for whoever may use it. `command tcpdump` runs the plain one.

if [ "$(id -u)" != 0 ] && id -nG | grep -qw sudo; then
	# Where most of them are. Only the desktop's own terminals had it.
	case ":$PATH:" in
		*:/usr/sbin:*) ;;
		*) PATH="$PATH:/usr/local/sbin:/usr/sbin:/sbin" ;;
	esac

	for _tool in \
		aa-status airbase-ng aireplay-ng airmon-ng airodump-ng airtun-ng besside-ng \
		arpspoof bettercap cryptsetup dnsspoof dsniff ettercap filesnarf \
		hcxdumptool ip6tables iptables macchanger macof mailsnarf masscan mdk4 \
		msgsnarf netdiscover netsniff-ng nft openvpn reaver sshmitm sshow tcpkill \
		tcpnice testdisk trafgen urlsnarf wash webmitm wifite
	do
		# Not for one that is not here: "command not found" says it better.
		type -P "$_tool" >/dev/null && eval "$_tool() { sudo $_tool \"\$@\"; }"
	done
	unset _tool

	# It gives up root before it opens the file it writes to, for an account of
	# its own that may not write in anybody's home.
	tcpdump() { sudo tcpdump -Z "${USER:-$(id -un)}" "$@"; }

	# It looks for the names of the makers in the current folder first, and goes no
	# further when that is a home it may not read.
	arp-scan() {
		sudo arp-scan --ouifile=/usr/share/arp-scan/ieee-oui.txt \
			--macfile=/etc/arp-scan/mac-vendor.txt "$@"
	}

	# Works without root, only not as well, so it does not ask for a password
	# unless the scan needs it.
	nmap() {
		local arg
		if sudo -n true 2>/dev/null; then sudo nmap "$@"; return; fi
		for arg; do
			case $arg in
				-s[SUAFNXMWOYZI]*|-O|-A|-PR|-PE|-PP|-PM|-PU*|-PY*|-PO*|-f|-D|-S|--traceroute|--spoof-mac|--privileged)
					sudo nmap "$@"; return ;;
			esac
		done
		command nmap "$@"
	}

	# Making keys needs nothing.
	wg() {
		case $1 in
			genkey|genpsk|pubkey|-h|--help|help|-v|--version) command wg "$@" ;;
			*) sudo wg "$@" ;;
		esac
	}
fi
