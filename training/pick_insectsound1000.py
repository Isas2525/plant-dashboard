"""Pick a small training set out of the InsectSound1000 zip (about 95 GB) WITHOUT downloading or unzipping it all.

Usage (Mac / Windows, Python 3):
    pip install numpy scipy remotezip
    python pick_insectsound1000.py  "https://...download link of the zip..."   [samples_per_species]
  or, if you already have the zip on a disk:
    python pick_insectsound1000.py  path/to/InsectSound1000.zip               [samples_per_species]

With a link, only the zip's index (~20 MB) and the picked clips (~2-3 GB of traffic, nothing big saved) are
fetched over the internet; the server must allow partial downloads ("HTTP range requests").

Makes "insectsound_pick.zip" next to this script (about 200-280 MB for the default 300 clips per species).
Each picked 2.5 s clip is mixed from 4 microphones to 1, peak-normalised to 16-bit WAV.
The original level is kept in levels.csv (the bugs are very quiet; the gain matters for training).
"""
import io, os, random, re, sys, zipfile, csv
import numpy as np
from scipy.io import wavfile

src = sys.argv[1]
per = int(sys.argv[2]) if len(sys.argv) > 2 else 300
random.seed(1)

if src.startswith('http'):
    try:
        from remotezip import RemoteZip
    except ImportError:
        sys.exit('Please run:  pip install remotezip')
    import requests
    print('Checking the link...', flush=True)
    try:
        r = requests.get(src, headers={'Range': 'bytes=-200'}, stream=True, timeout=60)
        head = r.raw.read(300); r.close()
    except Exception as e:
        sys.exit(f'Could not reach the link: {e}')
    print('  status', r.status_code, '| type', r.headers.get('Content-Type'), '| range', r.headers.get('Content-Range'),
          '| final address', r.url)
    print('  first bytes:', head[:120])
    if r.status_code != 206:
        sys.exit('The server did not send just part of the file (status %d), so this method cannot work with this link.\n'
                 'Send Claude a screenshot of these lines.' % r.status_code)
    if b'PK' not in head:
        sys.exit('The server sent something that is not the end of a zip file (maybe a web page).\n'
                 'Send Claude a screenshot of these lines.')
    try:
        z = RemoteZip(src)
    except Exception as e:
        sys.exit(f'Could not read the zip over the internet ({e}).\n'
                 'The server may not allow partial downloads, or the link is a web page, not the file itself.')
else:
    z = zipfile.ZipFile(src)
wavs = [n for n in z.namelist() if n.lower().endswith('.wav')]
print(len(wavs), 'wav files in the zip')
species = ['Palomena_prasina', 'Nezara_viridula', 'Halyomorpha_halys', 'Rhaphigaster_nebulosa', 'Bombus_terrestris',
           'Episyrphus_balteatus', 'Coccinella_septempunctata', 'Aphidoletes_aphidimyza', 'Bradysia_difformis',
           'Myzus_persicae', 'Trialeurodes_vaporariorum', 'Tuta_absoluta']
def norm(s): return re.sub(r'[^a-z]', '', s.lower())
groups = {s: [] for s in species}
for n in wavs:
    b = norm(os.path.basename(n))
    for s in species:
        if norm(s) in b or norm(s.split('_')[1]) in b:      # tolerate different spellings
            groups[s].append(n); break
for s in species: print(f'  {s:28} {len(groups[s]):6} files')
missing = [s for s in species if not groups[s]]
if missing: print('WARNING: no files found for', missing, '- please send me the list of a few file names.')

out = zipfile.ZipFile(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'insectsound_pick.zip'), 'w', zipfile.ZIP_DEFLATED)
rows = [['file', 'species', 'original_name', 'peak', 'rms']]
for s in species:
    pick = random.sample(groups[s], min(per, len(groups[s])))
    for i, n in enumerate(pick):
        if i % 50 == 0: print(f'  {s}: {i}/{len(pick)}', flush=True)
        sr, x = wavfile.read(io.BytesIO(z.read(n)))
        x = x.astype(np.float64)
        if x.ndim > 1: x = x.mean(1)
        x -= x.mean()
        peak = float(np.abs(x).max()) or 1.0
        y = (x / peak * 30000).astype(np.int16)
        buf = io.BytesIO(); wavfile.write(buf, sr, y)
        name = f'{s}/{s}_{i:04d}.wav'
        out.writestr(name, buf.getvalue())
        rows.append([name, s, os.path.basename(n), f'{peak:.6g}', f'{float(np.sqrt(np.mean(x**2))):.6g}'])
    print('done', s, len(pick))
buf = io.StringIO(); csv.writer(buf).writerows(rows); out.writestr('levels.csv', buf.getvalue())
out.close()
print('Wrote insectsound_pick.zip - send that file to Claude.')
