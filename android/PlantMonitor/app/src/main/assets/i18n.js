/* Text for the dashboard: Japanese (default) and English. t('key', {n: 3}) fills {n}. */
(function (root) {
  const T = {
    ja: {
      title: '植物モニター', chipSensor: 'センサー', chipSound: '音', settings: '設定',
      sensorBoard: 'センサーボード', soundBoard: '音ボード', connect: '接続する', connectBoard: '{b}を接続', disconnect: '切断',
      soil: '土の水分', temp: '気温', hum: '湿度', r5: '5分', r30: '30分', r60: '1時間',
      emptyChart: '最初のデータが届くとグラフが始まります', min: '最小 {v}', max: '最大 {v}',
      hearing: 'いま聞こえる音', recent: '最近聞こえた音', mics: 'マイク 4本', noneYet: 'まだありません',
      status: '接続と機器の状態', statConnected: '接続時間', statReadings: '受信数', statReceived: '受信率', statUptime: '稼働時間 センサー・音',
      language: '言語', theme: 'テーマ', auto: '自動', light: 'ライト', dark: 'ダーク', design: 'デザイン',
      dGlass: 'ガラス', dA: 'やさしいカード', dB: 'シンプル', dC: '色タイル', other: 'その他',
      export: 'データを書き出す (CSV)', demo: 'デモ表示', demoStop: 'デモを止める', help: '接続のヘルプ',
      helpApp: 'Bluetoothをオンにして「接続する」を押し、「付近のデバイス」(Android 12以降) または位置情報 (Android 11以前) を許可してください。PLANT-SENSOR と PLANT-SOUND を自動で探し、それぞれに接続します。片方が止まっていても、もう片方は表示されます。先に nRF Connect を閉じてください (各ボードは同時に1つの接続だけ)。書き出したCSVは Downloads/PlantMonitor に保存されます。',
      helpWeb: 'Android の Chrome で HTTPS のページを開いてください。「ボードを接続」を押すたびに1台ずつ選びます (PLANT-SENSOR → PLANT-SOUND)。',
      // states
      notConnected: '未接続', searching: '探しています…', connecting: '接続中…', live: '接続中', liveRssi: '接続中 · {r} dBm',
      noData: '接続中 · 新しいデータなし', waitingFirst: '接続中 · 最初のデータ待ち', notFound: '見つかりません', lostRetry: '切断 · 再接続中 ({n}/{m})',
      lostGiveUp: '切断 · 近づけて「接続する」', demoMode: 'デモ', starting: 'Bluetooth起動中…',
      // banner
      bOkTitle: 'すべて正常', bOkText: '水やりは不要です ・ 空気もきれいです',
      bConnTitle: 'ボードに接続してください', bConnText: '「接続する」を押すと2台のボードを探します',
      bDemoTitle: 'デモ表示中', bDemoText: 'この数値は作り物です。ボードの値ではありません。',
      bStaleTitle: '新しいデータが届いていません', bStaleText: 'スマホをボードに近づけてください',
      co2Now: 'すぐに換気してください', co2Vent: '換気してください', co2Soon: 'そろそろ換気を', co2Why: 'CO2 が {v} ppm です。窓を開けると下がります',
      hot: '暑すぎます', cold: '寒すぎます', tempWhy: '気温 {v}℃', dryAir: '空気が乾燥しています', humid: '湿度が高めです', humWhy: '湿度 {v}%',
      drySoil: '土が乾いています・水やりを', wetSoil: '水のやりすぎに注意', soilWhy: '土の水分 {v}%',
      noScd: 'CO2センサーが見つかりません', noScdWhy: 'センサーボードの配線を確認してください', noSd: 'SDカードが記録していません', noSdWhy: '{b}のカードを確認してください',
      micFault: 'マイクに異常があります', micFaultWhy: '音ボードの画面で「録音する」を開くか、リセットしてください',
      boardSearching: '{b}を探しています…', boardSearchingWhy: '電源が入っているか確認してください', boardMissing: '{b}が接続されていません', boardMissingWhy: '電源を確認して「接続する」を押してください', more: '（ほか{n}件）',
      // pills
      pDry: '乾いている', pJust: 'ちょうど良い', pWet: '湿りすぎ', pCold: '寒い', pHot: '暑い', pComfy: '快適', pDryAir: '乾燥', pHumid: '多湿',
      pGood: '良好', pBitHigh: 'やや高め', pHigh: '高い', pVeryHigh: '非常に高い', pNoSensor: 'センサーなし',
      // insect
      micOff: 'マイク停止中', micOffWhy: 'ボードはいま聞いていません', listening: '聞いています', listeningWhy: '背景の音だけです。虫は確信できた時だけ名前を出します。',
      warmup: '準備中…', warmupWhy: 'マイクが始まってから約1秒で結果が出ます', maybe: '{n} かも', maybeWhy: 'まだ確定できません（よく似た音の候補）',
      sure: '確信度 {p}%', notInsect: '虫ではない音', since: '{t}から', unknownCode: '不明な音コード "{c}"', mqTest: '蚊？（テスト中）', hfTest: 'ハエ？（テスト中）',
      micOn: '● 動作中', micStopped: '停止', micFaultShort: '異常', recording: '● 録音中',
      // status tiles
      tSoil: '土壌センサー', tScd: 'CO₂センサー (SCD40)', tMics: 'マイク', tSdSensor: 'SD・センサー', tRtcSensor: '時計・センサー', tLinkSensor: 'Bluetooth・センサー',
      tSdSound: 'SD・音', tRtcSound: '時計・音', tLinkSound: 'Bluetooth・音',
      sMeasuring: '測定中', sWarm: '準備中（最初の値まで約5秒）', sStart: '測定を開始中', sStale: '10秒以上新しい値なし', sNone: '未検出・配線/電源を確認', sNoData: 'データなし',
      sRx: 'RX8130 · 正確', sBoardClock: '内蔵時計 · 電源を抜くとリセット', sNoClock: '時計なし', sLogging: '{f} に記録中', sSdOff: '記録していません · カードを確認', sSdWait: '起動60秒後から記録',
      sListen: '聞いています', sRec: '● SDに録音中', sMicOff: '停止 · Bluetooth後に起動', sFault: '異常 · リセットしてください', sUnknown: '不明 · スケッチを更新',
      sReading: '測定中 · ADC {a}', sLimit: '{e}の校正限界 · ADC {a}', sDryEnd: '乾燥', sWetEnd: '湿潤', sOld: '（前回の値）',
      sumWait: 'ボード待ち', sumOk: 'すべて正常', sumProb: '問題 {n}件', sumWarn: '注意 {n}件',
      aWeak: '{b}の電波が弱いです ({r} dBm)。近づけてください。', aDrop: '受信できたのは {p}% だけです。接続が不安定です。', aOk: 'すべて正常です。',
      aRestart: '{b}が {t} に再起動しました（電源・リセット・異常）。', aLost: '{b}との接続が {t} に切れました。', aExport: '{t} に書き出しました。',
      connected: '{n} に接続しました。1回分のデータに約1〜2秒かかります。', legacy: '（旧1台版ファームウェア）',
      allowNearby: '「付近のデバイス」(古いAndroidでは位置情報) を許可してください。', searchingBoth: '2台を探しています… nRF Connect は閉じてください。',
      lostAll: 'ボードとの接続が切れました。近づけて「接続する」を押してください。', disconnected: '切断しました。データはこの画面を閉じるまで残ります。',
      nothingToExport: 'まだ書き出すデータがありません。', notPlant: 'それは植物モニターのボードではありません。', noDevice: '選ばれませんでした。一覧にない時は nRF Connect を閉じ、ボードをリセットしてください。',
      cantConnect: '接続できません: {e}', httpsOnly: 'このページは HTTPS で開く必要があります。', noWebBt: 'このブラウザは Web Bluetooth に未対応です。Android の Chrome を使ってください。',
      demoStopped: 'デモを止めました。デモの値は消しました。'
    },
    en: {
      title: 'Plant Monitor', chipSensor: 'Sensor', chipSound: 'Sound', settings: 'Settings',
      sensorBoard: 'Sensor board', soundBoard: 'Sound board', connect: 'Connect', connectBoard: 'Connect {b}', disconnect: 'Disconnect',
      soil: 'Soil', temp: 'Temperature', hum: 'Humidity', r5: '5 min', r30: '30 min', r60: '1 hour',
      emptyChart: 'Your graph starts with the first reading.', min: 'MIN {v}', max: 'MAX {v}',
      hearing: 'Hearing now', recent: 'Heard recently', mics: '4 microphones', noneYet: 'Nothing yet',
      status: 'Connection & device status', statConnected: 'Connected', statReadings: 'Readings', statReceived: 'Received', statUptime: 'Uptime sensor · sound',
      language: 'Language', theme: 'Theme', auto: 'Auto', light: 'Light', dark: 'Dark', design: 'Design',
      dGlass: 'Glass', dA: 'Soft cards', dB: 'Simple', dC: 'Colour tiles', other: 'More',
      export: 'Export data (CSV)', demo: 'Demo data', demoStop: 'Stop demo', help: 'Connection help',
      helpApp: 'Turn on Bluetooth, tap Connect and allow "Nearby devices" (Android 12+) or Location (Android 11 and older). The app finds PLANT-SENSOR and PLANT-SOUND by itself and keeps a link to each; if one board is off, the other still shows. Close nRF Connect first (each board accepts one connection). CSV exports go to Downloads/PlantMonitor.',
      helpWeb: 'Use Chrome on Android and open this page over HTTPS. Each tap on "Connect a board" adds one board (PLANT-SENSOR, then PLANT-SOUND).',
      notConnected: 'Not connected', searching: 'Searching…', connecting: 'Connecting…', live: 'Live', liveRssi: 'Live · {r} dBm',
      noData: 'Connected · no new data', waitingFirst: 'Connected · waiting for first reading', notFound: 'Not found', lostRetry: 'Lost · reconnecting ({n}/{m})',
      lostGiveUp: 'Lost · move closer, tap Connect', demoMode: 'Demo', starting: 'Starting Bluetooth…',
      bOkTitle: 'All good', bOkText: 'No need to water · the air is fresh',
      bConnTitle: 'Connect your boards', bConnText: 'Tap Connect to find both boards',
      bDemoTitle: 'Demo data', bDemoText: 'These numbers are made up, not from your boards.',
      bStaleTitle: 'No new data', bStaleText: 'Move the phone closer to the boards',
      co2Now: 'Open a window now', co2Vent: 'Please open a window', co2Soon: 'Open a window soon', co2Why: 'CO2 is {v} ppm. Fresh air brings it down',
      hot: 'Too hot for the plant', cold: 'Too cold for the plant', tempWhy: 'Temperature {v}°C', dryAir: 'The air is dry', humid: 'Humidity is high', humWhy: 'Humidity {v}%',
      drySoil: 'Soil is dry - water the plant', wetSoil: 'Soil is very wet - water less', soilWhy: 'Soil moisture {v}%',
      noScd: 'CO2 sensor not found', noScdWhy: 'Check its wires on the sensor board', noSd: 'An SD card is not logging', noSdWhy: 'Check the card in the {b}',
      micFault: 'Microphone fault', micFaultWhy: 'Open the recorder on the sound board or reset it',
      boardSearching: 'Looking for the {b}…', boardSearchingWhy: 'Check that it is switched on', boardMissing: '{b} is not connected', boardMissingWhy: 'Check it is on, then tap Connect', more: ' (+{n} more)',
      pDry: 'Dry', pJust: 'Just right', pWet: 'Too wet', pCold: 'Cold', pHot: 'Hot', pComfy: 'Comfortable', pDryAir: 'Dry air', pHumid: 'Humid',
      pGood: 'Good', pBitHigh: 'A bit high', pHigh: 'High', pVeryHigh: 'Very high', pNoSensor: 'No sensor',
      micOff: 'Microphone off', micOffWhy: 'The board is not listening right now.', listening: 'Listening', listeningWhy: 'Only background sound. An insect is named only when the board is sure.',
      warmup: 'Starting…', warmupWhy: 'The first result comes about 1 second after the mic starts.', maybe: '{n}?', maybeWhy: 'Not sure yet - these sound alike',
      sure: 'Sure {p}%', notInsect: 'Not an insect', since: 'since {t}', unknownCode: 'Unknown sound code "{c}"', mqTest: 'Mosquito? (test)', hfTest: 'Housefly? (test)',
      micOn: '● On', micStopped: 'Off', micFaultShort: 'Fault', recording: '● Recording',
      tSoil: 'Soil probe', tScd: 'CO₂ sensor (SCD40)', tMics: 'Microphones', tSdSensor: 'SD · sensor', tRtcSensor: 'Clock · sensor', tLinkSensor: 'Bluetooth · sensor',
      tSdSound: 'SD · sound', tRtcSound: 'Clock · sound', tLinkSound: 'Bluetooth · sound',
      sMeasuring: 'Measuring', sWarm: 'Warming up (first value ~5 s)', sStart: 'Starting measurements', sStale: 'No new value for 10 s', sNone: 'Not found · check wiring / power', sNoData: 'No data',
      sRx: 'RX8130 · keeps time', sBoardClock: 'Board clock · resets when unplugged', sNoClock: 'No clock', sLogging: 'Logging to {f}', sSdOff: 'Not logging · check the card', sSdWait: 'Logging starts after 60 s',
      sListen: 'Listening', sRec: '● Recording to SD', sMicOff: 'Off · starts after Bluetooth', sFault: 'Fault · reset the board', sUnknown: 'Unknown · update the sketch',
      sReading: 'Reading · ADC {a}', sLimit: 'At {e} calibration limit · ADC {a}', sDryEnd: 'dry', sWetEnd: 'wet', sOld: ' (last known)',
      sumWait: 'Waiting for the boards', sumOk: 'All systems normal', sumProb: '{n} problem(s)', sumWarn: '{n} warning(s)',
      aWeak: 'Weak signal from the {b} ({r} dBm). Move the phone closer.', aDrop: 'Only {p}% of readings arrived. A link is dropping data.', aOk: 'All systems normal.',
      aRestart: '{b} restarted at {t} (power, reset or a crash).', aLost: '{b} link lost at {t}.', aExport: 'Exported at {t}.',
      connected: 'Connected to {n}. A full reading takes about 1–2 seconds.', legacy: ' (one-board firmware)',
      allowNearby: 'Allow "Nearby devices" (or Location on older Android) so the app can find the boards.', searchingBoth: 'Searching for both boards… close nRF Connect.',
      lostAll: 'Lost the boards. Move the phone closer, then tap Connect.', disconnected: 'Disconnected. Your readings stay until you close the app.',
      nothingToExport: 'Nothing to export yet.', notPlant: 'That device is not one of the plant boards.', noDevice: 'No device chosen. If a board was not listed, close nRF Connect and reset the board.',
      cantConnect: 'Could not connect: {e}', httpsOnly: 'This page must be opened over HTTPS.', noWebBt: 'This browser has no Web Bluetooth. Use Chrome on Android.',
      demoStopped: 'Demo stopped. Demo readings were cleared.'
    },
  };
  // Sound / insect names [English, Japanese]
  const NAMES = {BG:['No insects','虫なし'],KO:['Cricket','コオロギ'],AO:['Tree cricket','アオマツムシ'],HA:['Bee / hornet','ハチ'],
    FL:['Fly','ハエ・羽虫'],MO:['Mosquito','カ'],TO:['Migratory locust','トノサマバッタ'],SH:['Longheaded grasshopper','ショウリョウバッタ'],SZ:['Bell cricket','スズムシ'],KT:['Grasshopper / katydid','キリギリス・バッタ'],SE:['Cicada','セミ'],
    AB:['Large brown cicada','アブラゼミ'],KU:['Bear cicada','クマゼミ'],TK:['Tsukutsuku-boshi','ツクツクボウシ'],NI:['Kaempfer cicada','ニイニイゼミ'],
    HI:['Higurashi','ヒグラシ'],MI:['Robust cicada','ミンミンゼミ'],KN:['Flower chafer','カナブン'],KG:['Chafer beetle','コガネムシ'],
    KM:['Stink bug','カメムシ'],TN:['Ladybird','テントウムシ'],MB:['Bumblebee','マルハナバチ'],HR:['Hoverfly','ヒラタアブ'],
    KB:['Fungus gnat','キノコバエ'],AP:['Aphid','アブラムシ'],KZ:['Whitefly','コナジラミ'],TT:['Tomato leafminer','トマトキバガ'],
    SM:['Aphid midge','ショクガタマバエ'],BI:['Bird','鳥'],FR:['Frog','カエル'],HV:['People talking','人の声'],MA:['Machine','機械音'],RW:['Rain / wind','雨・風']};
  const INSECTS = new Set(['TO','SH','SZ','MO','KO','AO','HA','FL','KT','SE','AB','KU','TK','NI','HI','MI','KN','KG','KM','TN','MB','HR','KB','AP','KZ','TT','SM']);
  const I18N = {
    lang: 'ja',
    t(key, vars) {
      let s = (T[I18N.lang] && T[I18N.lang][key]) || T.ja[key] || key;
      if (vars) for (const k in vars) s = s.split('{' + k + '}').join(vars[k]);
      return s;
    },
    name(code) { const n = NAMES[code]; return n ? (I18N.lang === 'ja' ? n[1] : n[0]) : code; },
    isInsect(code) { return INSECTS.has(code); },
    hasName(code) { return !!NAMES[code]; },
    keys: T,
  };
  root.I18N = I18N;
  if (typeof module !== 'undefined') module.exports = I18N;
})(globalThis);
