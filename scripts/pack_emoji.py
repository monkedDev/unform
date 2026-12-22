"""Rebuild the offline Unicode and CLDR search index. Apple artwork is supplied locally."""

import argparse
import concurrent.futures
import json
from pathlib import Path
import re
import urllib.request
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
CLDR = "https://raw.githubusercontent.com/unicode-org/cldr/release-48"
UPSTREAM = {
    "emoji-test.txt": "https://www.unicode.org/Public/17.0.0/emoji/emoji-test.txt",
    "unicode-license.txt": f"{CLDR}/LICENSE",
}
for lang in ("en", "ru"):
    for kind in ("annotations", "annotationsDerived"):
        UPSTREAM[f"{kind}-{lang}.xml"] = f"{CLDR}/common/{kind}/{lang}.xml"


def fetch(cache, name, url):
    target = cache / name
    if not target.is_file():
        request = urllib.request.Request(url, headers={"User-Agent": "unform-emoji-pack-builder"})
        with urllib.request.urlopen(request, timeout=120) as response:
            data = response.read()
        temporary = target.with_suffix(target.suffix + ".tmp")
        temporary.write_bytes(data)
        temporary.replace(target)
    return target


def lookup_id(value):
    return "-".join(f"{int(cp, 16):x}" for cp in value.lower().split("-") if cp not in ("fe0e", "fe0f"))


def from_text(value):
    return lookup_id("-".join(f"{ord(cp):x}" for cp in value))


def annotations(cache, language):
    names = {}
    words = {}
    for kind in ("annotations", "annotationsDerived"):
        for node in ET.parse(cache / f"{kind}-{language}.xml").iter("annotation"):
            key = from_text(node.attrib["cp"])
            value = (node.text or "").strip()
            if not value or value == "↑↑↑":
                continue
            if node.attrib.get("type") == "tts":
                names[key] = value
            else:
                words[key] = value
    return names, words


def catalog(cache):
    en, en_words = annotations(cache, "en")
    ru, ru_words = annotations(cache, "ru")
    result = []
    category = ""
    for line in (cache / "emoji-test.txt").read_text(encoding="utf-8").splitlines():
        if line.startswith("# group: "):
            category = line.removeprefix("# group: ")
        match = re.match(r"^([0-9A-F ]+);\s*fully-qualified\s*# \S+ E[\d.]+ (.+)$", line)
        if not match:
            continue
        seq = "-".join(f"{int(cp, 16):x}" for cp in match[1].split())
        key = lookup_id(seq)
        result.append([seq, category, en.get(key, match[2]), ru.get(key, ""),
                       en_words.get(key, ""), ru_words.get(key, "")])
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=ROOT / "qa" / "emoji-upstream")
    parser.add_argument("--output", type=Path, default=ROOT / "assets" / "emoji")
    args = parser.parse_args()
    args.cache.mkdir(parents=True, exist_ok=True)
    args.output.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        downloads = [pool.submit(fetch, args.cache, name, url) for name, url in UPSTREAM.items()]
        for task in downloads:
            task.result()
    rows = catalog(args.cache)
    (args.output / "catalog.json").write_text(json.dumps(rows, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    (args.output / "unicode-license.txt").write_bytes((args.cache / "unicode-license.txt").read_bytes())


if __name__ == "__main__":
    main()
