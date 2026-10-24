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
1. Download the latest firmware from the **[Releases](../../releases)** page.
2. Install **[nRF Connect for Desktop](https://www.nordicsemi.com/Products/Development-tools/nrf-connect-for-desktop)** and open its **Programmer** app.
3. Plug in the dongle and press its small **RESET** button — it shows up in the Programmer.
4. Select the firmware file and click **Write**.
5. Plug the dongle into your PC or console, power on the guitar — you're playing.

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
