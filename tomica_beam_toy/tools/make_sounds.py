"""tomica_beam_toy の音を作り、スケッチに埋め込む sounds.h と試聴用 WAV を書き出す。

    uv run --no-project --with numpy -- python tools/make_sounds.py   （tomica_beam_toy フォルダで実行）

声は VOICEVOX（ずんだもん）で作る。VOICEVOX が起動していないときは tools/voice_cache の WAV を使う。
キャッシュにも無いセリフは、仮の「ピポパ」という音にする（VOICEVOX を起動して作り直すと声になる）。
サイレン・エンジン音・モンスター退治の効果音は波形を計算して作る。
"""
import io
import json
import sys
import urllib.parse
import urllib.request
import wave
from pathlib import Path

import numpy as np

RATE = 16000
HERE = Path(__file__).resolve().parent
SKETCH = HERE.parent
CACHE = HERE / "voice_cache"
PREVIEW = SKETCH / "sounds_preview"
VOICEVOX = "http://127.0.0.1:50021"

VOICES = {
    # 出動モード
    "voice_rescue": "レスキューチーム出動！",
    "voice_sports": "スポーツカーチーム出動！",
    # モードの切り替え
    "voice_mode_dispatch": "出動モード！",
    "voice_mode_monster": "モンスター退治モード！",
    # モンスター退治モード
    "voice_monster": "モンスターだ！やっつけろ！",
    "voice_defeat": "やったー！",
    "voice_dog": "わんちゃんだよ。なかよし！",
    "voice_cat": "ねこちゃんだよ。なかよし！",
    "voice_person": "おともだちだよ。なかよし！",
    "voice_friend_hit": "ともだちだよー",
    "voice_kind": "やさしいね！",
    "voice_boss": "ボスモンスターだ！がんばれ！",
    "voice_boss_defeat": "ぜんぶやっつけた！すごい！",
}


# ---------------------------------------------------------------- 声（VOICEVOX）

def http(method, path, params=None, body=None):
    url = VOICEVOX + path + ("?" + urllib.parse.urlencode(params) if params else "")
    data = json.dumps(body).encode() if body is not None else (b"" if method == "POST" else None)
    req = urllib.request.Request(url, data=data, method=method,
                                 headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read()


def zundamon_id():
    for sp in json.loads(http("GET", "/speakers")):
        if sp["name"] == "ずんだもん":
            for st in sp["styles"]:
                if st["name"] == "ノーマル":
                    return st["id"]
    raise RuntimeError("ずんだもん（ノーマル）が VOICEVOX に見つからない")


def fetch_voices():
    CACHE.mkdir(exist_ok=True)
    try:
        sid = zundamon_id()
    except OSError:
        print("VOICEVOX not reachable: using cached voices")
        return
    for name, text in VOICES.items():
        q = json.loads(http("POST", "/audio_query", {"text": text, "speaker": sid}))
        q.update(speedScale=1.1, intonationScale=1.4, volumeScale=1.0,
                 prePhonemeLength=0.05, postPhonemeLength=0.1,
                 outputSamplingRate=RATE, outputStereo=False)
        (CACHE / f"{name}.wav").write_bytes(http("POST", "/synthesis", {"speaker": sid}, q))
        print("voice:", name, text)


def read_wav(path):
    with wave.open(str(path)) as w:
        assert w.getframerate() == RATE and w.getnchannels() == 1 and w.getsampwidth() == 2
        return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float64) / 32768


def highpass(x, fc):
    # 2 次のバターワース。小さなスピーカーが鳴らせない低音を削って、そのぶん全体を大きくする
    w0 = 2 * np.pi * fc / RATE
    alpha = np.sin(w0) / np.sqrt(2)
    c = np.cos(w0)
    b = np.array([(1 + c) / 2, -(1 + c), (1 + c) / 2]) / (1 + alpha)
    a = np.array([1, -2 * c / (1 + alpha), (1 - alpha) / (1 + alpha)])
    y = np.zeros_like(x)
    x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        o = b[0] * v + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2
        x2, x1, y2, y1 = x1, v, y1, o
        y[i] = o
    return y


def loud(x, drive=2.0):
    x = x / (np.max(np.abs(x)) + 1e-9)
    return np.tanh(drive * x) / np.tanh(drive)


def placeholder_voice(text):
    """声が無いときの仮の音。文字数ぶんだけ「ピポパ」と鳴らす"""
    n = len([c for c in text if c not in "！？。、ー〜!? "])
    notes = [660, 880, 740, 990]
    out = []
    for i in range(n):
        t = np.arange(int(0.09 * RATE)) / RATE
        f = notes[i % len(notes)]
        out += [np.sign(np.sin(2 * np.pi * f * t)) * 0.5 * np.exp(-t / 0.05), np.zeros(int(0.03 * RATE))]
    return loud(np.concatenate(out), 1.2)


missing_voices = []


def voice(name):
    path = CACHE / f"{name}.wav"
    if not path.exists():
        missing_voices.append(name)
        return placeholder_voice(VOICES[name])
    return loud(highpass(read_wav(path), 150), 1.5)


# ---------------------------------------------------------------- サイレン（うーうー）

def siren():
    rise, fall = 0.9, 1.3
    f_lo, f_hi = 500.0, 1000.0
    n = int((rise + fall) * RATE)
    t = np.arange(n) / RATE
    env = np.where(t < rise, 1 - (1 - t / rise) ** 2, (1 - (t - rise) / fall) ** 2)
    f = f_lo + (f_hi - f_lo) * env
    cycles = np.sum(f) / RATE
    f *= round(cycles) / cycles                     # 1 周ぶんで位相がちょうど戻るように合わせる（つなぎ目で音が途切れない）
    ph = np.concatenate([[0], np.cumsum(f)[:-1]]) / RATE
    s = sum(np.sin(2 * np.pi * k * ph) / k for k in (1, 3, 5, 7))
    return loud(s, 1.5)


# ---------------------------------------------------------------- エンジン音

def engine_wave(rpm, ph0=0.0, seed=1):
    """rpm の並びから音を作る。4 気筒として 1 回転に 2 回爆発する。返り値は (音, 最後の位相)"""
    f = rpm / 60 * 2
    ph = ph0 + np.concatenate([[0], np.cumsum(f)[:-1]]) / RATE
    s = sum(np.sin(2 * np.pi * k * ph + 0.7 * k) / k ** 0.8 for k in range(1, 11))
    s += 0.35 * np.sin(np.pi * ph) + 0.2 * np.sin(3 * np.pi * ph + 1.0)     # 回転ごとのばらつき（ゴロゴロ感）
    rng = np.random.default_rng(seed)
    noise = np.convolve(rng.standard_normal(len(ph)), np.ones(4) / 4, mode="same")
    s += 1.2 * noise * (0.5 + 0.5 * np.cos(2 * np.pi * ph)) ** 4               # 排気のザラつき
    s *= 0.6 + 0.4 * (rpm - rpm.min() + 1) / (rpm.max() - rpm.min() + 1)        # 回転が上がるほど大きく
    return s, ph0 + np.sum(f) / RATE


def fit_cycles(rpm, ph0):
    """区間の終わりで位相が偶数周にそろうように回転数を少しだけ伸縮する（ループのつなぎ目を滑らかにする）"""
    cycles = np.sum(rpm / 60 * 2) / RATE
    target = np.ceil((ph0 + cycles) / 2) * 2 - ph0
    return rpm * target / cycles


def engine():
    lo, hi = 2500.0, 9000.0
    # 出だし: 1.3 秒で吹け上がる
    t = np.arange(int(1.3 * RATE)) / RATE
    rpm_in = lo + (hi - lo) * (1 - np.exp(-t / 0.45)) / (1 - np.exp(-1.3 / 0.45))
    rpm_in = fit_cycles(rpm_in, 0.0)
    intro, ph = engine_wave(rpm_in, 0.0, seed=1)
    # くり返し: 変速で 6500 まで下がって、また 9000 まで上がる（1.4 秒）
    t = np.arange(int(1.4 * RATE)) / RATE
    drop = 0.12
    rpm_lp = np.where(t < drop, hi - (hi - 6500) * np.sin(np.pi / 2 * t / drop),
                      6500 + (hi - 6500) * (1 - np.exp(-(t - drop) / 0.4)) / (1 - np.exp(-(1.4 - drop) / 0.4)))
    rpm_lp = fit_cycles(rpm_lp, 0.0)
    loop, _ = engine_wave(rpm_lp, 0.0, seed=2)
    peak = max(np.max(np.abs(intro)), np.max(np.abs(loop)))
    return loud(intro / peak * 1.0, 1.8), loud(loop / peak * 1.0, 1.8)


# ---------------------------------------------------------------- モンスター退治の効果音

def lowpass(x, fc):
    # 1 次の IIR。ノイズを丸くするのに使う
    a = np.exp(-2 * np.pi * fc / RATE)
    y = np.zeros_like(x)
    prev = 0.0
    for i, v in enumerate(x):
        prev = (1 - a) * v + a * prev
        y[i] = prev
    return y


def sweep(f0, f1, dur, shape="sin", curve=1.0):
    """f0 から f1 へ音の高さを変える。返り値は (音, 時刻)"""
    t = np.arange(int(dur * RATE)) / RATE
    f = f0 + (f1 - f0) * (t / dur) ** curve
    ph = np.cumsum(f) / RATE
    if shape == "saw":
        return 2 * (ph % 1) - 1, t
    if shape == "square":
        return np.sign(np.sin(2 * np.pi * ph)), t
    return np.sin(2 * np.pi * ph), t


def hit_water():
    """レスキューチームのビームが当たった音。「シュパッ」"""
    rng = np.random.default_rng(10)
    t = np.arange(int(0.22 * RATE)) / RATE
    hiss = highpass(rng.standard_normal(len(t)), 2500) * np.exp(-t / 0.05)
    drop, td = sweep(1400, 500, 0.12)
    drop *= np.exp(-td / 0.04)
    s = hiss * 0.8
    s[int(0.05 * RATE):int(0.05 * RATE) + len(drop)] += drop
    return loud(s, 2.0)


def hit_zap():
    """スポーツカーチームのビームが当たった音。「ビリッ」"""
    s, t = sweep(1800, 300, 0.2, "saw", 0.5)
    buzz = 0.6 + 0.4 * np.sign(np.sin(2 * np.pi * 45 * t))
    rng = np.random.default_rng(11)
    s = (s + 0.4 * rng.standard_normal(len(t))) * buzz * np.exp(-t / 0.08)
    return loud(highpass(s, 200), 2.0)


def explode():
    """モンスターをやっつけた音。「ドカーン」"""
    rng = np.random.default_rng(12)
    t = np.arange(int(0.9 * RATE)) / RATE
    rumble = lowpass(rng.standard_normal(len(t)), 900) * 6 * np.exp(-t / 0.25)
    crackle = (rng.random(len(t)) < 0.004) * rng.standard_normal(len(t)) * 3 * np.exp(-t / 0.4)
    thump, tt = sweep(220, 70, 0.25)
    s = rumble + crackle
    s[:len(thump)] += thump * np.exp(-tt / 0.1)
    return loud(highpass(s, 120), 2.2)


def kira():
    """★が増える音。「キラーン」"""
    out = np.zeros(int(0.45 * RATE))
    for i, f in enumerate([1568, 2093, 2637]):
        t = np.arange(int(0.3 * RATE)) / RATE
        b = np.sin(2 * np.pi * f * t) * np.exp(-t / 0.08)
        st = int(i * 0.06 * RATE)
        out[st:st + len(b)] += b
    return loud(out, 1.5)


def pon():
    """仲間のシャボン玉にビームが当たった音。「ポヨン」"""
    s, t = sweep(350, 1100, 0.18, "sin", 0.4)
    s *= np.sin(np.pi * t / 0.18) ** 0.5
    return loud(s, 1.3)


def fanfare():
    """ボスをやっつけたときのファンファーレ"""
    seq = [(523, 0.12), (659, 0.12), (784, 0.12), (1047, 0.25), (784, 0.12), (1047, 0.7)]
    out = []
    for f, d in seq:
        t = np.arange(int(d * RATE)) / RATE
        tone = sum(np.sin(2 * np.pi * f * k * t) / k for k in (1, 2, 3, 4))
        env = np.minimum(1, t / 0.01) * np.where(t < d - 0.03, 1.0, np.maximum(0, (d - t) / 0.03))
        if d > 0.5:
            env *= np.exp(-t / 0.6)
        out.append(tone * env)
    return loud(np.concatenate(out), 1.5)


# ---------------------------------------------------------------- 書き出し

def to_i8(x):
    return np.clip(np.round(x * 120), -127, 127).astype(np.int8)


def write_wav(path, x):
    pcm = np.clip(np.round(x * 32000), -32767, 32767).astype("<i2")
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes(pcm.tobytes())


def main():
    fetch_voices()
    snd = {name: voice(name) for name in VOICES}
    snd["siren_loop"] = siren()
    snd["engine_intro"], snd["engine_loop"] = engine()
    snd["hit_water"] = hit_water()
    snd["hit_zap"] = hit_zap()
    snd["explode"] = explode()
    snd["kira"] = kira()
    snd["pon"] = pon()
    snd["fanfare"] = fanfare()

    lines = ["// make_sounds.py が作るファイル。手で直さない", "#pragma once", "#include <stdint.h>", "",
             f"const uint32_t SND_RATE = {RATE};", ""]
    for name, x in snd.items():
        d = to_i8(x)
        body = ",\n".join(",".join(str(v) for v in d[i:i + 32]) for i in range(0, len(d), 32))
        lines += [f"const int8_t snd_{name}[{len(d)}] = {{", body, "};", ""]
        print(f"{name}: {len(d) / RATE:.2f}s")
    (SKETCH / "sounds.h").write_text("\n".join(lines), encoding="utf-8")

    PREVIEW.mkdir(exist_ok=True)
    rescue = np.concatenate([snd["voice_rescue"], np.tile(snd["siren_loop"], 2)])
    sports = np.concatenate([snd["voice_sports"], snd["engine_intro"], np.tile(snd["engine_loop"], 3)])
    for name, x in [("rescue", rescue), ("sports", sports)] + list(snd.items()):
        write_wav(PREVIEW / f"{name}.wav", x)

    total = sum(len(x) for x in snd.values())
    print(f"total: {total / 1024:.0f} KB")
    if missing_voices:
        print("WARNING: VOICEVOX が無く、キャッシュにも無いので仮の音にしたセリフ:", ", ".join(missing_voices))


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
