#!/usr/bin/env python3
"""
Compare the stats file of a WebAssembly run with that of a native run.

The two builds differ in compiler (flang and gfortran) and in math library, so the
numbers agree to a tolerance and not bit for bit. Each floating-point dataset is
compared as the largest difference over the largest magnitude of the reference.

Run the native side with `run.fft_plan=estimate`, the plan the WebAssembly build takes:
the plan sets the order of the transform's arithmetic.

Usage: `compare_native.py <native.stats.h5> <wasm.stats.h5> [--rtol 1e-4]`
"""

from __future__ import annotations

import argparse
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Self

import h5py
import numpy as np

# Wall-clock and machine records, and the FFT plan a machine chose.
SKIP_PREFIXES = ("meta/", "timing/", "params/run/fft_plan", "setup/fft_plan")
# A dataset no larger than this is rounding noise, the bunching of a quiet start for one.
NOISE_FLOOR = 1e-15
# The phase of a bunching factor means nothing where the factor is noise.
PHASE_OF = {"beam/slice/bunching_phase": "beam/slice/bunching"}


@dataclass
class Difference:
    """
    How one dataset of the two files differs.

    Attributes
    ----------
    name : str
        Path of the dataset.
    relative : float
        Largest absolute difference over the largest magnitude of the reference.
        Infinite when the shapes differ or the dataset is missing.
    note : str
        What was wrong, when the values could not be compared.
    """

    name: str
    relative: float
    note: str = ""

    @classmethod
    def from_arrays(
        cls,
        name: str,
        ref: np.ndarray,
        new: np.ndarray,
        mask: np.ndarray | None = None,
    ) -> Self:
        if ref.shape != new.shape:
            return cls(name, np.inf, f"shape {ref.shape} against {new.shape}")
        if np.issubdtype(ref.dtype, np.floating) or np.issubdtype(
            ref.dtype, np.complexfloating
        ):
            finite = np.isfinite(ref)
            if not np.array_equal(finite, np.isfinite(new)):
                return cls(name, np.inf, "non-finite values in different places")
            if mask is not None:
                finite &= mask
            scale = float(np.max(np.abs(ref[finite]), initial=0.0))
            diff = float(np.max(np.abs(ref[finite] - new[finite]), initial=0.0))
            if scale <= NOISE_FLOOR:
                return cls(name, 0.0, "rounding noise" if diff > 0 else "")
            return cls(name, diff / scale)
        if not np.array_equal(ref, new):
            return cls(name, np.inf, "values differ")
        return cls(name, 0.0)


def datasets(file: h5py.File) -> dict[str, h5py.Dataset]:
    found: dict[str, h5py.Dataset] = {}

    def visit(name: str, obj: h5py.Group | h5py.Dataset) -> None:
        if isinstance(obj, h5py.Dataset) and not name.startswith(SKIP_PREFIXES):
            found[name] = obj

    file.visititems(visit)
    return found


def compare(native: Path, wasm: Path) -> list[Difference]:
    """
    Compare every dataset the two stats files hold.

    Parameters
    ----------
    native : Path
        The reference stats file.
    wasm : Path
        The stats file under test.

    Returns
    -------
    list[Difference]
        One entry a dataset, the worst first.
    """
    with h5py.File(native) as ref_file, h5py.File(wasm) as new_file:
        ref, new = datasets(ref_file), datasets(new_file)
        found = [
            Difference(name, np.inf, "missing from one file")
            for name in sorted(ref.keys() ^ new.keys())
        ]
        for name in sorted(ref.keys() & new.keys()):
            mask = None
            if name in PHASE_OF and PHASE_OF[name] in ref:
                mask = np.abs(ref[PHASE_OF[name]][()]) > NOISE_FLOOR
            found.append(
                Difference.from_arrays(name, ref[name][()], new[name][()], mask)
            )
    return sorted(found, key=lambda d: -d.relative)


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("native", type=Path)
    parser.add_argument("wasm", type=Path)
    parser.add_argument("--rtol", type=float, default=1e-4)
    parser.add_argument("--show", type=int, default=5, help="Worst datasets to list")
    args = parser.parse_args()

    found = compare(args.native, args.wasm)
    failed = [d for d in found if not d.relative <= args.rtol]
    for diff in found[: max(args.show, len(failed))]:
        print(f"  {diff.relative:10.3e}  {diff.name}  {diff.note}")
    verdict = "FAIL" if failed else "ok"
    print(
        f"{verdict}: {len(found)} datasets, {len(failed)} above rtol {args.rtol:g}, "
        f"worst {found[0].relative:.3e}"
    )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
