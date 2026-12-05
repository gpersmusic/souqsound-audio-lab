"""Room calibration: measure the room at the listening position and build a
monitoring correction.

Measurement follows the exponential sine sweep method (Farina, 2000): a known
sweep is played on the left speaker, then on the right one, and recorded with a
measurement microphone at the listening position. Dividing the recording's
spectrum by the sweep's gives the impulse response of each speaker in the
room, from which we read:

* the frequency response at the listening position (fractional-octave smoothed),
* the room resonances (modes) and the deep dips below 300 Hz,
* the decay time per octave (T20 from Schroeder backward integration).

The correction only ever *cuts* peaks: boosting a dip caused by a cancellation
spends amplifier power and does not fill it. Filters are RBJ peaking
biquads, the same ones Web Audio's BiquadFilterNode and Equalizer APO use, so a
correction sounds the same in the Lab's player and in a system-wide EQ.

The correction is for monitoring only: it is never applied to a render, a
master or an export.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np
from scipy import optimize, signal

from .process.filters import peaking_sos, response_db

FS = 48_000
SWEEP_F1 = 20.0
SWEEP_F2 = 20_000.0
SWEEP_SECONDS = 8.0
LEAD_SECONDS = 1.0
GAP_SECONDS = 4.0
TAIL_SECONDS = 4.0
SWEEP_PEAK = 10 ** (-12 / 20)  # -12 dBFS: safe for tweeters at a normal monitoring level
R_OFFSET_SECONDS = SWEEP_SECONDS + GAP_SECONDS  # the right sweep starts this long after the left one

CORRECTION_BAND = (20.0, 300.0)
MAX_FILTERS = 8
MAX_CUT_DB = 12.0
PEAK_THRESHOLD_DB = 2.0
IR_MAX_SECONDS = 6.0  # files shorter than this are read as an impulse response, not a sweep recording
OCTAVE_BANDS = (63, 125, 250, 500, 1000, 2000, 4000)


class RoomError(ValueError):
    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


# --------------------------------------------------------------------- sweep
def _one_sweep(fs: int = FS) -> np.ndarray:
    n = int(round(SWEEP_SECONDS * fs))
    t = np.arange(n) / fs
    rate = SWEEP_SECONDS / math.log(SWEEP_F2 / SWEEP_F1)
    x = np.sin(2 * math.pi * SWEEP_F1 * rate * (np.exp(t / rate) - 1.0))
    # short fades so the sweep starts and stops without a click
    fi, fo = int(0.02 * fs), int(0.005 * fs)
    x[:fi] *= 0.5 - 0.5 * np.cos(np.linspace(0, math.pi, fi))
    x[-fo:] *= 0.5 + 0.5 * np.cos(np.linspace(0, math.pi, fo))
    return SWEEP_PEAK * x


def sweep_signal(fs: int = FS) -> np.ndarray:
    """The stereo measurement file, shape (frames, 2): left sweep, silence, right sweep."""
    s = _one_sweep(fs)
    lead, gap, tail = (int(round(v * fs)) for v in (LEAD_SECONDS, GAP_SECONDS, TAIL_SECONDS))
    n = lead + 2 * len(s) + gap + tail
    out = np.zeros((n, 2))
    out[lead:lead + len(s), 0] = s
    r0 = lead + len(s) + gap
    out[r0:r0 + len(s), 1] = s
    return out


def _reference(fs: int) -> np.ndarray:
    """The left channel of the measurement file: the sweep the recording is divided by."""
    return sweep_signal(fs)[:, 0]


# ------------------------------------------------------------- deconvolution
def deconvolve(recording: np.ndarray, fs: int) -> np.ndarray:
    """Impulse response of `recording` against the left sweep (circular, length n).

    Index k holds the response delayed by k samples; negative delays (the
    recording started after the file) wrap to the end of the array.
    """
    x = _reference(fs)
    n = 1 << int(math.ceil(math.log2(len(recording) + len(x))))
    X = np.fft.rfft(x, n)
    Y = np.fft.rfft(recording, n)
    f = np.fft.rfftfreq(n, 1 / fs)
    mag2 = np.abs(X) ** 2
    # regularise outside the swept band so noise there is not amplified
    in_band = (f >= SWEEP_F1) & (f <= SWEEP_F2 * 0.98)
    eps = np.where(in_band, 1e-6, 1e2) * mag2.max()
    return np.fft.irfft(Y * np.conj(X) / (mag2 + eps), n)


@dataclass
class Measurement:
    fs: int
    channels: dict[str, np.ndarray]  # "L"/"R" (or "M" for a single impulse response) -> IR starting 5 ms before its peak
    snr_db: dict[str, float]
    warnings: list[str]
    mode: str  # "sweep" or "impulse"


def _crop(h: np.ndarray, peak: int, fs: int, seconds: float) -> np.ndarray:
    pre = int(0.005 * fs)
    idx = (np.arange(-pre, int(seconds * fs)) + peak) % len(h)
    return h[idx]


def _noise_rms(h: np.ndarray, start: int, stop: int) -> float:
    idx = np.arange(start, stop) % len(h)
    return float(np.sqrt(np.mean(h[idx] ** 2)) + 1e-30)


def measure(samples: np.ndarray, sample_rate: int) -> Measurement:
    """Turn an uploaded file into impulse responses.

    `samples` is (frames, channels). A microphone recording of the sweep file
    gives a left and a right response; a short file is read as an impulse
    response exported from another tool (REW, Room EQ Wizard, ...).
    """
    x = np.asarray(samples, dtype=np.float64)
    if x.ndim == 2:
        x = x.mean(axis=1)
    if sample_rate != FS:
        g = math.gcd(FS, int(sample_rate))
        x = signal.resample_poly(x, FS // g, int(sample_rate) // g)
    fs = FS
    warnings: list[str] = []
    peak_in = float(np.max(np.abs(x))) if len(x) else 0.0
    if peak_in == 0.0 or not np.isfinite(peak_in):
        raise RoomError("silent", "The file is silent.")

    if len(x) / fs < IR_MAX_SECONDS:
        p = int(np.argmax(np.abs(x)))
        ir = _crop(np.concatenate([x, np.zeros(fs)]), p, fs, min(2.0, len(x) / fs))
        tail = x[p + int(0.8 * (len(x) - p)):]
        snr = 20 * math.log10(peak_in / (np.sqrt(np.mean(tail ** 2)) + 1e-30)) if len(tail) > fs // 20 else 60.0
        return Measurement(fs, {"M": ir}, {"M": round(snr, 1)}, warnings, "impulse")

    if peak_in >= 0.999:
        warnings.append("clipping")
    elif peak_in < 10 ** (-40 / 20):
        warnings.append("low_level")
    sweep_len = int(SWEEP_SECONDS * fs)
    if len(x) < sweep_len:
        raise RoomError("too_short", "The recording is shorter than one sweep: record the whole measurement file.")

    h = deconvolve(x, fs)
    n = len(h)
    off = int(round(R_OFFSET_SECONDS * fs))
    p1 = int(np.argmax(np.abs(h)))
    # the other speaker's response sits exactly one sweep + gap away, earlier or later
    win = int(0.05 * fs)
    cands = []
    for sign in (1, -1):
        c = (p1 + sign * off) % n
        idx = (np.arange(-win, win) + c) % n
        k = int(idx[np.argmax(np.abs(h[idx]))])
        cands.append((abs(h[k]), sign, k))
    amp2, sign, p2 = max(cands)
    # noise floor: 2.5-4 s after the strongest response, clear of its tail and of the
    # other speaker's distortion products (they come at most 1.9 s before its response)
    noise = _noise_rms(h, p1 + int(2.5 * fs), p1 + int(4.0 * fs))
    # and just before it (after the 2nd-harmonic product at -0.8 s): a true impulse response is silent there,
    # while a song or a tone spreads its energy on both sides of the peak
    noise = max(noise, _noise_rms(h, p1 - int(0.5 * fs), p1 - int(0.05 * fs)))
    snr1 = 20 * math.log10(abs(h[p1]) / noise)
    if snr1 < 20:
        raise RoomError("no_sweep", "No measurement sweep was found in this recording. Play the Souqsound sweep file "
                        "and record all of it with the microphone at your listening position.")
    snr2 = 20 * math.log10(amp2 / noise)
    channels: dict[str, np.ndarray] = {}
    snrs: dict[str, float] = {}
    ir_len = min(GAP_SECONDS - 0.5, 2.0)
    if snr2 >= 20:
        left, right = (p1, p2) if sign == 1 else (p2, p1)
        channels["L"] = _crop(h, left, fs, ir_len)
        channels["R"] = _crop(h, right, fs, ir_len)
        sl, sr_ = (snr1, snr2) if sign == 1 else (snr2, snr1)
        snrs = {"L": round(sl, 1), "R": round(sr_, 1)}
    else:
        warnings.append("one_speaker")
        channels["M"] = _crop(h, p1, fs, ir_len)
        snrs = {"M": round(snr1, 1)}
    if min(snrs.values()) < 40:
        warnings.append("noisy")
    return Measurement(fs, channels, snrs, warnings, "sweep")


# ------------------------------------------------------------------ response
def log_grid(f_lo: float = 20.0, f_hi: float = 20_000.0, per_octave: int = 48) -> np.ndarray:
    n = int(round(math.log2(f_hi / f_lo) * per_octave)) + 1
    return f_lo * 2.0 ** (np.arange(n) / per_octave)


def frequency_response(ir: np.ndarray, fs: int, window_s: float = 0.5) -> tuple[np.ndarray, np.ndarray]:
    """Power spectrum of the windowed response: (freqs, power). 0.5 s resolves 2 Hz, enough for room modes."""
    pre = int(0.005 * fs)
    m = min(len(ir), pre + int(window_s * fs))
    h = ir[:m].copy()
    rise = np.sin(np.linspace(0, math.pi / 2, pre)) ** 2
    h[:pre] *= rise
    fall = int(min(0.1 * fs, m - pre))
    h[m - fall:] *= np.cos(np.linspace(0, math.pi / 2, fall)) ** 2
    n = 1 << 17
    spec = np.abs(np.fft.rfft(h, n)) ** 2
    return np.fft.rfftfreq(n, 1 / fs), spec


def smooth(freqs: np.ndarray, power: np.ndarray, grid: np.ndarray, fraction: int) -> np.ndarray:
    """Fractional-octave smoothing (power average over 1/fraction octave), returned in dB on `grid`."""
    c = np.concatenate([[0.0], np.cumsum(power)])
    half = 2.0 ** (1.0 / (2 * fraction))
    lo = np.searchsorted(freqs, grid / half)
    hi = np.searchsorted(freqs, grid * half)
    hi = np.maximum(hi, lo + 1)
    mean = (c[hi] - c[lo]) / (hi - lo)
    return 10 * np.log10(np.maximum(mean, 1e-30))


def _reference_level(grid: np.ndarray, db: np.ndarray) -> float:
    """Level the response is judged against: the mean of 300 Hz to 3 kHz."""
    m = (grid >= 300) & (grid <= 3000)
    return float(np.mean(db[m]))


# ---------------------------------------------------------------- features
def _features(grid: np.ndarray, rel: np.ndarray) -> tuple[list[dict], list[dict]]:
    """Resonances (peaks) and dips below 300 Hz, from a 1/24-octave response relative to the reference."""
    band = (grid >= CORRECTION_BAND[0]) & (grid <= CORRECTION_BAND[1])
    g, r = grid[band], rel[band]
    peaks, pp = signal.find_peaks(r, prominence=3.0)
    res = []
    for i, prom in zip(peaks, pp["prominences"]):
        if r[i] < PEAK_THRESHOLD_DB:
            continue
        half = r[i] - 3.0
        lo = i
        while lo > 0 and r[lo] > half:
            lo -= 1
        hi = i
        while hi < len(r) - 1 and r[hi] > half:
            hi += 1
        q = float(g[i] / max(g[hi] - g[lo], 1e-6))
        res.append({"freq_hz": round(float(g[i]), 1), "level_db": round(float(r[i]), 1),
                    "prominence_db": round(float(prom), 1), "q": round(q, 1)})
    dips_i, dp = signal.find_peaks(-r, prominence=6.0)
    dips = [{"freq_hz": round(float(g[i]), 1), "level_db": round(float(r[i]), 1), "depth_db": round(float(p), 1)}
            for i, p in zip(dips_i, dp["prominences"]) if r[i] <= -6.0]
    res.sort(key=lambda d: -d["level_db"])
    dips.sort(key=lambda d: d["level_db"])
    return res, dips


def design_correction(grid: np.ndarray, rel: np.ndarray, fs: int = FS) -> list[dict]:
    """Peaking cuts that bring the peaks below 300 Hz down to the reference level. Never boosts."""
    band = (grid >= CORRECTION_BAND[0]) & (grid <= CORRECTION_BAND[1])
    g, target = grid[band], rel[band]
    filters: list[list[float]] = []  # [freq, gain, q]

    def total(params: list[list[float]]) -> np.ndarray:
        out = target.copy()
        for f0, gain, q in params:
            out += response_db(peaking_sos(f0, gain, q, fs), g, fs)
        return out

    for _ in range(MAX_FILTERS):
        r = total(filters)
        i = int(np.argmax(r))
        if r[i] < PEAK_THRESHOLD_DB:
            break
        half = r[i] / 2.0
        lo = i
        while lo > 0 and r[lo] > half:
            lo -= 1
        hi = i
        while hi < len(r) - 1 and r[hi] > half:
            hi += 1
        q = float(np.clip(g[i] / max(g[hi] - g[lo], 1e-6), 1.0, 15.0))
        filters.append([float(g[i]), -float(min(r[i], MAX_CUT_DB)), q])
    if not filters:
        return []

    x0 = np.array([[math.log(f), gn, math.log(q)] for f, gn, q in filters]).ravel()
    lo_b, hi_b = [], []
    for f, _, _ in filters:
        lo_b += [math.log(f * 0.9), -MAX_CUT_DB, math.log(0.7)]
        hi_b += [math.log(f * 1.1), 0.0, math.log(20.0)]

    def unpack(v):
        return [[math.exp(v[3 * k]), v[3 * k + 1], math.exp(v[3 * k + 2])] for k in range(len(filters))]

    def resid(v):
        r = total(unpack(v))
        return np.where(r > 0, r, 0.3 * r)  # flatten the peaks; digging below the reference counts less

    fit = optimize.least_squares(resid, np.clip(x0, lo_b, hi_b), bounds=(lo_b, hi_b), max_nfev=400)
    out = []
    for f0, gain, q in unpack(fit.x):
        if gain <= -0.5:  # a filter the fit shrank to nothing is dropped
            out.append({"type": "peaking", "freq_hz": round(f0, 1), "gain_db": round(gain, 1), "q": round(q, 2)})
    return sorted(out, key=lambda d: d["freq_hz"])


def filters_db(filters: list[dict], grid: np.ndarray, fs: int = FS) -> np.ndarray:
    out = np.zeros(len(grid))
    for f in filters:
        out += response_db(peaking_sos(f["freq_hz"], f["gain_db"], f["q"], fs), grid, fs)
    return out


# ------------------------------------------------------------------- decay
def decay_times(ir: np.ndarray, fs: int) -> dict[str, float | None]:
    """T20 per octave band (seconds, extrapolated to 60 dB) from Schroeder backward integration."""
    out: dict[str, float | None] = {}
    pre = int(0.005 * fs)
    for fc in OCTAVE_BANDS:
        sos = signal.butter(3, [fc / math.sqrt(2), fc * math.sqrt(2)], btype="bandpass", fs=fs, output="sos")
        y = signal.sosfiltfilt(sos, ir)[pre:]
        e = y ** 2
        # noise floor from the last 20 %, and integration stops where the envelope reaches it
        floor = float(np.mean(e[int(0.8 * len(e)):])) + 1e-30
        k = max(int(0.01 * fs), 1)
        env = np.convolve(e, np.ones(k) / k, mode="same")
        above = np.nonzero(env > floor * 10 ** (10 / 10))[0]
        if len(above) == 0:
            out[str(fc)] = None
            continue
        stop = int(above[-1])
        sch = np.cumsum((e[:stop] - floor)[::-1])[::-1]
        if sch[0] <= 0:
            out[str(fc)] = None
            continue
        db = 10 * np.log10(np.maximum(sch / sch[0], 1e-30))
        i5 = np.nonzero(db <= -5)[0]
        i25 = np.nonzero(db <= -25)[0]
        if len(i5) == 0 or len(i25) == 0 or i25[0] - i5[0] < int(0.005 * fs):
            out[str(fc)] = None
            continue
        t = np.arange(i5[0], i25[0]) / fs
        slope = np.polyfit(t, db[i5[0]:i25[0]], 1)[0]
        out[str(fc)] = round(float(-60.0 / slope), 3) if slope < 0 else None
    return out


# -------------------------------------------------------------------- report
def analyse(samples: np.ndarray, sample_rate: int) -> dict:
    """Full room report and monitoring correction for an uploaded measurement."""
    m = measure(samples, sample_rate)
    grid = log_grid(20, 20_000, 24)
    fine = log_grid(*CORRECTION_BAND, 96)
    channels = {}
    for name, ir in m.channels.items():
        f, p = frequency_response(ir, m.fs)
        display = smooth(f, p, grid, 6)
        ref = _reference_level(grid, display)
        lf = smooth(f, p, fine, 24) - ref
        resonances, dips = _features(fine, lf)
        filters = design_correction(fine, lf, m.fs)
        before = display - ref
        after = before + filters_db(filters, grid, m.fs)
        band = (grid >= CORRECTION_BAND[0]) & (grid <= CORRECTION_BAND[1])
        lf_after = lf + filters_db(filters, fine, m.fs)
        channels[name] = {
            "snr_db": m.snr_db[name],
            "response_db": [round(float(v), 1) for v in before],
            "corrected_db": [round(float(v), 1) for v in after],
            "resonances": resonances[:12],
            "dips": dips[:8],
            "filters": filters,
            "decay_s": decay_times(ir, m.fs),
            "stats": {
                "max_peak_db": round(float(lf.max()), 1),
                "max_peak_after_db": round(float(lf_after.max()), 1),
                "spread_db": round(float(np.std(before[band])), 1),
                "spread_after_db": round(float(np.std(after[band])), 1),
            },
        }
    return {
        "mode": m.mode,
        "sample_rate": m.fs,
        "freqs_hz": [round(float(v), 1) for v in grid],
        "band_hz": list(CORRECTION_BAND),
        "reference": "mean level 300 Hz to 3 kHz = 0 dB",
        "smoothing": "1/6 octave (display), 1/24 octave below 300 Hz (resonances and correction)",
        "warnings": m.warnings,
        "channels": channels,
    }


def equalizer_apo(filters_by_channel: dict[str, list[dict]]) -> str:
    """Equalizer APO / Peace configuration text for a system-wide monitoring correction."""
    lines = ["# Souqsound Audio Lab - room correction (monitoring only)", "Preamp: 0 dB"]
    names = {"L": "L", "R": "R"}
    for ch, filters in filters_by_channel.items():
        if ch in names:
            lines.append(f"Channel: {names[ch]}")
        n = 1
        for f in filters:
            lines.append(f"Filter {n}: ON PK Fc {f['freq_hz']:g} Hz Gain {f['gain_db']:.1f} dB Q {f['q']:.2f}")
            n += 1
    if any(ch in names for ch in filters_by_channel):
        lines.append("Channel: all")
    return "\n".join(lines) + "\n"
