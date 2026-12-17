# Feature pipeline. The C++ code on the Spresense must do exactly this.
import numpy as np
from scipy.signal import firwin
FS_IN, DEC, FS = 48000, 3, 16000
FIR = firwin(63, 7000, fs=FS_IN).astype(np.float32)         # anti-alias lowpass for 48k -> 16k
NFFT, HOP, NMEL, FMIN, FMAX = 512, 320, 40, 80.0, 8000.0
WIN_SAMPLES = 16000                                           # 1 s
NFRAMES = 1 + (WIN_SAMPLES - NFFT) // HOP                     # 49
HANN = (0.5 - 0.5*np.cos(2*np.pi*np.arange(NFFT)/NFFT)).astype(np.float32)
LOG_EPS = 1e-7
def _mel(f): return 2595.0*np.log10(1.0 + f/700.0)
def _imel(m): return 700.0*(10**(m/2595.0) - 1.0)
def mel_matrix():
    pts = _imel(np.linspace(_mel(FMIN), _mel(FMAX), NMEL + 2))
    bins = np.arange(NFFT//2 + 1) * FS / NFFT
    M = np.zeros((NMEL, NFFT//2 + 1), np.float32)
    for m in range(NMEL):
        l, c, r = pts[m], pts[m+1], pts[m+2]
        M[m] = np.clip(np.minimum((bins - l)/(c - l), (r - bins)/(r - c)), 0, None)
    return M
MEL = mel_matrix()
def decimate(x48):
    """x48: float32 mono at 48 kHz -> 16 kHz (FIR then keep every 3rd sample)."""
    y = np.convolve(x48, FIR, mode='full')[:len(x48)]
    return y[::DEC].astype(np.float32)
def logmel(x16):
    """x16: WIN_SAMPLES float32 samples (int16/32768) -> (NFRAMES, NMEL) float32."""
    idx = np.arange(NFRAMES)[:, None]*HOP + np.arange(NFFT)[None, :]
    fr = x16[idx] * HANN
    P = np.abs(np.fft.rfft(fr, axis=1))**2
    return np.log(P @ MEL.T + LOG_EPS).astype(np.float32)
def logmel_batch(X):
    idx = np.arange(NFRAMES)[:, None]*HOP + np.arange(NFFT)[None, :]
    fr = X[:, idx] * HANN
    P = np.abs(np.fft.rfft(fr, axis=2))**2
    return np.log(P @ MEL.T + LOG_EPS).astype(np.float32)
