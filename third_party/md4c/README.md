# MD4C

Vendored from [mity/md4c v0.6.0](https://github.com/mity/md4c/tree/v0.6.0/src)
under the [MIT license](LICENSE.md). Only the C parser and the entity lookup
table are built. The HTML renderer is not used. The five upstream files were
checked against their Git blob hashes on import.

Local changes in `md4c.c` are marked with "Agent World". They reject a table
whose header and delimiter have different column counts, allow a table to
follow a paragraph directly, and let headings and fences end a table without
an intervening blank line. Bare URL paths accept balanced parentheses and
exclude sentence-ending periods. Recheck tests/chat_markdown.cpp on upgrades.
