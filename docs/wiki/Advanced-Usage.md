# Advanced Usage

## USB console with the link cable connected

> [!CAUTION]
> **Disconnect the camera module's Mini-360 buck BEFORE you plug the ESP32's USB into a PC.**
> **Reconnect the Mini-360 only AFTER you have unplugged the USB.**
> **Never have the link power (15 V through the Mini-360) and the PC's USB connected at the same time:** both would
> feed the module's 5 V rail and can destroy the PC's USB port, the buck or the ESP32. There is no protection circuit
> for this.

The Link has a line-based command console on the ESP32-S3's own USB port. It lets a PC at home keep only that one
cable in, with the Drive still linked to the ESP32 by the usual cable, and trigger updates of both boards from the PC:
`status`, `update drive --yes` and so on. This is an exception to the normal rule (README Safety: unplug the ESP32's
USB while the Drive link is connected), so the wiring changes first.

### Normal power path

The camera module is powered from the link: the link cable's VBUS carries 15 V from the controller side, the module's
Mini-360 buck makes 5.1 V of it, and that 5 V rail feeds the ESP32 and the ULN2003 with the focus motor:

```
link VBUS 15 V  ->  Mini-360 (5.1 V)  ->  module 5 V rail  ->  ESP32 + ULN2003 / focus motor
link TX, RX     ->  ESP32 GPIO41 / GPIO42 (the controller UART)
link GND        ->  module ground
```

The Drive <-> ESP32 link runs through your plain USB-C breakout PCB (it is not USB, only the connector).

### USB console wiring

> [!CAUTION]
> **Step 1 is always: disconnect the Mini-360.** Unplug it (or cut its input or output connection) so nothing from the
> 15 V link reaches the module's 5 V rail. Only then plug the USB in. When you are done: unplug the USB first, then
> reconnect the Mini-360.

1. Power the Drive off.
2. **Disconnect the Mini-360** in the camera module (its 15 V input or its 5 V output), so the module's 5 V rail is no
   longer fed from the link.
3. Leave the link's **TX, RX and GND** connected: the UART needs the common ground. Nothing else of the link carries
   power to the module now.
4. Plug the ESP32's own USB-C port into the PC. The ESP32 now runs from the PC's USB 5 V.
5. Power the Drive on. The Link talks to it over the link as always.

Going back to normal use: unplug the USB from the PC (or the ESP32), then reconnect the Mini-360, then use the rig as
usual.

Things to keep in mind in this mode:

- **The focus motor** also runs from the PC's USB 5 V now. A 28BYJ-48 draws about 200-300 mA, plus the ESP32 and
  camera: keep the focus idle, or check what the PC port can deliver (a USB 2.0 port is rated 500 mA).
- **Never connect the link power and the PC USB at the same time** (see the warnings above).
- The console never touches the controller UART directly: it calls the same update code as the phone page.

### The console

Opening the port does not reset the board as long as DTR and RTS stay low (the tool below does that; a plain serial
monitor that toggles them can reset the ESP32 or put it into download mode). Lines end with Enter.

| Command | What it does |
| --- | --- |
| `help` | The command list. |
| `status` | Both boards' versions, official or custom build, the update channel, WiFi and internet, the network facts (station and access point address, radio channel, station signal, the WiFi power-save mode), the WebSocket clients and how many were kicked or refused since boot, the mount state, free memory (internal RAM, PSRAM: what an HTTPS update needs). |
| `channel stable` / `channel beta` | Shows or sets the update channel (the phone shows the same setting). |
| `update check` | Looks up the channel's latest release for the Link, then the Drive. |
| `update all --yes` | Both parts to the channel's latest release, the Drive first: both images downloaded and checked, then the Drive, then the Link restarts; a part already on it is skipped, a failed step leaves the Link as it was (`--downgrade` to go back to an older release). |
| `update link --yes` | Installs the channel's latest OAFE Link release from GitHub (official builds only; `update bridge` still works). |
| `update drive --yes` | Saves the Drive's settings to the card, then installs its latest release through the OAFE loader; `--card` uses the image already on the card (`update robin` still works). |
| `progress` | Phase and percent of both update jobs; `"all"` shows Update all's step, its name and percent. |
| `log [n]` | The last n Link log lines (default 20). Sessions, stacks, plate solves, guide loops and autofocus runs log `heap <step>: internal free ... largest ... DMA ..., PSRAM free ... largest ...` at their start and end (each session's `session.txt` has the same lines). |
| `wifi` (or `wifi list`) / `wifi join <name>` | The saved networks (never a password) and the network facts / joins one, as the LCD's Saved networks list: it goes to the top of the list, and a link to another network is dropped for a round once the mount rests and no session, download or update runs (within a minute). |
| `wifi scan` | The networks in range, strongest first (up to 12, with signal, channel, open or secured, and `(saved)`). One scan of a few seconds; refused while the mount moves, a session, download or update runs, a phone is on the Link's own WiFi, or the Link is searching or joining itself. The names stay on the console, never in the log. |
| `wifi add <name> <password>` | Saves a network, the same list and rules as the phone's Settings > Network (name 1 to 32 characters, password empty or 8 to 63 printable ASCII, at most five networks; a name already saved gets the new password). Put a name or password with spaces in double quotes, and `""` for an open network: `wifi add "Phone hotspot" "my pass 123"`. A name or password that itself holds a double quote has to be saved from the phone. The new network goes last in the list; `wifi join <name>` puts it first. The password is never printed or logged by the Link, but your terminal and shell history show what you type: with `tools/oafe_console.py wifi add <name>` (no password) the tool asks for it without echo, so it is in neither the shell history nor the process list; typing it on the command line (one-shot `wifi add <name> <password>`) leaves it in both. |
| `wifi remove <name>` (or `wifi forget`) | Removes a saved network (the whole rest of the line is the name; one pair of double quotes around it is dropped, also for `wifi join`). Refused for an unknown name, and for the only network while Own WiFi is Off, like the page. |
| `ping [IPv4 address] [count]` | ICMP echo from the Link's station: default the hotspot's gateway, 10 times (1 to 30), one a second; prints each reply (or timeout) and at the end `sent, received, loss, min/avg/max`. Refused while the station is not joined, a run is going, or an update or a file download runs (the raw socket is held for the whole run). It runs in its own task, so the console stays responsive; only IPv4 addresses are taken, names are not resolved (a pure number alone is the count). |
| `wifi own [auto\|on\|off]` | Shows Own WiFi, or sets it. The setting lives on the Drive (its LCD: Settings > Network), so a set needs the Drive to answer; the Link follows within a second. |
| `wifi txpower [2..20]` | Shows the radio's transmit power, or sets it in dBm (runtime only: the WiFi driver may reset it when WiFi restarts; `status` shows the live value). For network diagnosis. |
| `cam off` / `cam on` | Stops the camera completely (the sensor is deinitialised, the live view closes) / starts it again. For finding network stalls; `cam off` is refused (with the reason) while a session, plate solve, autofocus, dark frames or guiding runs. The Camera page then shows the camera as failed ("off"); its Retry button, like `cam on`, starts it. |
| `prime` / `prime clear` | Shows whether a controlling phone is stored and connected and whether another phone is asking for control / forgets it, so the next phone that opens the page takes control ([One controlling phone](Link-and-Phone-Guide#one-controlling-phone)). |
| `reboot --yes` | Restarts the Link once the mount is quiet. |

Without `--yes` an install or reboot only says what it would do. `--downgrade` allows an older or equal version (like
the page's confirm). The same rules as the phone apply: nothing installs while the mount moves or tracks, or a session,
plate solve, guiding or autofocus runs; a **custom build** gets no update this way either (use the
[Installer](Installer)). The Link needs internet for GitHub: join it to a saved network (`wifi`).

From a PC with the repository: `.venv/Scripts/python.exe tools/oafe_console.py` (interactive) or one command at a
time, e.g. `tools/oafe_console.py update drive --yes`. It finds the ESP32 by its USB IDs (`--port COMx` to choose)
and needs pyserial (the project's `.venv` has it).

See also: [Updates](Updates), [Hardware](Hardware) (camera module power), and `tools/ota.py` for the same updates over
WiFi ([Contributing](Contributing#flashing-while-you-develop)).
