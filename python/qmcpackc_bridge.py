"""Zero-copy Python ctypes bridge to libqmcpackc.so (Cap'n Proto C ABI).

Provides a high-level ``QmcpackCSession`` wrapper that encodes rgconf
``PotentialConfig`` (qmcpack arm) and ``ForceInput`` messages via pycapnp,
calls ``libqmcpackc.so`` in-process, and returns the pooled DMC/VMC energy,
Flyvbjerg-Petersen standard error, effective sample count, and detailed
``QmcpackCEstimate`` diagnostics.
"""

from __future__ import annotations

import ctypes
from dataclasses import dataclass
from pathlib import Path
from typing import Sequence

import capnp


class _QmcpackCResult(ctypes.Structure):
    _fields_ = [
        ("ok", ctypes.c_int),
        ("energy_h", ctypes.c_double),
        ("message", ctypes.c_char * 512),
    ]


class _QmcpackCEstimate(ctypes.Structure):
    _fields_ = [
        ("mean", ctypes.c_double),
        ("standard_error", ctypes.c_double),
        ("naive_standard_error", ctypes.c_double),
        ("local_energy_variance", ctypes.c_double),
        ("effective_samples", ctypes.c_ulonglong),
        ("blocks", ctypes.c_size_t),
        ("discarded", ctypes.c_size_t),
        ("sections", ctypes.c_size_t),
        ("plateau_level", ctypes.c_size_t),
        ("plateau_blocks", ctypes.c_size_t),
        ("plateau", ctypes.c_int),
    ]


@dataclass(frozen=True)
class QmcEstimate:
    energy: float
    uncertainty: float
    samples: int
    energy_unit: str
    naive_standard_error: float
    local_energy_variance: float
    blocks: int
    discarded: int
    sections: int
    plateau_level: int
    plateau_blocks: int
    plateau: bool


def _bind_lib(lib_path: str | Path) -> ctypes.CDLL:
    lib = ctypes.CDLL(str(lib_path))
    lib.qmcpackc_abi_version.restype = ctypes.c_int
    lib.qmcpackc_version.restype = ctypes.c_char_p
    lib.qmcpackc_last_error.restype = ctypes.c_char_p
    lib.qmcpackc_session_create_from_config.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    lib.qmcpackc_session_create_from_config.restype = ctypes.c_void_p
    lib.qmcpackc_session_destroy.argtypes = [ctypes.c_void_p]
    lib.qmcpackc_session_destroy.restype = None
    lib.qmcpackc_session_last_error.argtypes = [ctypes.c_void_p]
    lib.qmcpackc_session_last_error.restype = ctypes.c_char_p
    lib.qmcpackc_session_warning.argtypes = [ctypes.c_void_p]
    lib.qmcpackc_session_warning.restype = ctypes.c_char_p
    lib.qmcpackc_session_run_directory.argtypes = [ctypes.c_void_p]
    lib.qmcpackc_session_run_directory.restype = ctypes.c_char_p
    lib.qmcpackc_potential_result_size_for_force_input.argtypes = [
        ctypes.c_void_p,
        ctypes.c_size_t,
    ]
    lib.qmcpackc_potential_result_size_for_force_input.restype = ctypes.c_size_t
    lib.qmcpackc_session_calculate_result.argtypes = [
        ctypes.c_void_p,
        ctypes.c_void_p,
        ctypes.c_size_t,
        ctypes.c_void_p,
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.qmcpackc_session_calculate_result.restype = _QmcpackCResult
    lib.qmcpackc_session_last_estimate.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(_QmcpackCEstimate),
    ]
    lib.qmcpackc_session_last_estimate.restype = ctypes.c_int
    return lib


class QmcpackCSession:
    """Managed libqmcpackc.so session accepting geometry ForceInput calls."""

    def __init__(
        self,
        lib_path: str | Path,
        schema_dir: str | Path,
        *,
        system_template_path: str | Path,
        section_template_path: str | Path,
        command: Sequence[str] = (),
        method: str = "dmc",
        walkers: int = 256,
        time_step: float = 0.01,
        blocks_per_section: int = 80,
        steps_per_block: int = 25,
        target_energy_uncertainty: float = 0.0,
        max_blocks: int = 0,
        equilibration_blocks: int = 0,
        energy_unit: str = "hartree",
        work_dir: str | Path = "",
        orbital_file_template: str = "",
    ) -> None:
        self._lib = _bind_lib(lib_path)
        schema_dir = Path(schema_dir)
        self._pot_schema = capnp.load(
            str(schema_dir / "potential.capnp"), imports=[str(schema_dir)]
        )
        cfg = self._pot_schema.PotentialConfig.new_message()
        q = cfg.init("qmcpack")
        q.systemTemplatePath = str(system_template_path)
        q.sectionTemplatePath = str(section_template_path)
        q.method = method
        q.walkers = int(walkers)
        q.timeStep = float(time_step)
        q.blocksPerSection = int(blocks_per_section)
        q.stepsPerBlock = int(steps_per_block)
        q.targetEnergyUncertainty = float(target_energy_uncertainty)
        q.maxBlocks = int(max_blocks)
        q.equilibrationBlocks = int(equilibration_blocks)
        q.energyUnit = energy_unit
        if work_dir:
            q.workDir = str(work_dir)
        if orbital_file_template:
            q.orbitalFileTemplate = orbital_file_template
        if command:
            cmd = q.init("command", len(command))
            for idx, arg in enumerate(command):
                cmd[idx] = str(arg)
        raw = cfg.to_bytes()
        buf = ctypes.create_string_buffer(raw, len(raw))
        handle = self._lib.qmcpackc_session_create_from_config(
            ctypes.byref(buf), len(raw)
        )
        if not handle:
            err = self._lib.qmcpackc_last_error().decode("utf-8", "replace")
            raise RuntimeError(f"qmcpackc_session_create_from_config failed: {err}")
        self._handle = ctypes.c_void_p(handle)

    @property
    def warning(self) -> str:
        return self._lib.qmcpackc_session_warning(self._handle).decode("utf-8", "replace")

    @property
    def run_directory(self) -> str:
        return self._lib.qmcpackc_session_run_directory(self._handle).decode("utf-8", "replace")

    def calculate(
        self,
        positions_flat: Sequence[float],
        atomic_numbers: Sequence[int],
        *,
        length_unit: str = "bohr",
        energy_unit: str = "hartree",
        orbital_key: int | None = None,
        box_flat: Sequence[float] | None = None,
    ) -> QmcEstimate:
        fi = self._pot_schema.ForceInput.new_message()
        pos = fi.init("pos", len(positions_flat))
        for i, v in enumerate(positions_flat):
            pos[i] = float(v)
        nums = fi.init("atmnrs", len(atomic_numbers))
        for i, z in enumerate(atomic_numbers):
            nums[i] = int(z)
        if box_flat is not None:
            b = fi.init("box", len(box_flat))
            for i, v in enumerate(box_flat):
                b[i] = float(v)
        fi.lengthUnit = length_unit
        fi.energyUnit = energy_unit
        if orbital_key is not None:
            fi.hasOrbitalKey = True
            fi.orbitalKey = int(orbital_key)
        in_raw = fi.to_bytes()
        in_buf = ctypes.create_string_buffer(in_raw, len(in_raw))
        cap = self._lib.qmcpackc_potential_result_size_for_force_input(
            ctypes.byref(in_buf), len(in_raw)
        )
        if cap == 0:
            raise RuntimeError("Invalid ForceInput message for qmcpackc")
        out_buf = ctypes.create_string_buffer(cap)
        out_size = ctypes.c_size_t(0)
        res = self._lib.qmcpackc_session_calculate_result(
            self._handle,
            ctypes.byref(in_buf),
            len(in_raw),
            ctypes.byref(out_buf),
            cap,
            ctypes.byref(out_size),
        )
        if res.ok != 1:
            detail = self._lib.qmcpackc_session_last_error(self._handle).decode(
                "utf-8", "replace"
            )
            raise RuntimeError(f"qmcpackc calculate failed: {detail}")
        with self._pot_schema.PotentialResult.from_bytes(
            out_buf.raw[: out_size.value]
        ) as pr:
            energy = float(pr.energy)
            unc = float(pr.energyUncertainty)
            samples = int(pr.energySamples)
        est = _QmcpackCEstimate()
        rc = self._lib.qmcpackc_session_last_estimate(self._handle, ctypes.byref(est))
        if rc != 0:
            raise RuntimeError("qmcpackc_session_last_estimate returned no estimate")
        return QmcEstimate(
            energy=energy,
            uncertainty=unc,
            samples=samples,
            energy_unit=energy_unit,
            naive_standard_error=float(est.naive_standard_error),
            local_energy_variance=float(est.local_energy_variance),
            blocks=int(est.blocks),
            discarded=int(est.discarded),
            sections=int(est.sections),
            plateau_level=int(est.plateau_level),
            plateau_blocks=int(est.plateau_blocks),
            plateau=bool(est.plateau),
        )

    def close(self) -> None:
        if getattr(self, "_handle", None):
            self._lib.qmcpackc_session_destroy(self._handle)
            self._handle = None

    def __enter__(self) -> QmcpackCSession:
        return self

    def __exit__(self, *_exc) -> None:
        self.close()

    def __del__(self) -> None:
        self.close()
