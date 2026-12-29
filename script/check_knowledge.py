#!/usr/bin/env python3
"""Run strict OKF validation and check the paths specific to Agent World."""

import argparse
import hashlib
import subprocess
import sys
from html.parser import HTMLParser
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.error import URLError
from urllib.parse import unquote, urlsplit
from urllib.request import urlopen

import yaml
from markdown_it import MarkdownIt

REPO = Path(__file__).resolve().parents[1]
BUNDLE = Path("knowledge")
PUBLIC_GUIDES = ("README.md", "CONTRIBUTING.md", "SECURITY.md", "THIRD_PARTY.md",
                 "QUICKSTART.md", "assets/icons/README.md")
REVISION = "527e81aff55992be21507e97004286789126f88c"
URL = ("https://raw.githubusercontent.com/open-knowledge-format/open-knowledge-format/"
       f"{REVISION}/skills/okf-generate/scripts/validate.py")
SHA256 = "7f92df7d6a2118a5b7e5c388aa97de48f6ad31b942abc9e2fc7d344830661f49"


def validate(bundle, local):
    """Run only the verified upstream bytes, including for an offline copy."""
    if local:
        data = local.read_bytes()
    else:
        try:
            with urlopen(URL, timeout=30) as response:
                data = response.read()
        except URLError as exc:
            raise OSError(f"Cannot download {URL}. Use --validator with a local copy. {exc}") from exc
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError(f"Unexpected OKF validator checksum. Use validate.py from {REVISION}.")
    with TemporaryDirectory() as folder:
        script = Path(folder) / "validate.py"
        script.write_bytes(data)
        return subprocess.run([sys.executable, str(script), str(bundle), "--strict"]).returncode


class HtmlLinks(HTMLParser):
    """Capture destinations in raw HTML tokens without inspecting code examples."""

    def __init__(self):
        super().__init__()
        self.links = []

    def handle_starttag(self, tag, attrs):
        if tag in ("a", "img"):
            destination = dict(attrs).get("href" if tag == "a" else "src")
            if destination:
                self.links.append((destination, tag == "img"))


def local_links(parser, text):
    for block in parser.parse(text):
        for token in block.children or [block]:
            if token.type in ("html_inline", "html_block"):
                html = HtmlLinks()
                html.feed(token.content)
                html.close()
                links = html.links
            elif token.type in ("link_open", "image"):
                image = token.type == "image"
                links = [(token.attrs["src" if image else "href"], image)]
            else:
                continue
            for destination, image in links:
                url = urlsplit(destination)
                if not url.scheme and not url.netloc and url.path:
                    yield destination, unquote(url.path), image


def check_paths(repo):
    """Check the self-contained OKF bundle, root guides and icon documentation."""
    repo = repo.resolve()
    bundle = repo / BUNDLE
    root = bundle / "index.md"
    if not root.is_file():
        return [f"Missing {root.relative_to(repo)}"]
    pages = {page for page in bundle.rglob("*.md")
             if not any(p.startswith(".") for p in page.relative_to(bundle).parts)}
    # Local notes can live beside README.md. Only read public entry points.
    guides = {repo / name for name in PUBLIC_GUIDES if (repo / name).is_file()}
    parser = MarkdownIt("commonmark").enable("table")
    errors, sources = [], set()
    edges = {page: set() for page in pages}
    links = 0
    for page in sorted(pages | guides):
        name = page.relative_to(repo)
        boundary = bundle if page in pages else repo
        if not page.resolve().is_relative_to(boundary):
            errors.append(f"{name} points outside its documentation root")
            continue
        text = page.read_text(encoding="utf-8-sig")
        meta = {}
        if page in pages and text.startswith("---\n"):
            # The upstream validator has already checked the YAML and delimiters.
            header, _, text = (text[4:] + "\n").partition("\n---\n")
            meta = yaml.safe_load(header) or {}
        if page == root and meta.get("okf_version") != "0.3":
            errors.append(f'{name} must declare okf_version: "0.3"')
        entries = meta.get("sources") or []
        if isinstance(entries, dict):
            entries = [entries]
        for entry in entries:
            resource = entry["resource"]
            if not isinstance(resource, str) or not resource.startswith("repo:"):
                continue
            url = urlsplit(resource)
            path = Path(unquote(url.path))
            target = (repo / path).resolve()
            if path.is_absolute() or url.netloc or not target.is_relative_to(repo) or not target.is_file():
                errors.append(f"{name} has an invalid repository source {resource!r}")
            else:
                sources.add(target)

        for destination, path, image in local_links(parser, text):
            links += 1
            base = boundary if path.startswith("/") else page.parent
            target = (base / path.lstrip("/")).resolve()
            if not target.is_relative_to(boundary) or not (target.is_file() if image else target.exists()):
                errors.append(f"{name} has a broken local link {destination!r}")
            elif page in pages and not image and target in pages:
                edges[page].add(target)

    seen, pending = set(), {root}
    while pending:
        page = pending.pop()
        seen.add(page)
        pending.update(edges[page] - seen)
    for missing in sorted(pages - seen):
        errors.append(f"{missing.relative_to(repo)} is unreachable from {root.relative_to(repo)}")
    if not errors:
        print(f"Checked {len(pages)} OKF pages, {len(guides)} guides, {links} local links "
              f"and {len(sources)} distinct repository sources.")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--validator", type=Path, help="offline copy of the pinned upstream validate.py")
    args = parser.parse_args()
    try:
        status = validate(REPO / BUNDLE, args.validator)
        if status:
            return status
        errors = check_paths(REPO)
    except (OSError, ValueError, yaml.YAMLError) as exc:
        print(f"Knowledge check failed: {exc}", file=sys.stderr)
        return 2
    for error in errors:
        print(error, file=sys.stderr)
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main())
