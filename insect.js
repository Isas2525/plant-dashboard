/* Insect identification panel. Listens to complete snapshots from protocol.js. */
(function(){
  const names={BG:['No insects','虫なし'],KO:['Cricket','コオロギ'],AO:['Tree cricket','アオマツムシ'],HA:['Bee / hornet','ハチ'],
    FL:['Fly','ハエ'],MO:['Mosquito','カ'],TO:['Migratory locust','トノサマバッタ'],SH:['Oriental longheaded grasshopper','ショウリョウバッタ'],SZ:['Bell cricket','スズムシ'],KT:['Grasshopper / katydid','キリギリス・バッタ'],SE:['Cicada','セミ'],
    AB:['Large brown cicada','アブラゼミ'],KU:['Bear cicada','クマゼミ'],TK:['Tsukutsuku-boshi cicada','ツクツクボウシ'],NI:['Kaempfer cicada','ニイニイゼミ'],
    HI:['Higurashi cicada','ヒグラシ'],MI:['Robust cicada','ミンミンゼミ'],KN:['Kanabun (flower chafer)','カナブン'],KG:['Koganemushi (chafer beetle)','コガネムシ'],
    KM:['Stink bug','カメムシ'],TN:['Ladybird','テントウムシ'],MB:['Bumblebee','マルハナバチ'],HR:['Hoverfly','ヒラタアブ'],
    KB:['Fungus gnat','キノコバエ'],AP:['Aphid','アブラムシ'],KZ:['Whitefly','コナジラミ'],TT:['Tomato leafminer moth','トマトキバガ'],
    SM:['Aphid midge','ショクガタマバエ'],
    BI:['Bird','鳥'],FR:['Frog','カエル'],HV:['People talking','人の声'],MA:['Machine','機械音'],RW:['Rain / wind','雨・風']};
  const insects=new Set(['TO','SH','SZ','MO','KO','AO','HA','FL','KT','SE','AB','KU','TK','NI','HI','MI','KN','KG','KM','TN','MB','HR','KB','AP','KZ','TT','SM']);
  const el=id=>document.getElementById(id);
  let last=0;
  function show(name,detail,pill,cls){
    el('insectName').textContent=name;el('insectDetail').textContent=detail;
    const p=el('insectPill');p.textContent=pill;p.className='pill'+(cls?' '+cls:'');
  }
  globalThis.addEventListener('spresense-sample',e=>{
    const s=e.detail;if(s.role==='sensor')return;   // the sensor board has no mics
    last=Date.now();
    if(!('insect' in s)){show('Insect identification','This board firmware has no classifier yet.','Not active');return;}
    if(s.insect==='off'){show('Microphone off','The board is not listening right now.','Off');return;}
    if(s.insect==='wait'||s.insect===null){show('Listening…','The first result appears about 1 second after the mic starts.','Starting');return;}
    if(s.insect==='maybe'){
      const L=(s.maybe||[]).filter(c=>names[c]);
      show(`${L.map(c=>names[c][1]).join('・')} かもしれません`,`Not sure which: ${L.map(c=>names[c][0]).join(' / ')}. These sound alike to the classifier.`,'Maybe','maybe');return;}
    if(!names[s.insect]){show(`Unknown sound code "${s.insect}"`,'The board firmware is newer than this page.','?');return;}
    const [en,ja]=names[s.insect];const pct=s.insect_pct==null?'':` · ${s.insect_pct}%`;
    if(s.insect==='BG')show(`${en} (${ja})`,'Only background sound right now. An insect is named only when the board is very sure; otherwise it lists the likely ones.','Listening');
    else if(!insects.has(s.insect))show(`${en} (${ja})${pct}`,'Not an insect: the classifier recognised this sound so it is not mistaken for one.','Other sound');
    else show(`${en} (${ja})${pct}`,'Heard by the on-board classifier (about the last 2 seconds of sound).','Detected',s.insect==='HA'?'alert':'found');
  });
  setInterval(()=>{if(last&&Date.now()-last>10000){show('No recent data','Waiting for the sound board…','Stale');last=0;}},2000);
})();
