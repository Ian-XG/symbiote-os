# Signing a release

An installed system brings itself to a newer version from Settings → Updates. It
takes the desktop package of the latest release only with a signature by the key
it knows. That key belongs to the owner of the project and is made once.

## Making the key

On your own computer, in a terminal:

```sh
ssh-keygen -t ed25519 -N '' -C symbiote-release -f ~/symbiote-release
```

It writes two files:

- `~/symbiote-release` is the secret half. Whoever has it can install anything
  on every Symbiote OS there is. Keep a copy in a password manager or on a drive
  that is not plugged in, and show it to nobody.
- `~/symbiote-release.pub` is the public half.

## Where each half goes

1. The secret half: in the repository on GitHub, Settings → Secrets and
   variables → Actions → New repository secret. The name is
   `SYMBIOTE_SIGNING_KEY` and the value is the whole file, first and last line
   included.
2. The public half: one line in
   `distro/config/includes.chroot/usr/share/symbiote/release-signers`:

   ```
   release@symbiote namespaces="symbiote-desktop" ssh-ed25519 AAAA...
   ```

The build signs the package, checks the signature against that line and puts
both on the draft. Publishing the draft is what offers it to people.

## Changing it

Add the new public half on a second line and publish a version signed with the
old key. Systems that install it know both. The one after that can be signed
with the new key, and the old line taken out.

If the secret half was seen by somebody else, take its line out at once and
publish a new image: systems already installed trust the old key until then.
