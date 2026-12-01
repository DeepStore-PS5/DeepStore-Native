import argparse
import concurrent.futures
import datetime
import ipaddress
import json
import math
import os
from pathlib import Path
import socket
import urllib.request
from urllib.parse import urlsplit

import libtorrent as lt

CATALOGUE = "https://deepstore-ps5.pages.dev/love-games-ps5.json"
BOOTSTRAP = ("router.bittorrent.com", "router.utorrent.com", "dht.transmissionbt.com")
NODE_ID = os.urandom(20)


def probe(endpoint, target):
    transaction = os.urandom(4)
    request = {b"t": transaction, b"y": b"q", b"q": b"get_peers",
               b"a": {b"id": NODE_ID, b"info_hash": target, b"scrape": 1}}
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.settimeout(1.4)
            sock.connect(endpoint)
            sock.send(lt.bencode(request))
            reply = lt.bdecode(sock.recv(4096))
        if reply.get(b"t") == transaction and reply.get(b"y") == b"r":
            return reply.get(b"r", {})
    except (OSError, RuntimeError, TypeError, AttributeError):
        pass
    return {}


def estimate(target, bootstrap, executor):
    queue = {endpoint: 0 for endpoint in bootstrap}
    queried = set()
    bloom = bytearray(256)
    samples = 0
    for _ in range(7):
        batch = sorted(queue, key=queue.get)[:8]
        if not batch:
            break
        for address in batch:
            queried.add(address)
            del queue[address]
        for reply in executor.map(lambda address: probe(address, target), batch):
            bits = reply.get(b"BFsd")
            if isinstance(bits, bytes) and len(bits) == 256:
                samples += 1
                for index, value in enumerate(bits):
                    bloom[index] |= value
            nodes = reply.get(b"nodes")
            if not isinstance(nodes, bytes):
                continue
            for index in range(0, len(nodes) - 25, 26):
                entry = nodes[index:index + 26]
                ip = ipaddress.IPv4Address(entry[20:24])
                port = int.from_bytes(entry[24:], "big")
                endpoint = (str(ip), port)
                if ip.is_global and port and endpoint not in queried:
                    queue[endpoint] = int.from_bytes(entry[:20], "big") ^ int.from_bytes(target, "big")
    count = sum(value.bit_count() for value in bloom)
    # Empty filters cannot distinguish no seeding from nodes without swarm data.
    if samples < 2 or not 0 < count < 2048:
        return None, samples
    return round(math.log1p(-count / 2048) / (2 * math.log1p(-1 / 2048))), samples


class MetadataRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        u = urlsplit(newurl)
        if u.scheme != "https" or u.netloc != "love-games1.net" or not u.path.startswith("/_ld/"):
            raise ValueError("Unexpected metadata redirect")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def info_hash(game_id):
    url = f"https://love-games1.net/load/0-0-0-{game_id}-20"
    with urllib.request.build_opener(MetadataRedirect()).open(url, timeout=7) as reply:
        data = reply.read(1024 * 1024 + 1)
    if len(data) > 1024 * 1024:
        raise ValueError("Metadata too large")
    hashes = lt.torrent_info(lt.bdecode(data)).info_hashes()
    if not hashes.has_v1():
        raise ValueError("Expected a v1 torrent")
    return bytes.fromhex(str(hashes.v1))


def main():
    parser = argparse.ArgumentParser()
    scope = parser.add_mutually_exclusive_group(required=True)
    scope.add_argument("--ids", nargs="+", type=int)
    scope.add_argument("--all", action="store_true")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    index_file = Path(__file__).with_name("ps5-seed-hashes.json")
    hashes = {}
    if index_file.exists():
        for key, value in json.loads(index_file.read_text(encoding="utf-8")).items():
            if key.isdigit() and isinstance(value, str) and len(value) == 40:
                try:
                    hashes[int(key)] = bytes.fromhex(value)
                except ValueError:
                    continue
        known = set(hashes)
    else:
        with urllib.request.urlopen(CATALOGUE, timeout=15) as result:
            catalogue = json.load(result)
        known = {int(row["id"]) for row in catalogue["items"] if row.get("torrent")}
    ids = sorted(known) if args.all else list(dict.fromkeys(args.ids))
    if any(game_id not in known for game_id in ids):
        parser.error("Provide IDs from the existing PS5 catalogue")
    endpoints = []
    for host in BOOTSTRAP:
        try:
            endpoints.extend((ip, 6881) for ip in socket.gethostbyname_ex(host)[2]
                             if ipaddress.IPv4Address(ip).is_global)
        except OSError:
            continue
    snapshot = {}
    if args.output.exists():
        previous = json.loads(args.output.read_text(encoding="utf-8"))
        snapshot.update({key: value for key, value in previous.items() if key.isdigit() and int(key) in known})

    def measure(game_id):
        try:
            with concurrent.futures.ThreadPoolExecutor(max_workers=8) as probes:
                seeds, samples = estimate(hashes.get(game_id) or info_hash(game_id), endpoints, probes)
            print(game_id, "estimate:", seeds, "sampling nodes:", samples, flush=True)
            if seeds is not None:
                return game_id, {"seeds": seeds, "checkedAt": datetime.datetime.now(datetime.UTC).isoformat()}
        except (OSError, RuntimeError, ValueError) as error:
            print(game_id, type(error).__name__, flush=True)
        return game_id, None

    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as executor:
        for game_id, reading in executor.map(measure, ids):
            if reading is not None:
                snapshot[str(game_id)] = reading
    now = datetime.datetime.now(datetime.UTC)
    snapshot = {key: value for key, value in snapshot.items()
                if now - datetime.datetime.fromisoformat(value["checkedAt"]) < datetime.timedelta(hours=6)}
    partial = args.output.with_suffix(".tmp")
    partial.write_text(json.dumps(snapshot, separators=(",", ":")) + "\n", encoding="utf-8")
    partial.replace(args.output)


if __name__ == "__main__":
    main()


