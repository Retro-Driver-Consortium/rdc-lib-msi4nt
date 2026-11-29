# Getting started

This page takes you from nothing to a USB 3 card whose interrupts arrive
as messages through msi4nt, and back again. It uses the demo that comes
with msi4nt, MSI4NT Monitor: a small driver that takes one USB 3 (xHCI)
controller and connects its interrupt through msi4nt, and a window that
shows the interrupts arriving. Every detail of the demo is on its own
page, [MSI4NT Monitor](msi4nt-monitor.md); this page is the short path
through it.

The demo is not a USB driver. While it runs on a controller, that
controller's USB ports do nothing.

## 1. What you need

| | |
|---|---|
| Windows | 2000 or XP, 32-bit, or XP x64 (build the demo with `build.cmd amd64`, step 2). Messages arriving through the demo are recorded on XP only so far, on one laptop; not yet on 2000 |
| HAL | an APIC-mode HAL: Device Manager > Computer says "ACPI Multiprocessor PC" or "ACPI Uniprocessor PC". "Standard PC" and "Advanced Configuration and Power Interface (ACPI) PC" run the interrupt controllers in PIC mode, where msi4nt cannot deliver MSI |
| A card | a PCI Express USB 3 card with MSI or MSI-X: Renesas (NEC) uPD720201 / uPD720202, ASMedia ASM1042 / ASM1142 and VIA VL805 cards are common |
| Keyboard and mouse | on PS/2 or on a USB 2 port, never on an xHCI controller: the demo may take every xHCI controller of the machine (step 3) |
| To build | on any Windows PC: Visual C++ 6.0 and the Windows 2000 DDK ([build and test](../contributing/build-and-test.md), "Toolchains"), by default in `tools\MSVC600` and `tools\ntddk` of the repository, or wherever `MSVC6_ROOT` and `DDK_ROOT` say |

## 2. Build the demo

From the repository's root, in a command prompt:

```
src\samples\demo\build.cmd x86
```

`out\demo\` then holds the four files the next steps use:
`msgdemo.sys` (the driver), `msgdemo.inf`, `M4NMON.EXE` (the window)
and `msgclean.cmd` (the clean-up of step 6). Copy them to a folder on
the test machine. For XP x64 build with `build.cmd amd64` (WDK 7.1 in
`WDK71_ROOT`); the same four files are then in `out\demo\amd64\`.

## 3. Give the demo one controller

**Read this first.** The demo's INF matches every xHCI controller.
Once it is installed, Windows may give it, without asking, to any other
xHCI controller that has no better driver, including one plugged in
later; the install leaves Windows a copy of the INF that keeps doing so
until step 6 removes it.

On XP: Device Manager > the USB 3 controller (with no driver it is
"Universal Serial Bus (USB) Controller" under "Other devices") > Update
Driver > "No, not this time" > "Install from a list or specific
location (Advanced)" > "Don't search. I will choose the driver to
install." > "System devices" > **Have Disk** > the folder with
`msgdemo.inf` > "MSI4NT Monitor demo (USB 3 xHCI controller)" > Next >
Finish. The steps for 2000 are in
[MSI4NT Monitor](msi4nt-monitor.md), "Installing the driver".

## 4. Tell msi4nt where the interrupt comes from

Run `M4NMON.EXE`. The window lists the controller.

The demo tries the controller's own line first when it can treat it
as private. For a line marked shared, or after a safe refusal,
the demo looks for a free ISA IRQ. The controller can run on that
IRQ even when it shares its PCI line with another device. If the
demo cannot claim an IRQ, its log gives the reason for each candidate.

If Device Manager > the controller > Resources shows that no other
device uses the controller's IRQ, you can set `PinPrivate` = 1 (DWORD)
in the demo's driver key and disable and enable the device to try
that line first. See [MSI4NT Monitor](msi4nt-monitor.md#pinprivate).

On XP a built-in controller with no interrupt line goes straight to
the ISA claim. On 2000 such a controller does not start.
See [MSI4NT Monitor](msi4nt-monitor.md#a-controller-with-no-interrupt-line).

## 5. Watch the interrupts arrive

The controller's row should say `MSI` (or `MSI-X`) and "Running".

- **Fire interrupt** makes the controller interrupt once: Interrupts
  goes up by one and Last cause says "Command completion".
- Plugging a USB device into the card counts as a port change.
- The lower list, "msi4nt clients", shows what every driver's copy of
  msi4nt last reported, the demo's included: its state, where its
  interrupt comes from, its vector, and the last call with its status.
  It needs no demo driver, so it works for your own driver too.

What each column and status means: [MSI4NT Monitor](msi4nt-monitor.md),
"What the window shows".

## 6. Remove it

1. Device Manager > System devices: for **every** "MSI4NT Monitor demo
   (USB 3 xHCI controller)" entry, Uninstall.
2. Delete what the install left Windows, or it gives the demo to the
   next xHCI controller it finds. On XP: run `msgclean.cmd` as an
   administrator (`msgclean.cmd check` only lists what is left). On
   2000, which has no `reg.exe`, do it by hand with regedit and Explorer
   as [MSI4NT Monitor](msi4nt-monitor.md), "Removing it", says.
3. Action > Scan for hardware changes, then give each controller its own
   USB 3 driver again (2000 and XP have none of their own). Only then do
   its USB ports work.

## 7. If something is not right

- The status line names the step that stopped and msi4nt's own status
  in capitals, such as `HAL_UNSUPPORTED` (a PIC-mode HAL) or
  `NO_MSI_CAP` (the card has no MSI). The table is in
  [MSI4NT Monitor](msi4nt-monitor.md), "What the window shows".
- **Copy all** puts the whole view on the clipboard; `M4NMON /save
  <file>` writes the same text to a file. Send that text, with the
  card's maker and model, the machine's board and the HAL, with a
  report.

## Next

To use msi4nt in your own driver, read the
[developer guide](developer-guide.md).
