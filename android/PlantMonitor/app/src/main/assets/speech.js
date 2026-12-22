/* The sentence for the "Read aloud" button, in the language of the screen.
   Only fresh values are read; a board without new data is named instead.
   d = { demo, sensor: {on, fresh, s}, sound: {on, fresh, s} }   s = the latest reading */
(function (root) {
  const LIMITS = {   // same limits as the coloured labels on the cards
    soil: (v) => (v < 30 ? 0 : v > 70 ? 2 : 1),
    temp: (v) => (v < 18 ? 0 : v > 28 ? 2 : 1),
    hum: (v) => (v < 30 ? 0 : v > 65 ? 2 : 1),
    co2: (v) => (v < 800 ? 0 : v < 1200 ? 1 : v < 2000 ? 2 : 3),
  };
  const W = {
    ja: {
      demo: 'これはデモの値です。', none: 'ボードが接続されていません。先にボードを接続してください。',
      off: { sensor: 'センサーボードは接続されていません。', sound: '音ボードは接続されていません。' },
      stale: { sensor: 'センサーボードから新しい値が届いていません。', sound: '音ボードから新しい値が届いていません。' },
      soil: (v, i) => `土の水分は${v}パーセント、${['乾いています。水やりをしてください', 'ちょうど良いです', '湿りすぎです。水やりを控えてください'][i]}。`,
      temp: (v, i) => `気温は${v}度、${['寒いです', '快適です', '暑いです'][i]}。`,
      hum: (v, i) => `湿度は${v}パーセント、${['乾燥しています', '快適です', '高めです'][i]}。`,
      co2: (v, i) => `シーオーツーは${v}ピーピーエム、${['良好です', 'やや高めです。そろそろ換気してください', '高いです。換気してください', '非常に高いです。すぐに換気してください'][i]}。`,
      noSoil: '土の水分は測定できていません。', noAir: '気温、湿度、シーオーツーは測定できていません。',
      micOff: 'マイクは停止中です。', micFault: 'マイクに異常があります。', wait: '虫の音は準備中です。', quiet: '虫の音は聞こえません。',
      insect: (n, p) => `${n}の音が聞こえます。${p ? `確信度は${p}パーセントです。` : ''}`,
      other: (n) => `${n}が聞こえます。虫ではありません。`,
      maybe: (n) => `${n}かもしれません。まだ確定できません。`, or: 'か', minus: 'マイナス',
    },
    en: {
      demo: 'These are demo values. ', none: 'No board is connected. Please connect the boards first.',
      off: { sensor: 'The sensor board is not connected. ', sound: 'The sound board is not connected. ' },
      stale: { sensor: 'There is no new data from the sensor board. ', sound: 'There is no new data from the sound board. ' },
      soil: (v, i) => `Soil moisture is ${v} percent, ${['dry. Please water the plant', 'just right', 'too wet. Please water less'][i]}. `,
      temp: (v, i) => `Temperature is ${v} degrees Celsius, ${['cold', 'comfortable', 'hot'][i]}. `,
      hum: (v, i) => `Humidity is ${v} percent, ${['dry air', 'comfortable', 'humid'][i]}. `,
      co2: (v, i) => `C O 2 is ${v} parts per million, ${['good', 'a bit high. Open a window soon', 'high. Please open a window', 'very high. Open a window now'][i]}. `,
      noSoil: 'Soil moisture is not being measured. ', noAir: 'Temperature, humidity and C O 2 are not being measured. ',
      micOff: 'The microphones are off. ', micFault: 'There is a microphone fault. ', wait: 'Insect detection is starting. ', quiet: 'No insects heard. ',
      insect: (n, p) => `Insect heard: ${n}${p ? `, ${p} percent sure` : ''}. `,
      other: (n) => `I can hear: ${n}. Not an insect. `,
      maybe: (n) => `It might be: ${n}. Not sure yet. `, or: ' or ', minus: 'minus ',
    },
  };
  const ok = (v) => Number.isFinite(v);

  function sound(w, s) {
    const say = (c) => I18N.name(c).split(/\s*[\/・]\s*/).join(w.or);
    if (s.audio === 'fault') return w.micFault;
    if (s.insect === 'off' || s.audio === 'off' || !('insect' in s)) return w.micOff;
    if (s.buzz === 'MQ' || s.buzz === 'HF') return w.maybe(s.buzz === 'MQ' ? (I18N.lang === 'ja' ? '蚊' : 'Mosquito') : (I18N.lang === 'ja' ? 'ハエ' : 'Housefly'));
    if (s.insect === 'wait' || s.insect === null) return w.wait;
    if (s.insect === 'BG') return w.quiet;
    if (s.insect === 'maybe') {
      const n = (s.maybe || []).filter((c) => I18N.hasName(c)).map(say);
      return n.length ? w.maybe(n.join(w.or)) : w.quiet;
    }
    if (!I18N.hasName(s.insect)) return w.quiet;
    return I18N.isInsect(s.insect) ? w.insect(say(s.insect), s.insect_pct) : w.other(say(s.insect));
  }

  function buildSpeech(d) {
    const w = W[I18N.lang] || W.ja;
    const num = (v, digits) => {
      const n = Number(v.toFixed(digits));          // 38.0 is read as 38
      return (n < 0 ? w.minus : '') + Math.abs(n);
    };
    if (!d.demo && !d.sensor.on && !d.sound.on) return w.none;
    let out = d.demo ? w.demo : '';
    if (!d.sensor.on) out += w.off.sensor;
    else if (!d.sensor.fresh) out += w.stale.sensor;
    else {
      const s = d.sensor.s, air = s.scd !== 'none';
      out += ok(s.soil_pct) ? w.soil(num(s.soil_pct, 1), LIMITS.soil(s.soil_pct)) : w.noSoil;
      if (!air || (!ok(s.temp_C) && !ok(s.rh_pct) && !ok(s.co2_ppm))) out += w.noAir;
      else {
        if (ok(s.temp_C)) out += w.temp(num(s.temp_C, 1), LIMITS.temp(s.temp_C));
        if (ok(s.rh_pct)) out += w.hum(num(s.rh_pct, 1), LIMITS.hum(s.rh_pct));
        if (ok(s.co2_ppm)) out += w.co2(num(s.co2_ppm, 0), LIMITS.co2(s.co2_ppm));
      }
    }
    if (!d.sound.on) out += w.off.sound;
    else if (!d.sound.fresh) out += w.stale.sound;
    else out += sound(w, d.sound.s);
    return out.trim();
  }
  root.buildSpeech = buildSpeech;
})(globalThis);
