"""Rebuild the native torrent filter from locally reviewed publisher metadata."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import runpy
from shutil import copyfile
from urllib.error import URLError
from urllib.parse import quote_from_bytes, urlsplit, urlunsplit
from urllib.request import HTTPRedirectHandler, build_opener

import libtorrent as lt


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def scrape_seeds(announce, info, info_hash):
    if not announce or len(info_hash) != 40:
        return -1
    address = urlsplit(announce)
    if (address.scheme != "https" or not address.hostname or address.username
            or address.password or address.fragment or not address.path.endswith("/announce")):
        raise ValueError("A consulta requer um tracker HTTPS, com caminho /announce.")
    if not any(item.url == announce for item in info.trackers()):
        raise ValueError("O tracker escolhido não consta dos metadados revistos.")
    raw_hash = bytes.fromhex(info_hash)
    query = (address.query + "&" if address.query else "") + "info_hash=" + quote_from_bytes(raw_hash, safe="")
    url = urlunsplit(address._replace(path=address.path[:-8] + "scrape", query=query))
    try:
        with build_opener(NoRedirect()).open(url, timeout=8) as response:
            data = response.read(65537)
        if len(data) > 65536:
            return -1
        decoded = lt.bdecode(data)
        count = decoded[b"files"][raw_hash][b"complete"]
        return count if type(count) is int and 0 <= count <= 2_147_483_647 else -1
    except (OSError, URLError, RuntimeError, TypeError, KeyError, ValueError):
        return -1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("projects", type=Path, help="DeepStore catalogo.json")
    parser.add_argument("reviewed", type=Path, help="Array of reviewed project, metadata and infoHash records")
    parser.add_argument("output", type=Path, help="Path to torrent-catalog.inc")
    args = parser.parse_args()
    inspect = runpy.run_path(str(Path(__file__).with_name("torrent-probe.py")))["inspect_torrent"]
    projects = {entry["id"]: entry for entry in json.loads(args.projects.read_text(encoding="utf-8"))["entries"]}
    reviewed = json.loads(args.reviewed.read_text(encoding="utf-8"))
    sources = {}
    for record in reviewed:
        entry = projects[record["project"]]
        source = entry["source"]
        if not re.fullmatch(r"https://github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", source):
            raise ValueError(f"Invalid publisher repository for {entry['id']}")
        if record["publisher"] != source:
            raise ValueError(f"Publisher mismatch for {entry['id']}")
        metadata = args.reviewed.parent / record["metadata"]
        info_hash = record["infoHash"].lower()
        if not re.fullmatch(r"[a-f0-9]{40}",info_hash):
            raise ValueError(f"O motor nativo requer um info hash v1 para {entry['id']}.")
        info = inspect(metadata, info_hash)
        count = scrape_seeds(record.get("tracker"), info, info_hash)
        stamp = datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC") if count >= 0 else ""
        key = source.removeprefix("https://")
        if key in sources:
            raise ValueError(f"Duplicate reviewed project: {entry['id']}")
        sources[key] = (count, stamp, info_hash, metadata)
    if sources:
        assets = args.output.parent / "torrents"
        assets.mkdir(exist_ok=True)
    lines = []
    for source, (count, stamp, info_hash, metadata) in sorted(sources.items()):
        filename = f"{info_hash}.torrent"
        copyfile(metadata, assets / filename)
        lines.append(f"    {{{json.dumps(source)},{count},{json.dumps(stamp)},{json.dumps(filename)},{json.dumps(info_hash)}}},")
    args.output.write_text("\n".join([*lines, '    {NULL,-1,"","",""},', ""]), encoding="utf-8")
    print(f"{len(sources)} project(s) indexed")


if __name__ == "__main__":
    main()
