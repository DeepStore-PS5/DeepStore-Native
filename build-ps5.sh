#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 3 || ! $1 =~ ^PPSA[0-9]{5}$ ]]; then
  printf 'Uso: bash build-ps5.sh PPSAxxxxx [pairing|https CAMINHO_DO_SDK_HTTPS]\n' >&2
  exit 2
fi
mode=${2:-offline}
definitions=DEEPSTORE_PS5
build_options=()
static_archives=()
case "$mode" in
  offline) [[ $# -eq 1 ]] || exit 2 ;;
  pairing|https)
    if [[ $# -ne 3 || ! -f $3/include/curl/curl.h || ! -s $3/lib/libcurl.a ]]; then
      printf 'Fornece um SDK HTTPS para PS5 com include/curl/curl.h e lib/libcurl.a.\n' >&2
      exit 2
    fi
    transport=$(cd -- "$3" && pwd)
    definitions+=" DEEPSTORE_PS5_HTTPS_AUTH"
    if [[ $mode == https ]]; then definitions+=" DEEPSTORE_DIRECT_DOWNLOAD"; fi
    build_options+=(APP_INCLUDE_PATHS=network/include)
    static_archives+=(network/libcurl.a)
    ;;
  *) printf 'Modo de compilação desconhecido: %s\n' "$mode" >&2; exit 2 ;;
esac
if [[ -n ${DEEPSTORE_PS5_TORRENT_ARCHIVE:-} ]]; then
  if [[ ! -s $DEEPSTORE_PS5_TORRENT_ARCHIVE ]]; then
    printf 'Arquivo BitTorrent PS5 indisponível.\n' >&2
    exit 2
  fi
  torrent_archive=$(realpath -- "$DEEPSTORE_PS5_TORRENT_ARCHIVE")
  definitions+=" DEEPSTORE_BITTORRENT"
  static_archives+=(network/deepstore-torrent.a)
fi
if [[ $(uname -s) != Linux ]]; then
  printf 'Este script precisa de Linux ou de uma distribuição WSL.\n' >&2
  exit 2
fi

title_id=$1
source_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
revision=470695e0c557f99ff2df0e36e4df713c5e636526
checkout=$(mktemp -d)
trap 'rm -rf -- "$checkout"' EXIT

git -C "$checkout" init -q
git -C "$checkout" remote add origin https://github.com/drakmor/ps5-native-app-boilerplate.git
git -C "$checkout" fetch -q --depth=1 origin "$revision"
git -C "$checkout" checkout -q --detach FETCH_HEAD
test "$(git -C "$checkout" rev-parse HEAD)" = "$revision"

python3 - "$checkout/tools/build.sh" <<'PYTHON'
from pathlib import Path
import sys

path = Path(sys.argv[1])
script = path.read_text()
original = '"$sdk_root/bin/prospero-lld" -T'
if script.count(original) != 1:
    raise SystemExit("Não encontrei o comando do linker no SDK fixado.")
path.write_text(script.replace(original, '"$sdk_root/bin/prospero-lld" -L "$sdk_root/target/lib" -T'))
PYTHON

mv "$checkout/src" "$checkout/original-src"
mkdir -p "$checkout/src" "$checkout/assets"
cp "$source_dir/main.c" "$source_dir/font-widths.inc" "$source_dir/font-extra.inc" "$source_dir/native-locales.inc" "$source_dir/catalog.inc" "$source_dir/catalog-extra.inc" "$source_dir/catalog-ps5.inc" "$source_dir/catalog-ps5-art.inc" "$source_dir/catalog-ps5-banners.inc" "$source_dir/catalog-ps5-genres.inc" "$source_dir/catalog-ps5-downloads.inc" "$source_dir/cover-layout.inc" "$source_dir/torrent-catalog.inc" "$checkout/src/"
cp "$source_dir/native-auth.c" "$source_dir/native-auth.h" "$checkout/src/"
cp "$source_dir/native-download.c" "$source_dir/native-download.h" "$checkout/src/"
cp "$source_dir/ps5-locale.c" "$checkout/src/"
cp "$source_dir/font.bmp" "$source_dir/hero.bmp" "$source_dir/covers.bmp" "$source_dir"/ps5-cover-*.bmp "$checkout/assets/"
cp "$source_dir"/ps5-banner-*.bmp "$checkout/assets/"
cp "$source_dir/startup.wav" "$source_dir/ambience.wav" "$checkout/assets/"
cp "$source_dir/brand.bmp" "$source_dir/mark.bmp" "$checkout/assets/"
cp "$source_dir/ca-bundle.pem" "$checkout/assets/"
if [[ -n ${torrent_archive:-} ]]; then
  mkdir -p "$checkout/network"
  cp "$source_dir/native-torrent.h" "$checkout/src/"
  cp "$torrent_archive" "$checkout/network/deepstore-torrent.a"
  if [[ -d "$source_dir/torrents" ]]; then cp -R "$source_dir/torrents" "$checkout/assets/"; fi
fi
if [[ $mode != offline ]]; then
  mkdir -p "$checkout/network"
  cp "$source_dir/ps5-utc.c" "$checkout/src/"
  cp -R "$transport/include" "$checkout/network/"
  cp "$transport/lib/libcurl.a" "$checkout/network/"
fi

make -C "$checkout" doctor
make -C "$checkout" init TITLE_ID="$title_id" APP_NAME=DeepStore CONTENT_SUFFIX=DEEPSTORENATIVE0
make -C "$checkout" app PACBREW_PACKAGES=sdl2 APP_DEFINITIONS="$definitions" \
  APP_STATIC_ARCHIVES="${static_archives[*]}" "${build_options[@]}"
test -s "$checkout/dist/$title_id/eboot.bin"
test -s "$checkout/dist/$title_id/sce_sys/param.json"
suffix=""
if [[ $mode != offline ]]; then suffix="-$mode"; fi
if [[ -n ${torrent_archive:-} ]]; then suffix="$suffix-torrent"; fi
archive="$source_dir/DeepStore-$title_id$suffix.zip"
if [[ -e $archive ]]; then
  printf 'O ficheiro já existe: %s\n' "$archive" >&2
  exit 2
fi
cd "$checkout/dist"
python3 -m zipfile -c "$archive" "$title_id"
python3 -m zipfile -t "$archive"
printf 'Pacote criado: %s\n' "$archive"
