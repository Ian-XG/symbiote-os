# When the files the system starts from are inside the encryption, the boot
# loader opens the disk, and it cannot read keys made with Argon2. That happens
# when somebody lays out the disk by hand without a /boot, or on an old disk
# with no room for one. Their key is made the way the boot loader reads.
import libcalamares


def pretty_name():
    return "Checking the encryption"


def run():
    parts = libcalamares.globalstorage.value("partitions") or []

    def locked(where):
        return [p for p in parts if p.get("mountPoint") == where and p.get("luksMapperName")]

    # The one with /boot on it, or / when there is no other.
    inside = locked("/boot") if any(p.get("mountPoint") == "/boot" for p in parts) else locked("/")
    for p in inside:
        # The older kind has no such choice, and needs nothing done.
        try:
            libcalamares.utils.host_env_process_output(["cryptsetup", "isLuks", "--type", "luks2", p["device"]])
        except Exception:
            continue
        try:
            libcalamares.utils.host_env_process_output(
                ["cryptsetup", "luksConvertKey", "--batch-mode", "--key-file", "-",
                 "--pbkdf", "pbkdf2", "--hash", "sha256", p["device"]],
                None, p["luksPassphrase"])
        except Exception as e:
            libcalamares.utils.warning("symbiote-luks: {!s}".format(e))
            return ("The encryption could not be set up",
                    "The boot loader would not be able to open {!s}. Go back and add a /boot "
                    "partition that is not encrypted.".format(p["device"]))
    return None
