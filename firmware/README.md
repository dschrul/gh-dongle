# Firmware

Source for the wireless-guitar receiver firmware. Targets the **Nordic nRF52840 Dongle
(PCA10059)**. The current build supports the Guitar Hero Live guitar (model `0000654`) and
works on PC (Clone Hero) and PS3 from one binary.

**Most people don't need this** — grab a prebuilt binary from the
[Releases](../../releases) page and flash it (see the top-level README).

## Build from source

Built from the **Nordic nRF5 SDK 17.1.0** `gzll_ack_payload` host example with the USB HID
stack merged in. Toolchain: GNU Arm `arm-none-eabi-gcc` **13.3** (the SDK's toolchain — not
the Zephyr `arm-zephyr-eabi`, which uses picolibc and won't link).

1. Download [nRF5 SDK 17.1.0](https://www.nordicsemi.com/Products/Development-software/nRF5-SDK) and unpack it.
2. In `examples/proprietary_rf/gzll/gzll_ack_payload/host/`:
   - replace `main.c` with [`main.c`](main.c)
   - copy [`sdk_config.h`](sdk_config.h), [`Makefile`](Makefile) and
     [`gzll_ack_payload_host_gcc_nrf52.ld`](gzll_ack_payload_host_gcc_nrf52.ld) into
     `pca10056/blank/armgcc/` (the Makefile already lists the extra USB sources + includes).
3. Apply the one small SDK patch in [`patches/`](patches/).
4. `cd pca10056/blank/armgcc && make -j4` → `_build/nrf52840_xxaa.hex`.

### Linker targets
- **Behind the USB bootloader** (what Release builds use): FLASH `ORIGIN=0x1000 LENGTH=0xDF000`,
  RAM `ORIGIN=0x20000008 LENGTH=0x3FFD8`. Package for USB flashing:
  ```sh
  nrfutil nrf5sdk-tools pkg generate --hw-version 52 --sd-req 0x00 \
    --application _build/nrf52840_xxaa.hex --application-version 1 receiver.zip
  ```
- **Standalone** (direct SWD, no bootloader): FLASH `ORIGIN=0x0 LENGTH=0x100000`.

## Hardware note
This targets the **PCA10059** specifically — the status LED on P0.06 and the regulator
setting are board details. A different nRF52840 dongle may need small tweaks.

## How it works
The wireless link: [`../docs/protocol.md`](../docs/protocol.md).
