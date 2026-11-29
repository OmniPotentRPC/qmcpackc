#!/usr/bin/env python3
"""Install qmcpackc into a prefix, then compile a pkg-config consumer.

The consumer links the installed package and exercises the surface that
needs no QMCPACK installation: version and ABI queries, argument checks,
the scalar.dat estimate and the Capabilities size query.
"""
import argparse
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path


CONSUMER_C = r"""
#include "qmcpackc.h"

#include <stdio.h>
#include <string.h>

int main(void) {
  const char *version = qmcpackc_version();
  if (version == NULL || strncmp(version, "qmcpackc/", 9) != 0) {
    fprintf(stderr, "bad version\n");
    return 1;
  }
  if (qmcpackc_c_abi_version() != RGPOT_QMCPACKC_C_ABI_VERSION ||
      qmcpackc_abi_version() != QMCPACKC_ABI_VERSION) {
    fprintf(stderr, "ABI version mismatch\n");
    return 1;
  }
  int available = qmcpackc_available();

  if (qmcpackc_session_create(NULL, 0) != NULL ||
      qmcpackc_session_create_from_config(NULL, 0) != NULL) {
    fprintf(stderr, "an empty message was accepted\n");
    return 2;
  }
  qmcpackc_session_destroy(NULL);
  if (qmcpackc_configure(NULL, 0) == 0 ||
      qmcpackc_session_configure(NULL, NULL, 0) == 0) {
    fprintf(stderr, "an empty configuration was accepted\n");
    return 2;
  }
  size_t written = 0;
  QmcpackCResult r =
      qmcpackc_session_calculate_result(NULL, NULL, 0, NULL, 0, &written);
  if (r.ok || r.message[0] == 0) {
    fprintf(stderr, "null session evaluated\n");
    return 2;
  }

  /* 24 blocks of weight 1; the first two are discarded. */
  char text[4096] = "# index LocalEnergy LocalEnergy_sq BlockWeight\n";
  for (int i = 0; i < 24; ++i) {
    const double e = -1.0 + 0.01 * (double)((i * 7) % 5);
    char row[128];
    snprintf(row, sizeof(row), "%d %.17g %.17g 1\n", i, e, e * e);
    strcat(text, row);
  }
  QmcpackCEstimate estimate;
  if (qmcpackc_estimate_scalar(text, strlen(text), 2, &estimate) != 0 ||
      estimate.blocks != 22 || estimate.discarded != 2 ||
      !(estimate.mean > -1.0 && estimate.mean < -0.96) ||
      !(estimate.standard_error > 0.0)) {
    fprintf(stderr, "scalar estimate: %s\n", qmcpackc_last_error());
    return 3;
  }

  size_t size = 0;
  if (qmcpackc_capabilities_result(NULL, 0, &size) != -1 || size == 0) {
    fprintf(stderr, "capabilities size query failed\n");
    return 4;
  }

  printf("installed-consumer ok: %s available=%d\n", version, available);
  return 0;
}
"""


def run(cmd, **kw):
    print("+", shlex.join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def output(cmd, env=None):
    print("+", shlex.join(str(c) for c in cmd), flush=True)
    return subprocess.check_output(
        [str(c) for c in cmd], text=True, env=env
    ).strip()


def lib_dirs(prefix: Path):
    return [d for d in (prefix / "lib", prefix / "lib64") if d.is_dir()] + list(
        (prefix / "lib").glob("x86_64*")
    )


def pkg_config_env(prefix: Path):
    env = os.environ.copy()
    pkg_dirs = [d / "pkgconfig" for d in lib_dirs(prefix) if (d / "pkgconfig").is_dir()]
    if not pkg_dirs:
        raise SystemExit(f"no pkgconfig dir under {prefix}")
    existing = env.get("PKG_CONFIG_PATH", "")
    paths = [str(d) for d in pkg_dirs]
    if existing:
        paths.append(existing)
    env["PKG_CONFIG_PATH"] = os.pathsep.join(paths)
    return env


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source-dir", required=True)
    parser.add_argument("--build-root", required=True)
    parser.add_argument("--install-prefix", required=True)
    parser.add_argument("--meson", default="meson")
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--pkg-config", default="pkg-config")
    args = parser.parse_args()

    source = Path(args.source_dir).resolve()
    build_root = Path(args.build_root).resolve()
    prefix = Path(args.install_prefix).resolve()
    for stale in (build_root, prefix):
        if stale.exists():
            shutil.rmtree(stale)
    build_root.mkdir(parents=True)

    inner_build = build_root / "package-build"
    run(
        [
            args.meson,
            "setup",
            inner_build,
            source,
            f"--prefix={prefix}",
            "-Dwith_tests=false",
            "-Dschema_sync=disabled",
        ]
    )
    run([args.meson, "compile", "-C", inner_build])
    run([args.meson, "install", "-C", inner_build])

    so_links = list(prefix.rglob("libqmcpackc.so.1"))
    if not so_links:
        raise SystemExit("libqmcpackc.so.1 not installed (soversion 1)")
    if not list(prefix.rglob("qmcpackc.h")):
        raise SystemExit("qmcpackc.h not installed")
    if not list(prefix.rglob("qmcpackc.pc")):
        raise SystemExit("qmcpackc.pc not installed")

    env = pkg_config_env(prefix)
    output([args.pkg_config, "--modversion", "qmcpackc"], env=env)
    output([args.pkg_config, "--cflags", "--libs", "qmcpackc"], env=env)
    cflags = shlex.split(output([args.pkg_config, "--cflags", "qmcpackc"], env=env))
    libs = shlex.split(output([args.pkg_config, "--libs", "qmcpackc"], env=env))

    consumer_dir = build_root / "consumer"
    consumer_dir.mkdir()
    (consumer_dir / "main.c").write_text(CONSUMER_C, encoding="utf-8")
    consumer_bin = consumer_dir / "consumer"
    run([args.cc, consumer_dir / "main.c", "-o", consumer_bin] + cflags + libs)

    run_env = dict(os.environ)
    run_env["LD_LIBRARY_PATH"] = os.pathsep.join(
        [str(d) for d in lib_dirs(prefix)] + [run_env.get("LD_LIBRARY_PATH", "")]
    )
    run([consumer_bin], env=run_env)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
