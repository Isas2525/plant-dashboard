/* Snapshot decoder for BluetoothMonitor.h. Incomplete frames never become readings.
   Two boards send snapshots (use one decoder per board link so their lines never mix):
     role=sensor : soil + SCD40 values, scd/sd/rtc/up, then audio=none
     role=sound  : 4 mic levels, sd/rtc/up, insect/insect_pct/maybe/buzz, then audio=...
   A snapshot without role= comes from the older one-board firmware (all values).
   Status and insect lines are optional so older firmware still decodes. */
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
  class SnapshotDecoder{
    constructor(onSample){this.onSample=onSample;this.reset();}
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
