"""Bench-test kit: WAV files to play near the board + what the screen should show.
Every file is checked through the board's own C++ classifier (ctest/ti) with a simulated laptop speaker
(weak below 200 Hz) and real Spresense room background, before it goes in the kit."""
import numpy as np, subprocess, glob, os, sys, wave, zipfile, io, csv, json
from scipy.signal import butter, sosfilt, resample_poly
sys.path.insert(0, '/home/claude/edgeai/train')
C = json.load(open('/home/claude/edgeai/v6/items12.json')); CLS = C['CLS']; FO = C['FIRST_OTHER']
OUT = '/home/claude/benchkit15'; os.makedirs(OUT, exist_ok=True)
TI = '/home/claude/edgeai/ctest/ti15'
rng = np.random.default_rng(5)
FS = 48000

def load(path):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-ac', '1', '-ar', str(FS), '-f', 'f32le', '-'], capture_output=True).stdout
    return np.frombuffer(raw, np.float32).copy()
def norm(x, peak=0.7): return x / (np.abs(x).max() + 1e-9) * peak
def rms(x): return float(np.sqrt(np.mean(x**2)) + 1e-12)
def fit(x, sec):
    n = int(sec * FS)
    if len(x) >= n: return x[:n]
    return np.concatenate([x] * (n // len(x) + 1))[:n]
def frame(x): return np.concatenate([np.zeros(FS), x, np.zeros(FS)])          # 1 s quiet, sound, 1 s quiet
def is_clips(species, n, min_rms=3e7):
    z = zipfile.ZipFile('/mnt/user-data/uploads/insectsound_pick.zip')
    rows = [r for r in csv.DictReader(io.StringIO(z.read('levels.csv').decode())) if r['species'] == species]
    rows.sort(key=lambda r: -float(r['rms']))
    out = []
    for r in rows[:n]:
        from scipy.io import wavfile
        _, x = wavfile.read(io.BytesIO(z.read(r['file']))); x = x.astype(np.float32) / 32768
        out.append(resample_poly(x, 3, 1))
    return out
def speech(test_only=True):
    S = [s for s in np.load('/home/claude/edgeai/speech/speech.npy', allow_pickle=True) if s['split'] == 'test']
    xs = [resample_poly(s['x'].astype(np.float32), 3, 1) for s in S]
    rng.shuffle(xs); return np.concatenate(xs)

# room background recorded by the Spresense (4 channels, 48 kHz)
def rd(p):
    w = wave.open(p); n = w.getnchannels()
    return np.frombuffer(w.readframes(w.getnframes()), np.int16).reshape(-1, n).astype(np.float32) / 32768
BGS = [rd(f'/home/claude/edgeai/rec/ot_upload/BG00{i}.WAV') for i in (2, 5, 8)]

def simulate(x, db=15, hp=200):
    """What the board hears: speaker (weak lows) + room background, x is 'db' dB above the background."""
    y = sosfilt(butter(2, hp, 'high', fs=FS, output='sos'), x)
    bg = BGS[rng.integers(len(BGS))]; L = len(y)
    reps = int(np.ceil(L / len(bg))); b = np.tile(bg, (reps, 1))[:L]
    act = np.abs(y) > 0; s = (y / rms(y[act]) * rms(b) * 10**(db/20)) if act.any() else y
    out = np.clip(b + s[:, None], -1, 1)
    p = '/tmp/bk_sim.wav'; w = wave.open(p, 'w'); w.setnchannels(b.shape[1]); w.setsampwidth(2); w.setframerate(FS)
    w.writeframes((out * 32767).astype(np.int16).tobytes()); w.close(); return p
def board(path):
    subprocess.run([TI, path, '/tmp/bk.bin', '/tmp/bk_lab.txt'], capture_output=True)
    R = []
    for l in open('/tmp/bk_lab.txt'):
        v = list(map(int, l.split())); R.append((v[1], v[2:]))
    return R
def describe(R, skip=4):
    """Fractions over the checks after the first ~2 s: single labels and maybe-lists."""
    R = R[skip:]; n = max(1, len(R)); out = {}
    for lab, mb in R:
        key = CLS[lab] if lab else ('maybe:' + '+'.join(CLS[m] for m in mb) if mb else 'BG')
        out[key] = out.get(key, 0) + 1 / n
    return dict(sorted(out.items(), key=lambda t: -t[1]))
def score(R, want, kind):
    R = R[4:]; n = max(1, len(R))
    if kind == 'one': return sum(lab == want for lab, _ in R) / n, sum(lab == want or (lab == 0 and want in mb) for lab, mb in R) / n
    if kind == 'talk': return sum(lab == CLS.index('HV') for lab, _ in R) / n, 1 - sum((0 < lab < FO) or bool(mb) for lab, mb in R) / n
    if kind == 'none': return 1 - sum((0 < lab < FO) or bool(mb) for lab, mb in R) / n, None
    if kind == 'maybe': return sum(lab == 0 and set(want) <= set(mb) for lab, mb in R) / n, sum((lab in want) or (lab == 0 and bool(set(want) & set(mb))) for lab, mb in R) / n

tests = []   # (file, sound, expect_text_ja, expect_text_en, kind, want, verify_db)
def add(name, x, kind, want, ja, en, db=15):
    tests.append(dict(name=name, x=frame(norm(x)), kind=kind, want=want, ja=ja, en=en, db=db))

K = CLS.index
# 1) one insect at a time
pb = '/home/claude/edgeai/playback/'
add('01_コオロギ', fit(load(pb + 'KO_01.wav'), 12), 'one', K('KO'), 'コオロギ', 'Cricket')
add('02_アオマツムシ', fit(load(pb + 'AO_01.wav'), 12), 'one', K('AO'), 'アオマツムシ', 'Tree cricket')
add('03_ハチ', fit(load('/home/claude/edgeai/playback_ha2/HA_01_loud.wav'), 12), 'one', K('HA'), 'ハチ', 'Bee/Hornet')
mr = '/home/claude/edgeai/mushi_raw/虫音声/'
for i, (c, p, ja, en) in enumerate([('KU', 'セミ/クマゼミ/クマゼミ１', 'クマゼミ', 'Kuma-zemi'), ('MI', 'セミ/ミンミンゼミ/ミンミンゼミ１', 'ミンミンゼミ', 'Minmin-zemi'),
                                    ('HI', 'セミ/ヒグラシ/ヒグラシ１', 'ヒグラシ', 'Higurashi'), ('TK', 'セミ/ツクツクボウシ/ツクツクボウシ２', 'ツクツクボウシ', 'Tsukutsuku'),
                                    ('AB', 'セミ/アブラゼミ/アブラゼミ１', 'アブラゼミ', 'Abura-zemi'), ('KG', 'コガネムシ/コガネムシ２', 'コガネムシ', 'Koganemushi')]):
    add(f'{4+i:02d}_{ja}', fit(load(mr + p + '.mp3'), 12), 'one', K(c), ja, en)
BT = '/home/claude/edgeai/batta/'
def segs(f, lab):
    S = json.load(open(BT + 'segments.json')); out = []
    for q in S:
        if q['file'] == f and q['label'] == lab:
            a = load_seg(BT + f, q['start_s'], q['end_s']); out += [norm(a), np.zeros(int(FS * 0.6))]
    return np.concatenate(out)
def load_seg(p, a, b):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-ss', str(a), '-t', str(b - a), '-i', p, '-ac', '1', '-ar', str(FS), '-f', 'f32le', '-'], capture_output=True).stdout
    return np.frombuffer(raw, np.float32).copy()
add('10_トノサマバッタ', fit(segs('locusta_reference.wav', 'locusta_song'), 12), 'one', K('TO'), 'トノサマバッタ', 'Locust')
U = '/mnt/user-data/uploads/'
sz = load(U + 'eddd66db-____.mp3'); sz = np.concatenate([sz[int(12.5 * FS):int(17.5 * FS)], sz[int(32.5 * FS):int(38.5 * FS)]])
add('10b_スズムシ', fit(sz, 12), 'one', K('SZ'), 'スズムシ', 'Suzumushi')
sz2 = load(U + '0f5eda88-________.mp3')[int(21 * FS):int(33 * FS)]
add('10c_スズムシ2', sz2, 'one', K('SZ'), 'スズムシ', 'Suzumushi (2nd recording)')
# 2) talking: alone, and over insects (voices never used in training)
sp = speech()
add('11_人の声だけ', fit(sp, 12), 'talk', None, '人の声（虫は出ない）', 'Talking (no insect)')
for i, (src, c, ja) in enumerate([(pb + 'KO_02.wav', 'KO', 'コオロギ'), (mr + 'セミ/ミンミンゼミ/ミンミンゼミ２.mp3', 'MI', 'ミンミンゼミ')]):
    ins = norm(fit(load(src), 12)); t = fit(sp[FS * 13 * (i + 1):], 12); t = t / rms(t) * rms(ins)
    add(f'{12+i:02d}_{ja}+人の声', ins + t, 'one', K(c), f'{ja}（または {ja} を含む かも）', f'{c} while people talk')
to = norm(fit(segs('locusta_reference.wav', 'locusta_song'), 12)); t = fit(sp[FS * 60:], 12)
add('13b_トノサマバッタ+人の声', to + t / rms(t) * rms(to) * 0.7, 'one', K('TO'), 'トノサマバッタ（または かも）', 'Locust while people talk')
# 3) two insects at once -> 'maybe' list expected
a = norm(fit(load(mr + 'カナブン/カナブン２.mp3'), 12)); b = norm(fit(load(mr + 'コガネムシ/コガネムシ２.mp3'), 12))
add('14_カナブン+コガネムシ', a + b, 'maybe', [K('KN'), K('KG')], 'カナブン・コガネムシ かも（どちらか一つの名前でもOK）', 'Kanabun / Koganemushi? (or one of them)')
a = norm(fit(load(pb + 'KO_03.wav'), 12)); b = norm(fit(load(pb + 'AO_02.wav'), 12))
add('15_コオロギ+アオマツムシ', a + b, 'maybe', [K('KO'), K('AO')], 'コオロギ・アオマツムシ かも（どちらか一つの名前でもOK）', 'Cricket / Tree cricket? (or one of them)')
# 4) nothing
tests.append(dict(name='16_無音', x=np.zeros(FS * 14), kind='none', want=None, ja='虫なし', en='No insects', db=15))

rows = []
for t in tests:
    res = []
    for db, hp in ((15, 200), (8, 200), (15, 300)):
        R = board(simulate(t['x'], db, hp)); res.append((db, hp, score(R, t['want'], t['kind']), describe(R)))
    t['res'] = res
    w = wave.open(f"{OUT}/{t['name']}.wav", 'w'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(FS)
    w.writeframes((np.clip(t['x'], -1, 1) * 32767).astype(np.int16).tobytes()); w.close()
    print(f"{t['name']:24} expect {t['en']:40}", ' | '.join(f"{db}dB/hp{hp}: {100*s[0]:.0f}%" + (f" ({100*s[1]:.0f}%)" if s[1] is not None else '') for db, hp, s, _ in res),
          '| seen:', ', '.join(f'{k} {100*v:.0f}%' for k, v in list(res[0][3].items())[:3]), flush=True)
np.save('/home/claude/benchkit_results.npy', np.array([{k: v for k, v in t.items() if k != 'x'} for t in tests], dtype=object), allow_pickle=True)
