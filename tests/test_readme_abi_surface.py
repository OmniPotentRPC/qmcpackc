#!/usr/bin/env python3
"""The README's C block and the reference page match include/qmcpackc.h."""
import os
import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
HEADER = Path(os.environ.get("QMCPACKC_HEADER_PATH", ROOT / "include" / "qmcpackc.h"))
README = Path(os.environ.get("QMCPACKC_README_PATH", ROOT / "README.md"))
REFERENCE = ROOT / "docs" / "orgmode" / "reference" / "c-abi.org"

DECL_RE = re.compile(
    r"""
    (?:^|\n)\s*
    (?:RGPOT_QMCPACKC_API\s+)?
    (?:
      QmcpackCResult\s+|
      QmcpackCSession\s+\*\s*|
      const\s+char\s+\*\s*|
      size_t\s+|
      int\s+|
      void\s+
    )
    (qmcpackc_[A-Za-z0-9_]+)\s*\(
    """,
    re.VERBOSE,
)

# The minimum potential ABI profile, as rgpot's ProfileLoader resolves it.
PROFILE = (
    "qmcpackc_abi_version",
    "qmcpackc_version",
    "qmcpackc_available",
    "qmcpackc_last_error",
    "qmcpackc_finalize",
    "qmcpackc_configure",
    "qmcpackc_session_create_from_config",
    "qmcpackc_session_configure",
    "qmcpackc_session_destroy",
    "qmcpackc_potential_result_size_for_force_input",
    "qmcpackc_session_calculate_result",
    "qmcpackc_calculate_result_from_config",
    "qmcpackc_capabilities_result",
)


def unique_in_order(names):
    seen = set()
    out = []
    for name in names:
        if name not in seen:
            seen.add(name)
            out.append(name)
    return out


def declared_abi_names(text):
    return unique_in_order(DECL_RE.findall(text))


def readme_abi_block(text):
    match = re.search(r"```c\n(?P<body>.*?)\n```", text, re.S)
    if not match:
        raise AssertionError("README.md does not contain a C ABI code block")
    return match.group("body")


class ReadmeAbiSurfaceTest(unittest.TestCase):
    maxDiff = None

    def test_readme_c_block_matches_header_exports(self):
        header_names = declared_abi_names(HEADER.read_text(encoding="utf-8"))
        readme_names = declared_abi_names(
            readme_abi_block(README.read_text(encoding="utf-8"))
        )
        self.assertEqual(sorted(set(header_names) - set(readme_names)), [])
        self.assertEqual(sorted(set(readme_names) - set(header_names)), [])
        self.assertEqual(readme_names, header_names)

    def test_profile_symbols_are_declared(self):
        header_names = declared_abi_names(HEADER.read_text(encoding="utf-8"))
        self.assertEqual(len(PROFILE), 13)
        self.assertEqual([n for n in PROFILE if n not in header_names], [])
        # The profile comes first in the header, in one block.
        self.assertEqual(sorted(header_names[: len(PROFILE)]), sorted(PROFILE))

    def test_reference_page_names_every_function(self):
        header_names = declared_abi_names(HEADER.read_text(encoding="utf-8"))
        reference = REFERENCE.read_text(encoding="utf-8")
        self.assertEqual([n for n in header_names if n not in reference], [])

    def test_readme_states_what_the_engine_is(self):
        readme = README.read_text(encoding="utf-8")
        for term in [
            "energy-only",
            "process arm",
            "embedded arm",
            "in memory",
            "forcesValid",
            "energyUncertainty",
            "energySamples",
            "35b72927f5ffda8fdc90ad38f48e8eed983a2675",
            "rgconf",
            "embed/README.md",
            "docs/orgmode",
        ]:
            with self.subTest(term=term):
                self.assertIn(term, readme)


if __name__ == "__main__":
    raise SystemExit(unittest.main())
