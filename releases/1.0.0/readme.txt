msi4nt 1.0.0
Message-signaled interrupts (MSI / MSI-X) for Windows 2000 and XP
drivers, with an API shaped like Vista's IoConnectInterruptEx.

WHAT IT IS

  msi4nt.h is a C header that a driver compiles into itself to connect
  its own device's MSI or MSI-X. Nothing is installed: a driver built
  with it carries its own copy. It does nothing for a driver that was
  not written for it.

  The demo in sample\ shows it working on a USB 3 (xHCI) card: a driver
  that takes one controller, and a window, MSI4NT Monitor, that shows
  its interrupts arriving. While the demo runs on a controller, that
  controller's USB ports do nothing.

FOR DRIVER AUTHORS

  Read docs/using/getting-started.md and docs/using/developer-guide.md
  in the repository below.

THE DEMO

  Windows 2000 or XP, 32-bit, with an APIC-mode HAL. Keyboard and mouse
  on PS/2 or USB 2, never on a USB 3 controller.
  The 32-bit demo requires the MSI4HLPR.SYS lookup helper from the
  same source version. Build it with src\helper\build.cmd and follow
  the standalone install instructions in src\helper\msi4hlpr.inf on
  the demo system before installing the demo driver.
  Install: Device Manager > the USB 3 controller > Update Driver >
  Have Disk > sample\msgdemo.inf. Then run sample\M4NMON.EXE.
  Windows may later give the demo to other USB 3 controllers by itself.
  Remove: uninstall every "MSI4NT Monitor demo" device, then run
  sample\msgclean.cmd as an administrator (XP; on 2000 delete the same
  things by hand, as docs/using/msi4nt-monitor.md, "Removing it", says),
  and give each controller its own USB 3 driver again.

FILES

  msi4nt.h           the library, version 1.0.0
  sample\msgdemo.sys the demo driver
  sample\msgdemo.inf its INF
  sample\M4NMON.EXE  MSI4NT Monitor
  sample\msgclean.cmd removes what the demo's install left Windows (XP)
  LICENSE            the Mozilla Public License 2.0
  LICENSE-docs.md    the licence of the documentation
  readme.txt         this file
  SHA256.TXT         the SHA-256 of every other file here

LICENCE

  msi4nt.h and everything in sample\ are under the Mozilla Public License 2.0
  (LICENSE).

SOURCE AND DOCUMENTATION

  https://github.com/Retro-Driver-Consortium/rdc-lib-msi4nt
  This release was built from tag v1.0.0 (2026-11-29).

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
