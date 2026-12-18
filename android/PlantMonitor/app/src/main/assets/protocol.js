/* Snapshot decoder for BluetoothMonitor.h. Incomplete frames never become readings.
   Status lines (scd, sd, rtc, up) and the insect lines (insect, insect_pct, maybe) are optional
   so older firmware still decodes. */
(function(root){
  const fields=['soil_pct','soil_V','soil_raw','temp_C','rh_pct','co2_ppm','micA_dBFS','micB_dBFS','micC_dBFS','micD_dBFS'];
  const statusWords={scd:['none','start','warm','ok','stale'],rtc:['none','board','rx8130']};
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
        if(fields.includes(key)){
          if(value==='NA')this.pending[key]=null;
          else if(/^-?\d+(\.\d+)?$/.test(value)&&Number.isFinite(Number(value)))this.pending[key]=Number(value);
          else this.pending=null;
        }else if(key in statusWords){
          if(statusWords[key].includes(value))this.pending[key]=value;
        }else if(key==='sd'){
          if(value==='off'||value==='wait'||/^log\d?\.csv$/i.test(value))this.pending.sd=value;
        }else if(key==='up'){
          if(/^\d+$/.test(value))this.pending.up=Number(value);
        }else if(key==='insect'){
          this.pending.insect=insectCodes.includes(value)?value:null;
        }else if(key==='insect_pct'){
          this.pending.insect_pct=/^\d+$/.test(value)?Number(value):null;
        }else if(key==='maybe'){
          this.pending.maybe=value==='-'?[]:value.split(',').filter(c=>insectCodes.includes(c));
        }else if(key==='audio'){
          if(['off','listening','recording','fault'].includes(value)&&fields.every(k=>Object.prototype.hasOwnProperty.call(this.pending,k)))
          {const sample={...this.pending,audio:value,time:now};
            this.onSample(sample);
            if(typeof root.dispatchEvent==='function'&&typeof CustomEvent==='function')
              root.dispatchEvent(new CustomEvent('spresense-sample',{detail:sample}));}
          this.pending=null;
        }
      }
    }
  }
  root.SnapshotDecoder=SnapshotDecoder;
  if(typeof module!=='undefined')module.exports={SnapshotDecoder,fields,statusWords,insectCodes};
})(globalThis);
