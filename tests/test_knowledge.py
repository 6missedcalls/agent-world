"""Offline regressions for Agent World's OKF path and validator checks."""

import tempfile
import unittest
from pathlib import Path

from script.check_knowledge import BUNDLE, check_paths, validate


class KnowledgeChecks(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.repo = Path(temp.name).resolve() / "repo"
        self.bundle = self.repo / BUNDLE
        self.bundle.mkdir(parents=True)
        self.index = self.bundle / "index.md"
        self.index.write_text('---\nokf_version: "0.3"\n---\n[Guide](guide.md)\n')
        self.guide = self.bundle / "guide.md"
        self.guide.write_text("---\ntype: Guide\nsources: [{resource: 'repo:src.cpp'}]\n---\n")
        (self.repo / "src.cpp").touch()

    def test_valid_links(self):
        (self.bundle / "page two.md").write_text("[Home](/index.md)\n")
        with self.guide.open("a") as guide:
            guide.write("""[Next][page]

[page]: page%20two.md#section

[External](https://example.org)

`[Sample](absent.md)`

```
[Code](absent.md)
```
""")
        self.assertEqual(check_paths(self.repo), [])

    def test_broken_index_link_and_unreachable_cycle(self):
        with self.index.open("a") as index:
            index.write("\n[Broken](absent.md)\n")
        (self.bundle / "a.md").write_text("[B](b.md)")
        (self.bundle / "b.md").write_text("[A](a.md)")
        issues = check_paths(self.repo)
        self.assertTrue(any("absent.md" in error for error in issues))
        self.assertEqual(sum("unreachable" in error for error in issues), 2)

    def test_image_is_checked_without_becoming_a_navigation_link(self):
        (self.bundle / "extra.md").write_text("# Extra")
        with self.index.open("a") as index:
            index.write("\n| Figures |\n| --- |\n| ![Missing](missing.png) ![Page](extra.md) |\n")
        issues = check_paths(self.repo)
        self.assertTrue(any("missing.png" in error for error in issues))
        self.assertTrue(any("extra.md is unreachable" in error for error in issues))

    def test_missing_index(self):
        self.index.unlink()
        self.assertIn("index.md", check_paths(self.repo)[0])

    def test_repository_guides_resolve_from_page_or_repository_root(self):
        icons = self.repo / "assets/icons"
        icons.mkdir(parents=True)
        (icons / "example icon.png").touch()
        (icons / "README.md").write_text(
            "[Main](../../README.md) [Guide](/knowledge/guide.md#usage)\n"
            "![Icon](example%20icon.png)\n")
        (self.repo / "README.md").write_text(
            "[Bundle](knowledge/) [Remote](https://example.org) [Heading](#intro)\n"
            '<img src="assets/icons/example%20icon.png">\n\n'
            '`<img src="missing.png">`\n')
        self.assertEqual(check_paths(self.repo), [])

    def test_broken_links_in_guides(self):
        icons = self.repo / "assets/icons"
        icons.mkdir(parents=True)
        (icons / "README.md").write_text("![Icon](deleted.png)\n")
        (self.repo / "README.md").write_text('<img src="absent.png">\n')
        (self.repo / "CONTRIBUTING.md").write_text("[Missing](missing.md)\n")
        issues = check_paths(self.repo)
        self.assertEqual(len(issues), 3)
        for missing in ("absent.png", "deleted.png", "missing.md"):
            self.assertTrue(any(missing in error for error in issues))

    def test_private_notes_are_outside_the_public_guides(self):
        (self.repo / "local-notes.md").write_text("[Local](absent.md)\n")
        self.assertEqual(check_paths(self.repo), [])

    def test_local_links_cannot_leave_their_root(self):
        (self.repo.parent / "external.md").touch()
        (self.repo / "README.md").write_text("[Escape](%2E%2E/external.md)\n")
        with self.guide.open("a") as guide:
            guide.write("[Outside bundle](../src.cpp)\n")
        issues = check_paths(self.repo)
        self.assertEqual(len(issues), 2)
        self.assertTrue(any("external.md" in error for error in issues))
        self.assertTrue(any("../src.cpp" in error for error in issues))

    def test_root_guide_cannot_make_an_orphan_reachable(self):
        (self.bundle / "orphan.md").write_text("# Orphan")
        (self.repo / "README.md").write_text("[Orphan](knowledge/orphan.md)\n")
        self.assertIn("orphan.md is unreachable", check_paths(self.repo)[0])

    def test_missing_source(self):
        (self.repo / "src.cpp").unlink()
        self.assertIn("repo:src.cpp", check_paths(self.repo)[0])

    def test_escaped_source(self):
        (self.repo.parent / "outside").touch()
        self.guide.write_text("---\ntype: Guide\nsources: {resource: 'repo:%2E%2E/outside'}\n---\n")
        self.assertIn("repository source", check_paths(self.repo)[0])

    def test_reject_validator_tampering(self):
        script = self.repo / "validate.py"
        script.write_text("raise RuntimeError('Must never run')")
        with self.assertRaisesRegex(ValueError, "checksum"):
            validate(self.bundle, script)
