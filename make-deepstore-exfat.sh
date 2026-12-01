#!/usr/bin/env bash
# Build a standalone USB image from an extracted DeepStore PS5 build.
set -euo pipefail

app=${1:?Usage: sudo bash make-deepstore-exfat.sh PPSA99997 DeepStore.exfat}
output=${2:?Specify an output .exfat path}
[[ $output == *.exfat && ! -e $output && ! -L $output ]]
[[ -f "$app/eboot.bin" && -f "$app/sce_sys/param.json" ]]
[[ $(id -u) == 0 ]] || { echo "Run on Linux with sudo to mount the image." >&2; exit 1; }
for tool in mkfs.exfat fsck.exfat mount umount; do command -v "$tool" >/dev/null; done
[[ -z $(find "$app" ! -type d ! -type f -print -quit) ]] || {
    echo "The application directory must contain regular files and directories only." >&2
    exit 1
}

cluster=65536
size=$(find "$app" -printf '%y %s\n' | awk -v c="$cluster" '
    $1 == "f" { units += int(($2+c-1)/c) + 1 }
    $1 == "d" { units++ }
    END { printf "%.0f\n", (int((units*c)/1048576)+33)*1048576 }
')
output=$(realpath -m -- "$output")
scratch=$(mktemp -d -- "$(dirname -- "$output")/.deepstore-image.XXXXXXXX")
image="$scratch/image.exfat"
mountpoint="$scratch/volume"
mkdir -- "$mountpoint"
mounted=0
cleanup() {
    if [[ $mounted == 1 ]]; then umount -- "$mountpoint" || return; fi
    rm -f -- "$image"
    rmdir -- "$mountpoint" "$scratch"
}
trap cleanup EXIT
truncate -s "$size" -- "$image"
mkfs.exfat -L DEEPSTORE -c "$cluster" "$image"
read -r sector_shift cluster_shift < <(od -An -tu1 -j108 -N2 "$image")
[[ $((1 << (sector_shift + cluster_shift))) == "$cluster" ]]
mount -o loop -t exfat -- "$image" "$mountpoint"
mounted=1
cp -R -- "$app/." "$mountpoint/"
diff -qr -- "$app" "$mountpoint"
sync -f "$mountpoint"
umount -- "$mountpoint"
mounted=0
fsck.exfat -n "$image"
ln -T -- "$image" "$output"
printf 'Created %s\n' "$output"
