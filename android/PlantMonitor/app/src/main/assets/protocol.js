/* Snapshot decoder for BluetoothMonitor.h. Incomplete frames never become readings.
   Two boards send snapshots (use one decoder per board link so their lines never mix):
     role=sensor : soil + SCD40 values, scd/sd/rtc/up, then audio=none
     role=sound  : 4 mic levels, sd/rtc/up, insect/insect_pct/maybe/buzz, then audio=...
   A snapshot without role= comes from the older one-board firmware (all values).
   Status and insect lines are optional so older firmware still decodes.
   Between snapshots the boards (firmware v18+) send fast lines, passed to onLive at once:
     m=-40,-52,-61,-35   mic levels, about 12 times a second
     s=38.6,405          soil % and ADC value, when it changes (sensor board, v19+)
     e=772,26.8,42.3     CO2, temperature, humidity, the moment they are measured (v19+)
     i=KO,91 | i=?TK+TO,60 (not sure) | i=!MQ,0 (wing beat) | i=wait,0 | i=off,0 */
(function(root){
  const sensorFields=['soil_pct','soil_V','soil_raw','temp_C','rh_pct','co2_ppm'];
  const soundFields=['micA_dBFS','micB_dBFS','micC_dBFS','micD_dBFS'];
  const fields=[...sensorFields,...soundFields];
  const required={sensor:sensorFields,sound:soundFields,legacy:fields};
  const statusWords={scd:['none','start','warm','ok','stale'],rtc:['none','board','rx8130'],buzz:['off','none','MQ','HF']};
  const audioWords=['off','listening','recording','fault','none'];
  // sound / insect codes sent by the board (InsectAI.h insectCodes) + 'maybe' (not sure: see maybe=)
  const insectCodes=['BG','KO','AO','HA','FL','KT','SE','AB','KU','TK','NI','HI','MI','KN','KG',
    'TO','SH','SZ','MO','KM','TN','MB','HR','KB','AP','KZ','TT','SM','BI','FR','HV','MA','RW','maybe','wait','off'];
  const liveNumbers={s:['soil_pct','soil_raw'],e:['co2_ppm','temp_C','rh_pct']};
  function parseLive(key,value){
    if(liveNumbers[key]){
      const names=liveNumbers[key],v=value.split(',');
      return v.length===names.length&&v.every(x=>/^-?\d+(\.\d+)?$/.test(x))?Object.fromEntries(names.map((f,i)=>[f,Number(v[i])])):null;
    }
    if(key==='m'){
      const v=value.split(',');
      return v.length===4&&v.every(x=>/^-?\d+$/.test(x))?Object.fromEntries(soundFields.map((f,i)=>[f,Number(v[i])])):null;
    }
    const m=/^([?!]?)([A-Za-z+]+),(\d+)$/.exec(value);if(!m)return null;
    const pct=Number(m[3]),base={maybe:[],buzz:'none',insect_pct:pct};
    if(m[1]==='!')return m[2]==='MQ'||m[2]==='HF'?{...base,insect:'BG',buzz:m[2]}:null;
    if(m[1]==='?'){const c=m[2].split('+').filter(x=>insectCodes.includes(x));return c.length?{...base,insect:'maybe',maybe:c}:null;}
    if(!insectCodes.includes(m[2]))return null;
    return m[2]==='off'?{...base,insect:'off',buzz:'off',insect_pct:null}:{...base,insect:m[2]};
  }
  class SnapshotDecoder{
    constructor(onSample,onLive){this.onSample=onSample;this.onLive=onLive||null;this.reset();}
    reset(){this.buffer='';this.pending=null;this.started=0;}
    feed(text,now=Date.now()){
      if(this.pending&&now-this.started>15000)this.pending=null;
      this.buffer+=text;
      if(this.buffer.length>2048){this.reset();return;}
      let end;
      while((end=this.buffer.indexOf('\n'))>=0){
        const line=this.buffer.slice(0,end).trim();this.buffer=this.buffer.slice(end+1);
        const split=line.indexOf('=');if(split<0)continue;
        const key=line.slice(0,split),value=line.slice(split+1);
        if(key==='sample'){
          this.pending=/^\d+$/.test(value)?{sample:Number(value)}:null;this.started=now;continue;
        }
        if(key==='m'||key==='i'||key==='s'||key==='e'){const live=parseLive(key,value);if(live&&this.onLive)this.onLive(live,now);continue;}
        if(!this.pending)continue;
        if(key==='role'){
          if(value==='sensor'||value==='sound')this.pending.role=value;else this.pending=null;
        }else if(fields.includes(key)){
          if(value==='NA')this.pending[key]=null;
          else if(/^-?\d+(\.\d+)?$/.test(value)&&Number.isFinite(Number(value)))this.pending[key]=Number(value);
          else this.pending=null;
        }else if(key in statusWords){
          if(statusWords[key].includes(value))this.pending[key]=value;
        }else if(key==='sd'){
          if(value==='off'||value==='wait'||/^(log|sounds)\d?\.csv$/i.test(value))this.pending.sd=value;
        }else if(key==='up'){
          if(/^\d+$/.test(value))this.pending.up=Number(value);
        }else if(key==='clk'){           // the board's clock, YYMMDDhhmmss (firmware v24+)
          if(/^\d{12}$/.test(value)){this.pending.clk=value;this.pending.clkAt=now;}
        }else if(key==='insect'){
          this.pending.insect=insectCodes.includes(value)?value:null;
        }else if(key==='insect_pct'){
          this.pending.insect_pct=/^\d+$/.test(value)?Number(value):null;
        }else if(key==='maybe'){
          this.pending.maybe=value==='-'?[]:value.split(',').filter(c=>insectCodes.includes(c));
        }else if(key==='audio'){
          const role=this.pending.role||'legacy';
          if(audioWords.includes(value)&&required[role].every(k=>Object.prototype.hasOwnProperty.call(this.pending,k)))
          {const sample={...this.pending,role,audio:value,time:now};
            this.onSample(sample);
            if(typeof root.dispatchEvent==='function'&&typeof CustomEvent==='function')
              root.dispatchEvent(new CustomEvent('spresense-sample',{detail:sample}));}
          this.pending=null;
        }
      }
    }
  }
  root.SnapshotDecoder=SnapshotDecoder;
  if(typeof module!=='undefined')module.exports={SnapshotDecoder,fields,sensorFields,soundFields,statusWords,insectCodes};
})(globalThis);
