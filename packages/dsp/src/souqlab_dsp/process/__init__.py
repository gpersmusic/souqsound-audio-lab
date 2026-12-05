"""Audio processing: the modules a correction or mastering chain is built from.

Every processor is a pure function `(samples, sample_rate, **params) -> samples`
working on float64 arrays shaped (frames, channels). None of them clips or
normalises behind the user's back, and each has a neutral setting whose output
equals the input (tested as a null test).
"""

from .chain import (  # noqa: F401
    MODULE_TYPES,
    ChainError,
    chain_hash,
    module_catalog,
    normalize_chain,
    render_chain,
)
