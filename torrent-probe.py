"""Desktop proof of concept for an explicitly approved single-file torrent."""

import argparse
from pathlib import Path
import re
import time

import libtorrent as lt


def verify_hash(hashes, expected_hash):
    expected_hash = expected_hash.lower()
    if not re.fullmatch(r"(?:[0-9a-f]{40}|[0-9a-f]{64})", expected_hash):
        raise ValueError("Expected a pinned hexadecimal info hash.")
    actual = str(hashes.v1) if len(expected_hash) == 40 else str(hashes.v2)
    present = hashes.has_v1() if len(expected_hash) == 40 else hashes.has_v2()
    if not present or actual != expected_hash:
        raise ValueError("The torrent differs from the approved metadata.")


def inspect_info(info, expected_hash):
    verify_hash(info.info_hashes(), expected_hash)
    files = info.files()
    if files.num_files() != 1:
        raise ValueError("The prototype accepts one file per torrent.")
    filename = files.file_path(0)
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._ -]{0,159}", filename) or filename.endswith((".", " ")):
        raise ValueError("Unsupported destination filename.")
    if re.match(r"(?i)^(?:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)", filename):
        raise ValueError("Reserved destination filename.")
    if files.file_flags(0) & lt.file_storage.flag_symlink:
        raise ValueError("Symlink entries are unsupported.")
    if files.file_size(0) <= 0:
        raise ValueError("Empty artifacts are unsupported.")
    return info


def inspect_torrent(metadata, expected_hash):
    return inspect_info(lt.torrent_info(str(metadata)), expected_hash)


def add_approved(session, metadata, expected_hash, destination):
    if str(metadata).startswith("magnet:"):
        params = lt.parse_magnet_uri(str(metadata))
        verify_hash(params.info_hashes, expected_hash)
        params.flags |= lt.torrent_flags.upload_mode
        params.flags &= ~(lt.torrent_flags.auto_managed | lt.torrent_flags.paused)
    else:
        params = lt.add_torrent_params()
        params.ti = inspect_torrent(metadata, expected_hash)
    destination.mkdir(parents=False, exist_ok=False)
    params.save_path = str(destination.resolve())
    return session.add_torrent(params)


def authorize_magnet(handle, expected_hash, timeout=90):
    deadline = time.monotonic() + timeout
    while not handle.status().has_metadata:
        if time.monotonic() >= deadline:
            raise TimeoutError("No peers provided the magnet metadata.")
        time.sleep(0.1)
    inspect_info(handle.torrent_file(), expected_hash)
    handle.unset_flags(lt.torrent_flags.upload_mode)


def new_session(local_test=False):
    return lt.session({
        "listen_interfaces": "127.0.0.1:0" if local_test else "0.0.0.0:0",
        "enable_dht": not local_test,
        "enable_lsd": False,
        "enable_upnp": False,
        "enable_natpmp": False,
    })


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", help="Local .torrent file or magnet link")
    parser.add_argument("approved_hash")
    parser.add_argument("destination", type=Path, help="New directory for the transfer")
    args = parser.parse_args()
    session = new_session()
    handle = add_approved(session, args.source, args.approved_hash, args.destination)
    try:
        if args.source.startswith("magnet:"):
            print("Waiting for torrent metadata.", flush=True)
            authorize_magnet(handle, args.approved_hash)
        while True:
            state = handle.status()
            if state.errc.value():
                raise RuntimeError(state.errc.message())
            print(f"{state.progress * 100:5.1f}%", flush=True)
            if state.is_seeding:
                break
            time.sleep(1)
    finally:
        session.remove_torrent(handle)


if __name__ == "__main__":
    main()
