"""Song analysis for Hedron's auto-generated shows.

The band plays to REAPER's click, so the beat grid is known (tempo, time signature, where bar 1 starts):
everything here is measured per beat and per bar on that grid, not guessed by a beat tracker.

    analyse(mix, drums=None, bpm=90, beats_per_bar=4, offset=0.0) -> dict
"""
import numpy as np
import librosa

SR = 22050
HOP = 512


def _load(path, duration=None):
    try:
        y, _ = librosa.load(path, sr=SR, mono=True, duration=duration)
    except Exception:
        # some mp3s (tags libsndfile trips over) only decode through ffmpeg
        import subprocess
        cmd = ["ffmpeg", "-v", "error", "-i", str(path), "-ac", "1", "-ar", str(SR), "-f", "f32le", "-"]
        if duration:
            cmd[5:5] = ["-t", str(duration)]
        y = np.frombuffer(subprocess.run(cmd, check=True, capture_output=True).stdout, dtype=np.float32).copy()
    return y


def _band_onsets(y, lo, hi):
    """Onset strength of one frequency band (e.g. kick 30-120 Hz)."""
    S = np.abs(librosa.stft(y, n_fft=2048, hop_length=HOP))
    freqs = librosa.fft_frequencies(sr=SR, n_fft=2048)
    band = S[(freqs >= lo) & (freqs < hi)]
    return librosa.onset.onset_strength(S=librosa.amplitude_to_db(band, ref=np.max), sr=SR, hop_length=HOP)


def _per_slot(values, frame_times, edges, how=np.mean):
    """Pool a frame-wise feature into slots (beats or bars) given their edges in seconds."""
    out = []
    for a, b in zip(edges[:-1], edges[1:]):
        m = (frame_times >= a) & (frame_times < b)
        out.append(how(values[..., m], axis=-1) if m.any() else np.zeros(values.shape[:-1]))
    return np.array(out)


def drum_hits(yd, hop=128):
    """Every drum hit: (time in seconds, kick, snare, cymbal) with each band's onset strength at that moment,
    scaled so a hard hit is about 1."""
    S = np.abs(librosa.stft(yd, n_fft=2048, hop_length=hop))
    freqs = librosa.fft_frequencies(sr=SR, n_fft=2048)
    def band(lo, hi):
        o = librosa.onset.onset_strength(S=librosa.amplitude_to_db(S[(freqs >= lo) & (freqs < hi)], ref=np.max), sr=SR, hop_length=hop)
        return o / (np.percentile(o, 99) + 1e-9)
    k, sn, c = band(30, 120), band(150, 400) + band(2000, 5000), band(6000, 11000)
    sn = sn / (np.percentile(sn, 99) + 1e-9)
    env = librosa.onset.onset_strength(y=yd, sr=SR, hop_length=hop)
    frames = librosa.onset.onset_detect(onset_envelope=env, sr=SR, hop_length=hop, backtrack=False, wait=3)
    out = []
    for f in frames:
        lo, hi = max(0, f - 2), f + 3
        out.append((float(librosa.frames_to_time(f, sr=SR, hop_length=hop)), float(k[lo:hi].max()), float(sn[lo:hi].max()), float(c[lo:hi].max())))
    return out


def analyse(mix, drums=None, bpm=90.0, beats_per_bar=4, offset=0.0, drums_delay=0.0):
    """drums_delay: seconds the drum file starts after the mix file (negative: before), so both line up."""
    y = _load(mix)
    dur = len(y) / SR
    beat_len = 60.0 / bpm
    n_beats = int(np.floor((dur - offset) / beat_len))
    n_bars = n_beats // beats_per_bar
    n_beats = n_bars * beats_per_bar
    beat_edges = offset + np.arange(n_beats + 1) * beat_len
    bar_edges = beat_edges[::beats_per_bar]

    t = librosa.frames_to_time(np.arange(1 + len(y) // HOP), sr=SR, hop_length=HOP)

    # loudness and timbre of the full mix
    rms = librosa.feature.rms(y=y, hop_length=HOP)[0]
    t_rms = t[:len(rms)]
    rms_db = librosa.amplitude_to_db(rms, ref=np.max)
    mfcc = librosa.feature.mfcc(y=y, sr=SR, hop_length=HOP, n_mfcc=13)
    chroma = librosa.feature.chroma_cqt(y=y, sr=SR, hop_length=HOP)
    flat = librosa.feature.spectral_flatness(y=y, hop_length=HOP)[0]
    n = min(mfcc.shape[1], chroma.shape[1], len(t))
    mfcc, chroma, tt = mfcc[:, :n], chroma[:, :n], t[:n]

    bar_db = _per_slot(rms_db, t_rms, bar_edges)
    beat_db = _per_slot(rms_db, t_rms, beat_edges)
    bar_mfcc = _per_slot(mfcc, tt, bar_edges)
    bar_chroma = _per_slot(chroma, tt, bar_edges)
    bar_flat = _per_slot(flat[:n], tt, bar_edges)

    # drums: from the drum stem if there is one, else from the mix
    yd = _load(drums) if drums else y
    if drums and drums_delay:
        n = int(round(abs(drums_delay) * SR))
        yd = np.concatenate([np.zeros(n, dtype=yd.dtype), yd]) if drums_delay > 0 else yd[n:]
    hits = drum_hits(yd)
    kick = _band_onsets(yd, 30, 120)
    snare = _band_onsets(yd, 150, 400) + _band_onsets(yd, 2000, 5000)
    cym = _band_onsets(yd, 6000, 11000)
    m = min(len(kick), len(snare), len(cym))
    td = librosa.frames_to_time(np.arange(m), sr=SR, hop_length=HOP)
    kick, snare, cym = kick[:m], snare[:m], cym[:m]
    norm = lambda a: a / (np.percentile(a, 99) + 1e-9)
    kick, snare, cym = norm(kick), norm(snare), norm(cym)

    # per 1/16 note: how hard each drum hits there (max onset strength in the slot)
    sixteenth_edges = offset + np.arange(n_beats * 4 + 1) * beat_len / 4
    k16 = _per_slot(kick, td, sixteenth_edges, np.max)
    s16 = _per_slot(snare, td, sixteenth_edges, np.max)
    c16 = _per_slot(cym, td, sixteenth_edges, np.max)
    hit = lambda a: (a > 0.35).astype(float)
    # drum density per bar: hits per beat (kick + snare), a blast beat is ~4+
    dens = (hit(k16) + hit(s16)).reshape(n_bars, -1).sum(axis=1) / beats_per_bar
    drum_rms = librosa.feature.rms(y=yd, hop_length=HOP)[0]       # the drum file can be longer than the mix
    drum_db = _per_slot(librosa.amplitude_to_db(drum_rms, ref=np.max),
                        librosa.frames_to_time(np.arange(len(drum_rms)), sr=SR, hop_length=HOP), bar_edges)

    return {
        "bpm": bpm, "beats_per_bar": beats_per_bar, "offset": offset, "duration": dur,
        "n_bars": n_bars, "n_beats": n_beats,
        "bar_db": bar_db, "beat_db": beat_db, "bar_mfcc": bar_mfcc, "bar_chroma": bar_chroma,
        "bar_flat": bar_flat, "drum_density": dens, "drum_db": drum_db,
        "kick16": k16, "snare16": s16, "cym16": c16, "hits": hits,
    }


def segment(a, min_bars=4, kernel=8):
    """Section boundaries (bar indices) from a bar-level self-similarity novelty curve, preferring 4-bar phrases."""
    feats = np.hstack([
        _z(a["bar_mfcc"]), _z(a["bar_chroma"]) * 0.7,
        _z(a["bar_db"][:, None]) * 2.0, _z(a["drum_density"][:, None]) * 2.0, _z(a["drum_db"][:, None]) * 1.5,
    ])
    f = feats / (np.linalg.norm(feats, axis=1, keepdims=True) + 1e-9)
    S = f @ f.T
    n = len(S)
    k = kernel
    g = np.outer(np.hanning(2 * k), np.hanning(2 * k))
    cb = g * np.block([[np.ones((k, k)), -np.ones((k, k))], [-np.ones((k, k)), np.ones((k, k))]])
    Sp = np.pad(S, k, mode="edge")
    nov = np.array([np.sum(Sp[i:i + 2 * k, i:i + 2 * k] * cb) for i in range(n)])
    nov = np.maximum(nov, 0)
    nov /= nov.max() + 1e-9

    # pick peaks greedily, strongest first, phrase-aligned bars get a bonus, keep sections >= min_bars
    score = nov * np.where(np.arange(n) % 4 == 0, 1.0, 0.6)
    bounds = [0]
    for i in np.argsort(-score):
        if score[i] < 0.25:
            break
        if all(abs(i - b) >= min_bars for b in bounds) and n - i >= min_bars:
            bounds.append(int(i))
    return sorted(bounds), nov, S


def _z(x):
    x = np.asarray(x, dtype=float)
    return (x - x.mean(axis=0)) / (x.std(axis=0) + 1e-9)
