"""Speech pool for 'talking over insects' training. Train / test are split by speaker (FSDD) and by sentence + voice setting (TTS)."""
import numpy as np, pyopenjtalk, glob, os, random, wave
from scipy.signal import resample_poly
random.seed(0); rng = np.random.default_rng(0)
S = """今日はトマトの様子を見に来ました。
このハウスの温度は少し高いですね。
水やりは朝のうちに終わらせておいてください。
葉っぱの裏に虫がいないか確認しましょう。
カメムシが出たら写真を撮っておいてね。
来週は収穫の準備をしなければなりません。
センサーの電池はまだ大丈夫ですか。
ちょっとこっちを手伝ってもらえますか。
昨日の雨で土がかなり湿っています。
先生がもうすぐ来るそうです。
この画面に何が表示されているか見てください。
すみません、もう一度言ってもらえますか。
お昼ご飯はどこで食べますか。
今日は風が強いので窓を閉めておきましょう。
肥料の量は先週と同じでいいと思います。
このデータをスマホで確認できますか。
ああ、それはいい考えだね。
ちょっと待って、今メモを取るから。
明日の発表の資料はできましたか。
ナスの葉に穴があいているのを見つけました。
二酸化炭素の濃度が上がってきました。
ハウスの入り口のドアを閉めてください。
もう少しゆっくり話してもらえますか。
ブルートゥースがつながらないみたいです。
いちごの苗を植え替える時期ですね。
この辺りはアブラムシが多いかもしれません。
はい、わかりました。すぐにやります。
みんなで記念写真を撮りましょう。
虫の音が聞こえるか静かにしてみて。
いやいや、そうじゃなくてこっちだよ。
テントウムシはアブラムシを食べてくれるんだよ。
来月の学会に間に合うように頑張ろう。
今何時ですか。そろそろ帰りましょう。
マイクの位置をもう少し植物に近づけてみよう。
このプログラムは昨日直したばかりです。
外はすごく寒いけどハウスの中は暖かいね。
え、本当に？それはびっくりだね。
次の週末は実家に帰る予定です。
ここの数字が少しおかしい気がします。
電源ケーブルを抜かないように気をつけてください。""".split('\n')
test_sent = set(range(0, len(S), 5))            # every 5th sentence only in the test set
pool = []
def add(x, sr, spk, split):
    if sr != 16000: x = resample_poly(x, 16000, sr)
    x = x / (np.abs(x).max() + 1e-9) * 0.5
    pool.append(dict(x=x.astype(np.float16), spk=spk, split=split))
# Japanese TTS: many voice settings (pitch / speed); some settings only in test
for i, s in enumerate(S):
    for v in range(5):
        ht = float(rng.choice([-7, -5, -3, -1, 0, 2, 4, 6, 8])); sp = float(rng.uniform(0.85, 1.3))
        x, sr = pyopenjtalk.tts(s, half_tone=ht, speed=sp)
        split = 'test' if (i in test_sent or ht in (-5, 6)) else 'train'
        add(x.astype(np.float32), sr, f'tts{ht:+.0f}', split)
# FSDD real English speech: chain each speaker's words into 6-s streams; 2 speakers test only
for spk in ['george', 'jackson', 'lucas', 'nicolas', 'theo', 'yweweler']:
    fs = sorted(glob.glob(f'fsdd/recordings/*_{spk}_*.wav')); random.shuffle(fs)
    for k in range(0, len(fs), 12):
        parts = []
        for f in fs[k:k+12]:
            w = wave.open(f); y = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float32) / 32768
            sr = w.getframerate(); parts += [y, np.zeros(int(sr * rng.uniform(0.02, 0.15)), np.float32)]
        add(np.concatenate(parts), sr, spk, 'test' if spk in ('theo', 'yweweler') else 'train')
np.save('speech.npy', np.array(pool, dtype=object), allow_pickle=True)
for sp in ('train', 'test'):
    P = [p for p in pool if p['split'] == sp]; print(sp, len(P), 'clips,', f"{sum(len(p['x']) for p in P)/16000/60:.1f} min")
