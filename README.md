# gh-dongle — wireless guitar receiver (nRF52840)

A homebrew USB receiver for wireless plastic-instrument guitars, built on a ~€10 Nordic
nRF52840 dongle. It pairs with the guitar over 2.4 GHz and presents to the host as a real
game controller — so you can keep playing even when the original receiver is lost or
unobtainable.

> **Supported guitars**
> - **Guitar Hero Live** (model `0000654`) — works on **PC (Clone Hero)** and **PlayStation 3**
>
> Built to grow: the firmware is structured so other wireless guitars can be added over time.

## What you need
- A **Nordic nRF52840 Dongle (PCA10059)** — about €10 (Mouser, DigiKey, …)
- A supported wireless guitar (currently **Guitar Hero Live**, model `0000654`)

That's it — no soldering, no programmer. A new dongle flashes over USB.

## Install
1. Download **`gh-dongle-dfu.zip`** from the latest **[Release](../../releases)** (don't unzip it).
2. Install Nordic's command-line tool **[nrfutil](https://www.nordicsemi.com/Products/Development-tools/nRF-Util)**,
   then add the DFU command once:
   ```sh
   nrfutil install nrf5sdk-tools
   ```
3. Plug in the dongle and press its small **RESET** button (the one on the side). The red LED
   starts pulsing slowly — the dongle is now in bootloader mode and appears as a serial port:
   - **Windows:** `COM3`, `COM4`, … (see Device Manager → Ports)
   - **macOS:** `/dev/cu.usbmodem…` (run `ls /dev/cu.usbmodem*`)
   - **Linux:** `/dev/ttyACM0` (run `ls /dev/ttyACM*`)
4. Flash it, using your port:
   ```sh
   nrfutil nrf5sdk-tools dfu usb-serial -pkg gh-dongle-dfu.zip -p <port>
   ```
   It finishes with `Device programmed.`
5. Plug the dongle into your PC or console, power on the guitar — you're playing.

> **Why not nRF Connect Programmer?** Programmer (tested with v4.8.1) can't flash this
> firmware: for an application-only image it builds a DFU init packet without the
> firmware-type field, and the dongle's bootloader rejects it with `InitCommandInvalid`.
> It also won't write `.zip` packages to the dongle. Use nrfutil as above.

## Works on
- ✅ **PC** — Clone Hero
- ✅ **PlayStation 3**
- ➕ **Wii U** — expected to work (untested)

## More
- Build it yourself: [`firmware/`](firmware/)
- How the wireless link works: [`docs/protocol.md`](docs/protocol.md)

## Credits
Thanks to the plastic-instrument community — [Santroller](https://github.com/sanjay900/Santroller)
and [PlasticBand](https://github.com/TheNathannator/PlasticBand) — for documenting how these
controllers talk to consoles.

## License
MIT — see [LICENSE](LICENSE).
