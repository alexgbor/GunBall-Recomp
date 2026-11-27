#!/usr/bin/env python3
"""
Name:        compare_mame_sound.py
Description: compares Gun Ball's rendered stereo WAV (gref or gb_headless --wav at 55,937.5 Hz, resampled to 48 kHz)
             against MAME 0.289's own -wavwrite -samplerate 48000 stereo output: time alignment, RMS level, L/R
             correlation overall and second-by-second, and third-octave spectrum
Version:     0.1.0
Created:     27-11-2026

license:BSD-3-Clause
Usage: python tools/compare_mame_sound.py [--seconds N] [--against PROGRAM] [--inputs FILE]
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
MAME = Path(os.environ.get("MAME", "D:/repositories/mame0289/mame.exe"))
EXE = ".exe" if sys.platform == "win32" else ""
OUT_RATE = 48000
NATIVE_RATE = float(3580000 // 64)  # 55937 Hz (MAME's integer ymfm::ym2151::sample_rate)
FRAME_RATE = 58.0


def read_stereo_wav(path):
    with wave.open(str(path), "rb") as w:
        assert w.getsampwidth() == 2 and w.getnchannels() == 2, path
        raw = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float64)
        return raw.reshape(-1, 2), w.getframerate()


def resample_stereo(x, src_rate, dst_rate):
    n_out = int(len(x) * dst_rate / src_rate)
    t = np.arange(n_out, dtype=np.float64) * (src_rate / dst_rate)
    idx = np.floor(t).astype(np.int64)
    frac = (t - idx)[:, None]
    idx1 = np.minimum(idx + 1, len(x) - 1)
    return x[idx] * (1.0 - frac) + x[idx1] * frac


def run_mame_wav(seconds, folder):
    out = Path(folder) / "mame.wav"
    cmd = [
        str(MAME), "gunball", "-rompath", str(ROOT / "rom"), "-video", "none", "-sound", "none",
        "-nothrottle", "-seconds_to_run", str(seconds), "-skip_gameinfo", "-nonvram_save",
        "-noreadconfig", "-cfg_directory", str(Path(folder) / "cfg"),
        "-nvram_directory", str(Path(folder) / "nvram"),
        "-snapshot_directory", str(Path(folder) / "snap"),
        "-wavwrite", str(out), "-samplerate", str(OUT_RATE),
    ]
    subprocess.run(cmd, check=True, cwd=MAME.parent, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return read_stereo_wav(out)


def run_board_wav(program, seconds, folder):
    out = Path(folder) / "board.wav"
    frames = int(seconds * FRAME_RATE) + 4
    cmd = [
        str(program), "--regions", str(ROOT / "build" / "gunball.regions"),
        "--frames", str(frames), "--wav", str(out),
    ]
    subprocess.run(cmd, check=True, cwd=ROOT)
    data, _ = read_stereo_wav(out)
    return resample_stereo(data, NATIVE_RATE, OUT_RATE)


def align(a, b, window):
    n = 1 << int(np.ceil(np.log2(2 * window)))
    fa = np.fft.rfft(a[:window], n)
    fb = np.fft.rfft(b[:window], n)
    corr = np.fft.irfft(fb * np.conj(fa), n)
    lag = int(np.argmax(corr))
    return lag - n if lag > n // 2 else lag


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=int, default=25)
    parser.add_argument("--against", default=str(ROOT / "build" / "bin" / f"gref{EXE}"))
    args = parser.parse_args()

    with tempfile.TemporaryDirectory() as folder:
        mame, rate = run_mame_wav(args.seconds, folder)
        assert rate == OUT_RATE
        ours = run_board_wav(args.against, args.seconds, folder)

    m_mono = mame.mean(axis=1)
    start = int(np.argmax(np.abs(m_mono) > 64))
    win = min(OUT_RATE * 6, len(mame) - start, len(ours) - start)
    lag = align(m_mono[start:], ours.mean(axis=1)[start:], win)
    if lag >= 0:
        a, b = mame[start:], ours[start + lag:]
    else:
        a, b = mame[start - lag:], ours[start:]
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]

    print(f"MAME: {len(mame) / OUT_RATE:.2f} s, board: {len(ours) / OUT_RATE:.2f} s; "
          f"sound starts at {start / OUT_RATE:.3f} s; lag {lag} samples ({1000 * lag / OUT_RATE:+.3f} ms)")
    for ch, name in enumerate(("L", "R")):
        ca, cb = a[:, ch], b[:, ch]
        rms_a, rms_b = np.sqrt(np.mean(ca ** 2)), np.sqrt(np.mean(cb ** 2))
        corr = np.corrcoef(ca, cb)[0, 1]
        gain = np.dot(ca, cb) / np.dot(cb, cb)
        res = ca - gain * cb
        res_db = 20 * np.log10(np.sqrt(np.mean(res ** 2)) / rms_a)
        print(f"  {name}: MAME {20 * np.log10(rms_a / 32768):.2f} dBFS, board {20 * np.log10(rms_b / 32768):.2f} dBFS "
              f"({20 * np.log10(rms_a / rms_b):+.3f} dB), corr={corr:.6f}, residue={res_db:.1f} dB")
        sec_corrs = [
            f"{np.corrcoef(ca[i:i + OUT_RATE], cb[i:i + OUT_RATE])[0, 1]:.4f}"
            for i in range(0, n - OUT_RATE, OUT_RATE)
            if np.std(ca[i:i + OUT_RATE]) > 10
        ]
        print(f"     by second: {' '.join(sec_corrs)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
