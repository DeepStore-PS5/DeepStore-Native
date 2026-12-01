# Technical guide

## Desktop build

Install CMake and an SDL2 development package providing SDL2::SDL2. Configure and build with:

```sh
cmake -S . -B build
cmake --build build --config Release
```

Use --smoke-test for a hidden navigation test and --4k for a 3840 × 2160 window. The interface renders internally at 3840 × 2160. SDL scales it to fit the window or display.

## Optional modules

- DEEPSTORE_DIRECT_DOWNLOAD enables HTTPS downloads through libcurl.
- DEEPSTORE_BITTORRENT enables libtorrent-rasterbar 2.0.11 or compatible.
- DEEPSTORE_RAR enables libarchive-backed RAR extraction in a BitTorrent build.

On Linux, build-ps5.sh also accepts pairing and https modes with a PS5-compatible curl SDK. A console BitTorrent build requires a compatible static archive containing the native adapter and its dependencies, supplied through DEEPSTORE_PS5_TORRENT_ARCHIVE. Production account integration is disabled in the public demo.

## Transfer workflow

The engine verifies completed downloads and recognizes .ffpkg, .exfat, .ffpfs and .ffpfsc. With RAR support enabled, eligible files in a single-volume unencrypted archive are extracted to the games folder. The original RAR is removed after successful extraction. The output is prepared for the existing homebrew environment. Console installation and launch still require hardware testing.
