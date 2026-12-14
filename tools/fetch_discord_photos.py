#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
"""Builds data/discord_photos.json: one free photo per aircraft type for the Discord status.

Each aircraft type names its Wikipedia article. The article's lead picture is looked up on Wikimedia Commons, and kept only when
Commons hosts it under a free licence; its photographer and licence are stored with it (the status shows them). The companion
never downloads anything: it hands the link to Discord, which shows the picture.

Run by hand when the list changes:  python3 -I tools/fetch_discord_photos.py
"""
import html
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request

UA = "msfs-linux-companion-photo-list/1.0 (developer script, run by hand)"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "discord_photos.json")

# (keys, name, article). The keys are matched against the aircraft's id and title, both reduced to lowercase letters and digits.
# The first entry with a key found wins: specific entries come before general ones.
TYPES = [
    (["a32nx", "a320neo", "a20n"], "A320neo", "Airbus A320neo family"),
    (["a321"], "A321", "Airbus A321"),
    (["a319"], "A319", "Airbus A319"),
    (["a320"], "A320", "Airbus A320 family"),
    (["a310"], "A310", "Airbus A310"),
    (["a330"], "A330", "Airbus A330"),
    (["a350"], "A350", "Airbus A350"),
    (["a380"], "A380", "Airbus A380"),
    (["belugaxl"], "BelugaXL", "Airbus Beluga XL"),
    (["a400m"], "A400M", "Airbus A400M Atlas"),
    (["b7478", "7478i", "b747"], "747-8", "Boeing 747-8"),
    (["b787", "7871", "78710"], "787", "Boeing 787 Dreamliner"),
    (["b737", "7378", "737max"], "737", "Boeing 737 Next Generation"),
    (["b777", "777300"], "777", "Boeing 777"),
    (["md11"], "MD-11", "McDonnell Douglas MD-11"),
    (["cj4"], "Citation CJ4", "Cessna CitationJet/M2"),
    (["longitude"], "Citation Longitude", "Cessna Citation Longitude"),
    (["sf50", "visionjet"], "Vision Jet", "Cirrus Vision SF50"),
    (["c172", "cessna172"], "Cessna 172", "Cessna 172"),
    (["c152", "cessna152"], "Cessna 152", "Cessna 152"),
    (["c208", "caravan"], "Caravan", "Cessna 208 Caravan"),
    (["c185", "skywagon"], "Skywagon", "Cessna 185 Skywagon"),
    (["c400", "corvalis"], "Corvalis TT", "Cessna 400"),
    (["c310", "cessna310"], "Cessna 310", "Cessna 310"),
    (["tbm"], "TBM", "Socata TBM"),
    (["kingair"], "King Air", "Beechcraft King Air"),
    (["baron"], "Baron", "Beechcraft Baron"),
    (["bonanza"], "Bonanza", "Beechcraft Bonanza"),
    (["pc12"], "PC-12", "Pilatus PC-12"),
    (["pc6", "pilatusporter"], "PC-6 Porter", "Pilatus PC-6 Porter"),
    (["da62"], "DA62", "Diamond DA62"),
    (["da40"], "DA40", "Diamond DA40 Diamond Star"),
    (["da20", "dv20"], "DA20", "Diamond DA20"),
    (["dhc6", "twinotter"], "Twin Otter", "de Havilland Canada DHC-6 Twin Otter"),
    (["dhc2", "beaver"], "Beaver", "de Havilland Canada DHC-2 Beaver"),
    (["atr72", "atr42"], "ATR", "ATR 72"),
    (["crj"], "CRJ", "Bombardier CRJ700 series"),
    (["dc6"], "DC-6", "Douglas DC-6"),
    (["dc3", "douglasdc3"], "DC-3", "Douglas DC-3"),
    (["fa18", "superhornet"], "Super Hornet", "Boeing F/A-18E/F Super Hornet"),
    (["savagecub", "cub"], "Cub", "Piper J-3 Cub"),
    (["pitts"], "Pitts Special", "Pitts Special"),
    (["edge540"], "Edge 540", "Zivko Edge 540"),
    (["cap10"], "CAP 10", "Mudry CAP 10"),
    (["dr400"], "DR400", "Robin DR400"),
    (["asoboicon", "icona5"], "Icon A5", "Icon A5"),
    (["ctsl", "flightdesignct"], "CTSL", "Flight Design CT"),
    (["pa28", "dakota"], "Cherokee", "Piper PA-28 Cherokee"),
    (["optica"], "Optica", "Edgley Optica"),
    (["herculesh4", "hughesh4"], "H-4 Hercules", "Hughes H-4 Hercules"),
    (["c130"], "C-130", "Lockheed C-130 Hercules"),
    (["spiritofstlouis", "spiritofstl"], "Spirit of St. Louis", "Spirit of St. Louis"),
    (["s64f", "aircrane", "skycrane"], "S-64 Air-Crane", "Sikorsky S-64 Skycrane"),
    (["h125", "as350"], "H125", "Eurocopter AS350 Écureuil"),
    (["h135", "ec135"], "H135", "Eurocopter EC135"),
    (["bell407"], "Bell 407", "Bell 407"),
    (["uh1"], "UH-1", "Bell UH-1 Iroquois"),
    (["r66"], "R66", "Robinson R66"),
    (["r44"], "R44", "Robinson R44"),
    (["cabri"], "Cabri G2", "Guimbal Cabri G2"),
]

FREE = re.compile(r"^(cc0|cc[ -]by|cc[ -]by-sa|public domain|pd|attribution|gfdl|fal|free art)", re.I)


def get(host, params):
    params = dict(params, format="json", formatversion="2")
    url = f"https://{host}/w/api.php?" + urllib.parse.urlencode(params)
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.load(r)


def plain(markup):
    text = html.unescape(re.sub(r"<[^>]+>", "", markup or ""))
    text = re.sub(r"\S+\s*(\[at\]|@)\s*\S+", "", text)  # no e-mail addresses in a status
    return re.sub(r"\s+", " ", text).strip(" ,")


def main():
    articles = sorted({t[2] for t in TYPES})
    lead = {}  # article -> file name
    for i in range(0, len(articles), 40):
        d = get("en.wikipedia.org", {"action": "query", "prop": "pageimages", "piprop": "name", "redirects": "1",
                                     "titles": "|".join(articles[i:i + 40])})
        q = d.get("query", {})
        back = {}
        for r in q.get("redirects", []) + q.get("normalized", []):
            back.setdefault(r["to"], []).append(r["from"])
        for p in q.get("pages", []):
            if "pageimage" not in p:
                continue
            names = [p["title"]] + back.get(p["title"], [])
            for n in list(names):
                names += back.get(n, [])
            for n in names:
                lead[n] = p["pageimage"]
        time.sleep(1)

    files = sorted(set(lead.values()))
    info = {}  # file -> (url, artist, licence)
    for i in range(0, len(files), 40):
        d = get("commons.wikimedia.org", {"action": "query", "prop": "imageinfo", "iiprop": "url|extmetadata", "iiurlwidth": "512",
                                          "titles": "|".join("File:" + f for f in files[i:i + 40])})
        for p in d.get("query", {}).get("pages", []):
            ii = (p.get("imageinfo") or [None])[0]
            if not ii or p.get("missing"):
                continue  # not on Commons (a local, maybe non-free, file)
            meta = ii.get("extmetadata", {})
            licence = plain(meta.get("LicenseShortName", {}).get("value", ""))
            if not FREE.match(licence):
                continue
            artist = plain(meta.get("Artist", {}).get("value", ""))[:60]
            url = ii.get("thumburl") or ii.get("url")
            url = url.split("?")[0]
            info[p["title"][len("File:"):].replace(" ", "_")] = (url, artist, licence)
        time.sleep(1)

    out, missing = [], []
    for keys, name, article in TYPES:
        f = lead.get(article)
        hit = info.get(f.replace(" ", "_")) if f else None
        if not hit:  # the name still serves; the game's icon stands in for the photo
            missing.append(article)
            out.append({"keys": keys, "name": name})
            continue
        url, artist, licence = hit
        out.append({"keys": keys, "name": name, "photo": url, "credit": f"{artist}, {licence}" if artist else licence,
                    "source": "https://en.wikipedia.org/wiki/" + urllib.parse.quote(article.replace(" ", "_"))})
    with open(OUT, "w", encoding="utf-8") as fh:
        json.dump({"comment": "Made by tools/fetch_discord_photos.py: one free Wikimedia Commons photo per aircraft type for the Discord status. "
                              "The companion hands the link to Discord, it downloads nothing.", "types": out}, fh, ensure_ascii=False, indent=1)
        fh.write("\n")
    print(f"{len(out)} types with a photo, {len(missing)} without: {', '.join(missing)}")


if __name__ == "__main__":
    sys.exit(main())
