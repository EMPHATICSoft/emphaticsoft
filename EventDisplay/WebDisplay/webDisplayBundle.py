#!/usr/bin/env python3
"""Pack a static web display export (WebDisplay with exportDir set) into ONE html file.

The file opens by double click (file://), needs no web server and can be mailed or attached to notes.
Every exported file (events.json, events/*, geometry/*) is inlined; a small fetch() shim in front of the
viewer serves them, so the viewer code is the same as in the exported index.html.  three.js still comes
from its CDN, so the browser needs internet access, as for the live display.

Usage: webDisplayBundle.py <exportDir> <out.html> [--events N]
  --events N  keep only the first N exported events (smaller file)
"""
import argparse
import base64
import json
import pathlib
import sys

SHIM = """<script>
// webDisplayBundle.py: serve the inlined export files to fetch() (also used by three.js loaders).
(function () {
  const files = JSON.parse(document.getElementById("evd-bundle").textContent);
  const base = location.href.replace(/[?#].*$/, "").replace(/[^/]*$/, "");
  const realFetch = window.fetch.bind(window);
  window.fetch = function (input, init) {
    const url = (typeof input === "string") ? input : input.url;
    let key = new URL(url, base).href;
    if (key.startsWith(base)) key = decodeURIComponent(key.slice(base.length));
    if (Object.prototype.hasOwnProperty.call(files, key)) {
      return Promise.resolve(new Response(files[key], { status: 200 }));
    }
    return realFetch(input, init);
  };
})();
</script>
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("exportDir", type=pathlib.Path)
    ap.add_argument("out", type=pathlib.Path)
    ap.add_argument("--events", type=int, default=0, help="keep only the first N events")
    args = ap.parse_args()

    d = args.exportDir
    page = (d / "index.html").read_text()
    events = json.loads((d / "events.json").read_text())
    if args.events > 0:
        events = events[: args.events]

    files = {"events.json": json.dumps(events)}
    for path in sorted((d / "geometry").iterdir()):
        files["geometry/" + path.name] = path.read_text()
    for evt in events:
        for path in sorted((d / evt["dir"]).rglob("*.json")):
            files[path.relative_to(d).as_posix()] = path.read_text()

    # Inline as JSON; "</" would end the <script> element early
    blob = json.dumps(files, separators=(",", ":")).replace("</", "<\\/")
    bundle = '<script type="application/json" id="evd-bundle">' + blob + "</script>\n" + SHIM

    anchor = '<script type="module">'
    if page.count(anchor) != 1:
        sys.exit("index.html: expected one module script")
    page = page.replace(anchor, bundle + anchor)

    logo = d / "EMPHATICLogo.png"
    if logo.exists():
        uri = "data:image/png;base64," + base64.b64encode(logo.read_bytes()).decode()
        page = page.replace('src="EMPHATICLogo.png"', 'src="' + uri + '"')

    args.out.write_text(page)
    print(f"{args.out}: {len(events)} events, {len(files)} files, {args.out.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
