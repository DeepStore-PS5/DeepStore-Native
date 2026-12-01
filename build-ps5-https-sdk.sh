#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 4 ]]; then
  printf 'Uso: bash build-ps5-https-sdk.sh CURL_SOURCE PS5_SDK MBEDTLS_PS5 OUTPUT\n' >&2
  exit 2
fi

curl_source=$(realpath -- "$1")
sdk=$(realpath -- "$2")
tls=$(realpath -- "$3")
output=$(realpath -m -- "$4")
if [[ -e "$output" || ! -d $(dirname -- "$output") ]]; then
  printf 'Fornece uma pasta de saída nova dentro de uma pasta existente.\n' >&2
  exit 2
fi
[[ -x "$curl_source/configure" && -x "$sdk/bin/prospero-clang" && -f "$tls/include/mbedtls/ssl.h" ]] || {
  printf 'Faltam as fontes de curl, o SDK PS5 ou os cabeçalhos mbedTLS.\n' >&2
  exit 2
}
for archive in libmbedtls.a libmbedx509.a libmbedcrypto.a; do
  test -s "$tls/lib/$archive"
done
ar=$(command -v llvm-ar-18 || command -v llvm-ar)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
mkdir "$scratch/build"
cd "$scratch/build"

# This target uses only HTTP(S). Let curl use its portable fallbacks when
# optional libc functions are unavailable in the app runtime.
env CC="$sdk/bin/prospero-clang" AR="$ar" \
  ac_cv_func_pipe2=no ac_cv_func_if_nametoindex=no ac_cv_func_getpwuid_r=no \
  "$curl_source/configure" --host=x86_64-unknown-freebsd --prefix="$scratch/install" \
  --enable-static --disable-shared --with-mbedtls="$tls" --without-openssl \
  --enable-http --disable-ftp --disable-file --disable-ldap --disable-ldaps \
  --disable-rtsp --disable-dict --disable-telnet --disable-tftp --disable-pop3 \
  --disable-imap --disable-smtp --disable-gopher --disable-smb --disable-mqtt \
  --disable-netrc --disable-manual --disable-docs --without-libpsl --without-zlib \
  --without-brotli --without-zstd --without-libssh2 --without-nghttp2
make -C lib
make -C lib install
make -C include install
test -s "$scratch/install/lib/libcurl.a"
test -f "$scratch/install/include/curl/curl.h"

mkdir "$scratch/archives"
cd "$scratch/archives"
cp "$scratch/install/lib/libcurl.a" curl.a
cp "$tls/lib/libmbedtls.a" tls.a
cp "$tls/lib/libmbedx509.a" x509.a
cp "$tls/lib/libmbedcrypto.a" crypto.a
"$ar" -M <<'MRI'
CREATE combined.a
ADDLIB crypto.a
ADDLIB x509.a
ADDLIB tls.a
ADDLIB curl.a
SAVE
END
MRI
test -s combined.a
mkdir "$output"
mkdir "$output/lib"
cp -R "$scratch/install/include" "$output/"
cp combined.a "$output/lib/libcurl.a"
printf 'SDK HTTPS experimental criado em %s\n' "$output"
