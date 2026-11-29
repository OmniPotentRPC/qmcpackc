#!/usr/bin/env python3
"""Static checks on the install surface declared in meson.build."""
import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MESON = ROOT / "meson.build"
OPTIONS = ROOT / "meson_options.txt"
TESTS_MESON = ROOT / "tests" / "meson.build"
PIXI = ROOT / "pixi.toml"
WRAP = ROOT / "subprojects" / "rgconf-schema.wrap"
CONSUMER = ROOT / "tests" / "test_installed_pkgconfig_consumer.py"
EMBED = ROOT / "embed"

PACKAGING_TESTS = [
    "readme-abi-surface",
    "meson-install-contract",
    "qmcpackc-installed-pkgconfig-consumer",
]


class MesonInstallContractTest(unittest.TestCase):
    maxDiff = None

    def setUp(self):
        self.text = MESON.read_text(encoding="utf-8")

    def test_public_header_is_installed(self):
        self.assertRegex(
            self.text,
            re.compile(
                r"install_headers\(\s*'include/qmcpackc\.h'\s*,\s*subdir:\s*'qmcpackc'\s*,?\s*\)",
                re.S,
            ),
        )

    def test_pkg_config_file_exports_qmcpackc_library(self):
        self.assertIn("pkgconfig = import('pkgconfig')", self.text)
        self.assertRegex(
            self.text,
            re.compile(
                r"pkgconfig\.generate\(\s*"
                r"name:\s*'qmcpackc'\s*,.*"
                r"filebase:\s*'qmcpackc'\s*,.*"
                r"libraries:\s*libqmcpackc\s*,.*"
                r"subdirs:\s*'qmcpackc'\s*,.*"
                r"version:\s*meson\.project_version\(\)\s*,.*",
                re.S,
            ),
        )

    def test_shared_library_is_libqmcpackc_soversion_one(self):
        self.assertRegex(self.text, r"library\(\s*'qmcpackc'")
        self.assertRegex(self.text, r"soversion:\s*'1'")
        self.assertIn("gnu_symbol_visibility: 'hidden'", self.text)
        self.assertIn("src/libqmcpackc.map", self.text)

    def test_schema_is_vendored_and_pinned(self):
        self.assertTrue((ROOT / "schema" / "potential.capnp").is_file())
        self.assertTrue((ROOT / "schema" / "common.capnp").is_file())
        wrap = WRAP.read_text(encoding="utf-8")
        self.assertIn("5c8618d8597a52028ca74ca3610b772455284111", wrap)
        self.assertIn("OmniPotentRPC/rgconf", wrap)
        schema = (ROOT / "schema" / "potential.capnp").read_text(encoding="utf-8")
        self.assertIn("struct QmcpackParams", schema)
        self.assertIn("qmcpack   @32 :QmcpackParams", schema)
        self.assertIn("energyUncertainty @33", schema)
        self.assertIn("energyStochastic @20", schema)

    def test_the_embedded_arm_is_an_option(self):
        options = OPTIONS.read_text(encoding="utf-8")
        for name in ["with_qmcpack", "qmcpack_embed_dir", "qmcpack_embed_fake"]:
            with self.subTest(option=name):
                self.assertIn("option('" + name + "'", options)
        self.assertRegex(options, r"option\('with_qmcpack', type: 'boolean', value: false")
        for name in [
            "qmcpackc_embed.h",
            "qmcpackc_embed.cpp",
            "CMakeLists.txt",
            "embed_smoke.c",
            "README.md",
        ]:
            with self.subTest(file=name):
                self.assertTrue((EMBED / name).is_file())

    def test_packaging_tests_are_registered(self):
        tests_meson = TESTS_MESON.read_text(encoding="utf-8")
        registered = set(re.findall(r"test\(\s*'([^']+)'", tests_meson))
        self.assertEqual([n for n in PACKAGING_TESTS if n not in registered], [])

    def test_installed_consumer_exercises_rgpot_surface(self):
        consumer = CONSUMER.read_text(encoding="utf-8")
        for term in [
            "qmcpackc.h",
            "qmcpackc_session_create",
            "qmcpackc_session_destroy",
            "qmcpackc_estimate_scalar",
            "qmcpackc_capabilities_result",
            "qmcpackc_available",
            "pkg-config",
            "--cflags",
            "--libs",
            "PKG_CONFIG_PATH",
        ]:
            with self.subTest(term=term):
                self.assertIn(term, consumer)

    def test_pixi_ships_the_build_toolchain(self):
        pixi = PIXI.read_text(encoding="utf-8")
        for term in [
            'name = "qmcpackc"',
            'meson = ">=1.5.2,<2"',
            'ninja = ">=1.11,<2"',
            'pkgconf = ">=2.5.1,<3"',
            'compilers = ">=1.8.0,<2"',
            "capnproto",
        ]:
            with self.subTest(term=term):
                self.assertIn(term, pixi)


if __name__ == "__main__":
    raise SystemExit(unittest.main())
