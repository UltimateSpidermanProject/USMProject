#!/usr/bin/env python3
"""Check the static site locally, including case-sensitive paths and fragments."""
from collections import Counter
from html.parser import HTMLParser
from pathlib import Path
from posixpath import dirname, join, normpath
from urllib.parse import parse_qs, unquote, urlsplit
import re
import sys

DOCS = Path(__file__).resolve().parents[1] / "docs"
YOUTUBE_EMBED = re.compile(r"https://www\.youtube-nocookie\.com/embed/[A-Za-z0-9_-]{11}(?:\?[^#\s]+)?")


class Document(HTMLParser):
    def __init__(self):
        super().__init__()
        self.anchors = Counter()
        self.references = []
        self.issues = []
        self.english = False

    def handle_starttag(self, tag, attrs):
        data = dict(attrs)
        if tag == "html":
            self.english = data.get("lang") == "en"
        if data.get("id"):
            self.anchors[data["id"]] += 1
        if tag == "img" and "alt" not in data:
            self.issues.append("Missing image alternative at line %d" % self.getpos()[0])
        if tag == "iframe" and "src" in data and not YOUTUBE_EMBED.fullmatch(data["src"] or ""):
            self.issues.append("Invalid YouTube embed URL at line %d" % self.getpos()[0])
        for key in ("src", "href", "poster"):
            if data.get(key):
                self.references.append(data[key])


def check(root):
    files = {p.relative_to(root).as_posix(): p for p in root.rglob("*") if p.is_file()}
    errors, refs, pages = [], [], {}
    for name in ("index.html", ".nojekyll", "modding/index.html", "modding/guide.html",
                 "modding/assets.js", "modding/sounds.js", "modding/materials.js"):
        if name not in files:
            errors.append("Missing " + name)
    for name, path in files.items():
        if name.endswith(".html"):
            page = Document()
            page.feed(path.read_text(encoding="utf-8-sig"))
            page.close()
            pages[name] = page
            if not page.english:
                errors.append(name + " needs an English language declaration")
            errors.extend(name + " " + problem for problem in page.issues)
            errors.extend(name + " duplicate ID " + key for key, count in page.anchors.items() if count > 1)
            refs.extend((name, ref) for ref in page.references)
        if name.endswith(".css"):
            for ref in re.findall(r"""url\(\s*['"]?([^'")]+)""", path.read_text(encoding="utf8")):
                refs.append((name, ref.strip()))
    for origin, ref in refs:
        parsed = urlsplit(ref)
        if parsed.scheme in ("https", "mailto", "data"):
            continue
        raw = unquote(parsed.path)
        if parsed.scheme or parsed.netloc or raw.startswith("/") or "\\" in raw:
            errors.append(origin + " non-portable link " + ref)
            continue
        target = normpath(join(dirname(origin), raw)) if raw else origin
        if raw.endswith("/"):
            target = normpath(join(target, "index.html"))
        if target not in files:
            errors.append(origin + " missing target " + ref)
        elif target == "modding/index.html" and parsed.fragment.startswith("q="):
            # The asset browser reads a URL-encoded query in the fragment.
            try:
                params = parse_qs(parsed.fragment, strict_parsing=True)
                if not params.get("q") or not params["q"][0].strip():
                    raise ValueError("empty query")
            except ValueError:
                errors.append(origin + " invalid asset search " + ref)
        elif target in pages and parsed.fragment and unquote(parsed.fragment) not in pages[target].anchors:
            errors.append(origin + " missing anchor " + ref)
    for problem in errors:
        print(problem)
    print("Website checked %d pages and %d references. Found %d problems." %
          (len(pages), len(refs), len(errors)))
    return bool(errors)


if __name__ == "__main__":
    sys.exit(check(DOCS))
