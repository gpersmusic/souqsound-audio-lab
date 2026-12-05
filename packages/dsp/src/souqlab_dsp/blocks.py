"""Helpers for streaming over a signal in groups of 100 ms sub-blocks."""

from __future__ import annotations

from collections.abc import Iterator

import numpy as np

SUBBLOCKS_PER_GROUP = 600  # 60 s of audio per step


def iter_subblock_groups(bounds: np.ndarray) -> Iterator[tuple[int, int]]:
    """Yield (first_subblock, last_subblock_exclusive) index ranges."""
    n_sub = len(bounds) - 1
    for g in range(0, max(n_sub, 0), SUBBLOCKS_PER_GROUP):
        yield g, min(g + SUBBLOCKS_PER_GROUP, n_sub)


def reduce_subblocks(x: np.ndarray, bounds: np.ndarray, g0: int, g1: int) -> np.ndarray:
    """Sum of `x` (already restricted to bounds[g0]:bounds[g1]) per sub-block."""
    local = (bounds[g0:g1] - bounds[g0]).astype(np.int64)
    return np.add.reduceat(x, local, axis=0)
