# synaptics-tcm-i2c-lavender

Out-of-tree Linux kernel driver for **Synaptics TCM (TouchComm) I2C** touchscreens.

Originally built and tested on the **Xiaomi Redmi Note 7 (`xiaomi-lavender`)** BOE TD4320 panel variant running **Nura (postmarketOS)**, where the Device Tree node (`synaptics,tcm-i2c`) was already present in mainline, but no driver was available to bind to it. Because screen dimensions, I2C address, and interrupts are read from the Device Tree, it can also be used on other mainline Linux devices with Synaptics TCM I2C touch controllers.

## Features

* **Compatible:** `synaptics,tcm-i2c`
* **Multi-touch:** Up to 10 fingers (`INPUT_MT_DIRECT`)
* **Plug-and-play on `xiaomi-lavender`:** Uses the existing mainline Device Tree node (`0-0020`) — no DTB modifications or `boot.img` reflashing required
* **TDDI-safe:** Leaves the shared panel reset GPIO untouched so it does not disrupt the display (`panel-boe-td4320`)

## Quick Install (Prebuilt for `7.2.15-sdm660`)

If your `uname -r` is `7.2.15-sdm660` (Nura / postmarketOS), download the prebuilt `synaptics_tcm_i2c.ko` from [Releases](../../releases) directly on the phone and install it:

```sh
wget https://github.com
sudo mkdir -p /lib/modules/\$(uname -r)/extra
sudo mv synaptics_tcm_i2c.ko /lib/modules/\$(uname -r)/extra/
sudo depmod -a
echo synaptics_tcm_i2c | sudo tee /etc/modules-load.d/synaptics_tcm_i2c.conf
sudo reboot
```

## Building from Source

### On the device (Nura / postmarketOS)
Install your kernel headers and build tools, then run `make`:
```sh
sudo apk add linux-postmarketos-qcom-sdm660-dev build-base clang lld
make
sudo make install
echo synaptics_tcm_i2c | sudo tee /etc/modules-load.d/synaptics_tcm_i2c.conf
```

### Cross-compiling from a PC
Point `KDIR` to your prepared kernel build directory (include `LLVM=1` if your kernel was compiled with Clang):
```sh
make KDIR=/path/to/kernel-build ARCH=arm64 LLVM=1 LOCALVERSION=""
```

## Tested Devices

* **Xiaomi Redmi Note 7 (`xiaomi-lavender`)** — BOE TD4320 (`0-0020`), Nura / postmarketOS (`7.2.15-sdm660`)

## License

GPL-2.0
