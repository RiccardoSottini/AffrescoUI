# Shared

What the programs in `apps/` and `examples/`, the command line and the tests share: plain helpers of a program, not
the library's.

| File | What it is |
|---|---|
| `Assets.hpp` | Where the programs find the apps and fonts: this source tree's `examples/`, or `assets/` next to the program in a release |
| `Templates.hpp` | The templates' names and folders, read from [`../../examples/templates.lisp`](../../../examples/templates.lisp) |
| `MirrorLink.hpp`, `.cpp` | Keeps a device connected to the computer whose app it shows: the code once, then the ticket, tried again when the connection is lost. The browser, the player and the launcher give it their network and their words |
| `MirroredApp.hpp`, `.cpp` | An app of another computer as this device shows it: `MirrorLink` and the library's `DeviceMirror`, joined |
| `MirrorLimits.hpp` | What an app that runs on another computer may do on this device |
| `SocketDir.hpp` | The checks on the socket folder, shared by the host, Forge and the CLI |
