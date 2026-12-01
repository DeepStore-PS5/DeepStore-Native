# Build and test DeepStore Native on PS5

This guide assumes your console already has a working homebrew environment. Start with the offline demo build.

## Build on Linux

Install Git, Make, Python 3 and the toolchain prerequisites documented by the pinned PS5 native app boilerplate. Clone this repository, then replace PPSAxxxxx with an unused development title ID.

```sh
bash build-ps5.sh PPSAxxxxx
```

The script writes a ZIP next to itself and checks that it contains eboot.bin and sce_sys/param.json. For optional networking dependencies, see the [technical guide](README-TECH.md).

## Copy and launch

1. Extract the ZIP and keep the entire PPSA folder.
2. Copy the folder into the application directory configured in your existing homebrew manager. If it uses /data/homebrew, the resulting path is /data/homebrew/PPSAxxxxx.
3. Refresh the application list or register the folder in that manager, then launch DeepStore Native.

## Verify the demo

- Choose a language and restart to check that the choice persists.
- Browse with the directional pad, open a listing with Cross and search with Square.
- Open Options with L3 and check the internal resolution and the storage picker.
- Try a USB device if available and report the model, firmware, app commit and observed results in GitHub Issues.

The Windows preview has passed its navigation smoke test. PS5 launch, 4K performance and end-to-end transfers still need confirmation on hardware.
