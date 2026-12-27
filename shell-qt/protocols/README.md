# Vendored Wayland protocols

## wlr-foreign-toplevel-management-unstable-v1.xml

From <https://gitlab.freedesktop.org/wlroots/wlr-protocols>, MIT licensed
(© 2018 Ilia Bozhinov). sha256 begins `4ecc4588858e29fe`.

Vendored because Debian does not package `wlr-protocols`, and this is the only
way for the shell to learn what windows are open. The standardised successor,
`ext-foreign-toplevel-list-v1`, *is* packaged — but it is list-only: it can
report a window's title and never focus it. A taskbar that shows you a window
and cannot switch to it is a label, not a taskbar.

labwc 0.8.3 implements both.

## wlr-layer-shell-unstable-v1.xml

Same project, MIT licensed (© 2017 Drew DeVault), taken unchanged from labwc
0.8.3's own copy. sha256 begins `996b8c66e1c2276c`.

It is how a panel tells the compositor to keep maximised windows off it. See
`src/WorkArea.h` for why the shell needs it without being a panel itself.

## wlr-gamma-control-unstable-v1.xml

Same project, MIT licensed (© 2015 Giulio Camuffo, © 2018 Simon Ser), taken
unchanged from the wlroots 0.17.1 source. sha256 begins `27eb8803b65cfa75`.

Night shift and the blue light filter are set with it. See `src/NightLight.h`.

## wlr-data-control-unstable-v1.xml

Same project, MIT-style licence in the file (© 2018 Simon Ser, © 2019 Ivan
Molodetskikh), taken unchanged from the wl-clipboard 2.2.1 source. sha256
begins `5ac39552975b28d0`.

What has been copied is read and offered again with it. See
`src/ClipboardService.h`.

Not hand-written. A protocol XML with a wrong opcode does not fail to build,
it fails at runtime by killing the client with a protocol error.
