# Advanced Usage

## USB console with the Robin link connected

> [!CAUTION]
> **Disconnect the camera module's Mini-360 buck BEFORE you plug the ESP32's USB into a PC.**
> **Reconnect the Mini-360 only AFTER you have unplugged the USB.**
> **Never have the link power (15 V through the Mini-360) and the PC's USB connected at the same time:** both would
> feed the module's 5 V rail and can destroy the PC's USB port, the buck or the ESP32. There is no protection circuit
> for this.

The bridge has a line-based command console on the ESP32-S3's own USB port. It lets a PC at home keep only that one
cable in, with the Robin still linked to the ESP32 by the usual cable, and trigger updates of both boards from the PC:
`status`, `update robin --yes` and so on. This is an exception to the normal rule (README Safety: unplug the ESP32's
USB while the Robin link is connected), so the wiring changes first.

### Normal power path

The camera module is powered from the link: the link cable's VBUS carries 15 V from the Robin side, the module's
Mini-360 buck makes 5.1 V of it, and that 5 V rail feeds the ESP32 and the ULN2003 with the focus motor:

```
link VBUS 15 V  ->  Mini-360 (5.1 V)  ->  module 5 V rail  ->  ESP32 + ULN2003 / focus motor
link TX, RX     ->  ESP32 GPIO41 / GPIO42 (the Robin UART)
link GND        ->  module ground
```

The Robin <-> ESP32 link runs through your plain USB-C breakout PCB (it is not USB, only the connector).

### USB console wiring

> [!CAUTION]
> **Step 1 is always: disconnect the Mini-360.** Unplug it (or cut its input or output connection) so nothing from the
> 15 V link reaches the module's 5 V rail. Only then plug the USB in. When you are done: unplug the USB first, then
> reconnect the Mini-360.

1. Power the Robin off.
2. **Disconnect the Mini-360** in the camera module (its 15 V input or its 5 V output), so the module's 5 V rail is no
   longer fed from the link.
3. Leave the link's **TX, RX and GND** connected: the UART needs the common ground. Nothing else of the link carries
   power to the module now.
4. Plug the ESP32's own USB-C port into the PC. The ESP32 now runs from the PC's USB 5 V.
5. Power the Robin on. The bridge talks to it over the link as always.

Going back to normal use: unplug the USB from the PC (or the ESP32), then reconnect the Mini-360, then use the rig as
usual.

Things to keep in mind in this mode:

- **The focus motor** also runs from the PC's USB 5 V now. A 28BYJ-48 draws about 200-300 mA, plus the ESP32 and
  camera: keep the focus idle, or check what the PC port can deliver (a USB 2.0 port is rated 500 mA).
- **Never connect the link power and the PC USB at the same time** (see the warnings above).
- The console never touches the Robin UART directly: it calls the same update code as the phone page.

### The console

Opening the port does not reset the board as long as DTR and RTS stay low (the tool below does that; a plain serial
monitor that toggles them can reset the ESP32 or put it into download mode). Lines end with Enter.

| Command | What it does |
| --- | --- |
| `help` | The command list. |
| `status` | Both boards' versions, official or custom build, the update channel, WiFi and internet, the mount state. |
| `channel stable` / `channel beta` | Shows or sets the update channel (the phone shows the same setting). |
| `update check` | Looks up the channel's latest release for the bridge, then the Robin. |
| `update bridge --yes` | Installs the channel's latest bridge release from GitHub (official bridges only). |
| `update robin --yes` | Saves the Robin's settings to the card, then installs its latest release through the OAFE loader; `--card` uses the image already on the card. |
| `progress` | Phase and percent of both update jobs. |
| `log [n]` | The last n bridge log lines (default 20). |
| `wifi` / `wifi join <name>` | The saved networks (never a password) / moves one to the top so the bridge joins it next. |
| `reboot --yes` | Restarts the bridge once the mount is quiet. |

Without `--yes` an install or reboot only says what it would do. `--downgrade` allows an older or equal version (like
the page's confirm). The same rules as the phone apply: nothing installs while the mount moves or tracks, or a session,
plate solve, guiding or autofocus runs; a **custom build** gets no update this way either (use the
[Installer](Installer)). The bridge needs internet for GitHub: join it to a saved network (`wifi`).

From a PC with the repository: `.venv/Scripts/python.exe tools/oafe_console.py` (interactive) or one command at a
time, e.g. `tools/oafe_console.py update robin --yes`. It finds the ESP32 by its USB IDs (`--port COMx` to choose)
and needs pyserial (the project's `.venv` has it).

See also: [Updates](Updates), [Hardware](Hardware) (camera module power), and `tools/ota.py` for the same updates over
WiFi ([Contributing](Contributing#flashing-while-you-develop)).
