#!/usr/bin/env python3
"""Checks the static site: every page parses, local links and images exist,
every <img> has alt/width/height, no WordPress leftovers, deploy/install.sh
copies every top-level item of the site."""
import html.parser
import pathlib
import re
import sys
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parent.parent
PAGES = ["index.html", "pricing-and-license/index.html", "404.html"]
NOT_DEPLOYED = {"deploy", "tests", "README.md"}


class Page(html.parser.HTMLParser):
    def __init__(self):
        super().__init__()
        self.refs = []
        self.images = []
        self.title = None
        self._in_title = False

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        for key in ("href", "src"):
            if key in attrs:
                self.refs.append(attrs[key])
        if tag == "img":
            self.images.append(attrs)
        if tag == "title":
            self._in_title = True

    def handle_endtag(self, tag):
        if tag == "title":
            self._in_title = False

    def handle_data(self, data):
        if self._in_title:
            self.title = (self.title or "") + data


def resolve(ref):
    path = urllib.parse.urlparse(ref).path
    target = ROOT / path.lstrip("/")
    if path.endswith("/"):
        target = target / "index.html"
    return target


def main():
    errors = []
    for name in PAGES:
        text = (ROOT / name).read_text(encoding="utf-8")
        page = Page()
        page.feed(text)
        if not page.title:
            errors.append(f"{name}: no <title>")
        if "wp-content" in text or "psqlorm.org/" in text:
            errors.append(f"{name}: WordPress or absolute site URL left")
        for ref in page.refs:
            scheme = urllib.parse.urlparse(ref).scheme
            if scheme in ("http", "https", "mailto"):
                continue
            if not ref.startswith("/"):
                errors.append(f"{name}: relative link {ref}")
            elif not resolve(ref).is_file():
                errors.append(f"{name}: broken link {ref}")
        for img in page.images:
            for key in ("alt", "width", "height"):
                if key not in img:
                    errors.append(f"{name}: <img src={img.get('src')}> without {key}")
    script = (ROOT / "deploy" / "install.sh").read_text(encoding="utf-8")
    deployed = set(re.search(r'^content="([^"]*)"', script, re.M).group(1).split())
    present = {p.name for p in ROOT.iterdir()} - NOT_DEPLOYED
    for name in sorted(present - deployed):
        errors.append(f"{name}: not in install.sh content list")
    for name in sorted(deployed - present):
        errors.append(f"{name}: in install.sh content list but missing")
    for error in errors:
        print(error)
    print(f"{len(PAGES)} pages, {len(errors)} errors")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
