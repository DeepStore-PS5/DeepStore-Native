# Install DeepStore Native on PS5

Start with the offline development build. Both methods require a working PS5 homebrew environment. The image method also requires an active, compatible ShadowMount+ setup.

## Build the offline app on Ubuntu

Install Git, Make, Python 3 and the prerequisites for the PS5 toolchain referenced by the build script. From the repository root, run:

```bash
bash build-ps5.sh PPSA99997
python3 -m zipfile -e DeepStore-PPSA99997.zip build-usb
```

If PPSA99997 is in use, substitute an unused development title ID in the commands and paths.

## Option A — Install an exFAT image from USB

1. Install the exFAT utilities and package the extracted app:

   ```bash
   sudo apt install exfatprogs
   sudo bash make-deepstore-exfat.sh build-usb/PPSA99997 DeepStore.exfat
   ```

2. Use an exFAT USB drive. If formatting is necessary, back up its files and confirm you selected the correct drive. Formatting erases its contents.
3. Create a folder named `homebrew` at the root of the drive and copy the image to `homebrew/DeepStore.exfat`. Eject the drive once copying finishes.
4. Insert the drive while ShadowMount+ is active. Check for its installation notification and look for DeepStore on the home screen.

This follows the [Padrino Store image layout](https://github.com/B4ckd0orl/Padrino-Store#instalación). The packager puts the app files at the root of the volume and checks its filesystem. Installation of this DeepStore image still needs validation on a physical PS5.

## Option B — Copy the application folder from USB

1. Copy the complete extracted `PPSA99997` folder to `homebrew/PPSA99997` on the USB drive.
2. On the console, use your existing homebrew file manager to copy that entire folder to the configured app directory. If your manager uses `/data/homebrew`, the result is `/data/homebrew/PPSA99997/eboot.bin`.
3. Refresh the app list or register the folder in the launcher, then launch DeepStore Native.

## First launch

- Choose a language and browse with the directional pad.
- Press Cross to open project details and Square to search.
- Press L3 to open options and check the storage picker.

If the image is not detected, check the exact `homebrew/DeepStore.exfat` path and confirm ShadowMount+ is active. Include your firmware, app commit and observed results in [GitHub Issues](https://github.com/DeepStore-PS5/DeepStore-Native/issues). Keep credentials and pairing codes out of reports.
