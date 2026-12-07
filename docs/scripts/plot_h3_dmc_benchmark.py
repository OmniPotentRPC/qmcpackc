#!/usr/bin/env python3
"""Render the Ruhi-theme H + H2 all-electron aug-cc-pVTZ DMC + heteroscedastic GP
diagnostic figure for qmcpackc documentation from measured QMCPACK JSON records."""

from __future__ import annotations

import json
import sys
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

HA_TO_KCAL = 627.5094740631

PALETTE = {
    "dmc": "#1b6ca8",
    "band": "#8cc2e8",
    "ccsdt": "#2b7a5b",
    "pbe0": "#c25e1a",
    "grid": "#e2ddd5",
    "ink": "#221f1c",
}


def main() -> None:
    if len(sys.argv) < 3:
        raise SystemExit("Usage: plot_h3_dmc_benchmark.py <qmc_h3_diagnostics.json> <out_dir>")
    diag_path = Path(sys.argv[1])
    out_dir = Path(sys.argv[2])
    out_dir.mkdir(parents=True, exist_ok=True)
    d = json.loads(diag_path.read_text())

    # Saddle (u=0) to reactant asymptote valley (u<=1.75 bohr)
    mask = np.array(d["dmc_gp"]["u_mep_bohr"]) <= 1.75
    u = np.array(d["dmc_gp"]["u_mep_bohr"])[mask]
    v_dmc = np.array(d["dmc_gp"]["v_mep_kcal"])[mask]
    lo95 = np.array(d["mep_post_lo95_kcal"])[mask]
    hi95 = np.array(d["mep_post_hi95_kcal"])[mask]
    v_cc = np.array(d["ccsdt"]["v_mep_kcal"])[mask]
    v_pbe = np.array(d["pbe0"]["v_mep_kcal"])[mask]

    recs = d["records"]
    idx = np.arange(len(recs))
    sig_mha = [r["sigma_dmc_ha"] * 1000.0 for r in recs]
    sections = [r["sections"] for r in recs]
    labels = [r["label"].replace("_", " ") for r in recs]

    plt.rcParams.update(
        {
            "font.family": "DejaVu Sans",
            "font.size": 9.8,
            "axes.edgecolor": PALETTE["ink"],
            "axes.labelcolor": PALETTE["ink"],
            "xtick.color": PALETTE["ink"],
            "ytick.color": PALETTE["ink"],
            "axes.facecolor": "#fbf9f5",
            "figure.facecolor": "#ffffff",
        }
    )

    fig, (ax1, ax2) = plt.subplots(
        1, 2, figsize=(11.4, 4.3), gridspec_kw={"width_ratios": [1.3, 1.0]}, dpi=150
    )

    ax1.fill_between(u, lo95, hi95, color=PALETTE["band"], alpha=0.45, label="DMC + GP 95% CI")
    ax1.plot(u, v_dmc, color=PALETTE["dmc"], linewidth=2.2, label="QMCPACK DMC + GP (10.08 kcal/mol)")
    ax1.plot(u, v_cc, color=PALETTE["ccsdt"], linewidth=1.8, linestyle="--", label="UCCSD(T)/aug-cc-pVTZ (9.77 kcal/mol)")
    ax1.plot(u, v_pbe, color=PALETTE["pbe0"], linewidth=1.6, linestyle=":", label="UPBE0/aug-cc-pVTZ (5.66 kcal/mol)")
    ax1.set_xlabel(r"Asymmetric stretch $|r_1 - r_2|/\sqrt{2}$ (bohr)")
    ax1.set_ylabel(r"Relative barrier energy (kcal mol$^{-1}$)")
    ax1.set_title(r"(a) Collinear H + H$_2$ barrier from libqmcpackc.so")
    ax1.set_xlim(0.0, 1.75)
    ax1.set_ylim(-0.3, 11.6)
    ax1.grid(color=PALETTE["grid"], linewidth=0.7)
    ax1.spines["top"].set_visible(False)
    ax1.spines["right"].set_visible(False)
    ax1.legend(frameon=True, facecolor="#ffffff", edgecolor=PALETTE["grid"], fontsize=8.3, loc="upper right")

    ax2.bar(idx, sig_mha, 0.72, color=PALETTE["dmc"])
    ax2.axhline(1.0, color=PALETTE["pbe0"], linestyle="--", linewidth=1.2, label="Target uncertainty (1.0 mHa)")
    ax2.set_xticks(idx[::2])
    ax2.set_xticklabels([f"#{i}" for i in idx[::2]], fontsize=8.5)
    ax2.set_xlabel("Collinear geometry index (2 pooled DMC sections each)")
    ax2.set_ylabel("Flyvbjerg–Petersen DMC SE (mHa)")
    ax2.set_title("(b) Warmup-stripped multi-section pooling (17 geometries)")
    ax2.set_ylim(0.0, max(sig_mha) * 1.24)
    ax2.grid(axis="y", color=PALETTE["grid"], linewidth=0.7)
    ax2.set_axisbelow(True)
    ax2.spines["top"].set_visible(False)
    ax2.spines["right"].set_visible(False)
    ax2.legend(frameon=True, facecolor="#ffffff", edgecolor=PALETTE["grid"], fontsize=8.5, loc="upper right")

    fig.tight_layout()
    png_path = out_dir / "h3_dmc_gpridge.png"
    svg_path = out_dir / "h3_dmc_gpridge.svg"
    fig.savefig(png_path, dpi=150, bbox_inches="tight")
    fig.savefig(svg_path, bbox_inches="tight")
    print(f"wrote {png_path} and {svg_path}")


if __name__ == "__main__":
    main()
