package com.isas.plantmonitor;
import android.bluetooth.*; import android.bluetooth.le.*; import android.content.Context; import android.os.Handler; import java.util.*;
public class LinkTest {
  static int bad=0; static void ck(String n, boolean ok, Object x){ System.out.println((ok?"PASS ":"FAIL ")+n+(x==null?"":"  -> "+x)); if(!ok)bad++; }
  static final String S="CD:AB:14:06:84:20", N="CD:AB:14:06:84:21";
  static SimBoard sound, sensor; static BoardConnector c; static Map<String,BleManager> m; static Map<String,String> st; static List<String> log, list; static Map<String,Integer> data;
  static void reset(){ Handler.clear(); SimBoard.all.clear(); BluetoothAdapter.typeCache.clear(); BluetoothAdapter.I.bonded.clear(); BluetoothLeScanner.starts.clear(); BluetoothLeScanner.throttled=0; BluetoothGatt.open=0;
    sound=new SimBoard(S,"PLANT-SOUND"); sensor=new SimBoard(N,"PLANT-SENSOR"); fresh(); feed(); }
  static void fresh(){ st=new TreeMap<>(); log=new ArrayList<>(); list=new ArrayList<>(); data=new HashMap<>(); m=new LinkedHashMap<>(); Context x=new Context();
    m.put("sensor", new BleManager(x, l("sensor"), "PLANT-SENSOR", false, 0x21, false)); m.put("sound", new BleManager(x, l("sound"), "PLANT-SOUND", true, 0x20, true));
    c=new BoardConnector(BluetoothAdapter.I, m, new BoardConnector.Listener(){
      public void onStatus(String b,String s,String code,String msg){ st.put(b, code==null?s:s+"/"+code); log.add(b+":"+st.get(b)); }
      public void onListed(String a,String n,Integer r,boolean held){ String k=a+(held?" held":""); if(!list.contains(k))list.add(k); }
      public void onListDone(String code){ list.add("done"+(code==null?"":":"+code)); } }); }
  static BleManager.Listener l(final String b){ return new BleManager.Listener(){ public void onStatus(String s,String code,String msg,String n){ st.put(b, code==null?s:s+"/"+code); log.add(b+":"+st.get(b)); }
      public void onData(String t){ data.merge(b,1,Integer::sum);} public void onRssi(int r){} }; }
  static void feed(){ new Handler(null).postDelayed(new Runnable(){ public void run(){ for(SimBoard b:SimBoard.all) if(b.link!=null&&b.notify&&!b.mute) b.link.push("sample=1\n"); new Handler(null).postDelayed(this,100);} },100); }
  static void both(){ c.connect("sensor",""); c.connect("sound",""); }
  static boolean up(){ return m.get("sensor").isConnected()&&m.get("sound").isConnected(); }
  public static void main(String[] a){
    reset(); both(); Handler.run(4000);
    ck("Connect both: both connected within 4 s, one scan only", up()&&BluetoothLeScanner.starts.size()==1, st+" scans="+BluetoothLeScanner.starts.size());
    ck("data arrives from both", data.getOrDefault("sound",0)>5&&data.getOrDefault("sensor",0)>5, data);
    ck("sound link asks for the fast connection", sound.link.prio==1&&sensor.link.prio==0, null);
    int b0=sound.beats; long worst=0; for(int i=0;i<600;i++){ Handler.run(100); worst=Math.max(worst, Handler.now-sound.lastBeat);} 
    ck("heartbeat about every 2 s for a minute (board limit 8 s)", sound.beats-b0>=28&&worst<2600, (sound.beats-b0)+" beats, longest gap "+worst+" ms");
    ck("still connected, no status noise", up()&&log.stream().filter(s->s.endsWith("connected")).count()==2, log);
    c.disconnect("sound"); Handler.run(500);
    ck("Disconnect: board really free and findable, nothing left open", sound.advertising()&&!sound.leaked&&BluetoothGatt.open==1, "open links "+BluetoothGatt.open);
    c.connect("sound",""); Handler.run(4000); ck("connect again after disconnect", up(), st);
    c.disconnect("sound"); c.connect("sound",""); Handler.run(5000); ck("disconnect then connect at once", up()&&!sound.leaked, st);
    c.disconnect("sound"); c.disconnect("sensor"); Handler.run(2000);
    for(int i=0;i<12;i++){ c.startList(); Handler.run(700); c.stopList(); Handler.run(100);} both(); Handler.run(45000);
    ck("opening the list 12 times never hits Android's scan limit", BluetoothLeScanner.throttled==0, "blocked scans "+BluetoothLeScanner.throttled+", "+log.stream().filter(s->s.contains("scanWait")).findFirst().orElse("no wait message"));
    ck("... and both still connect", up(), st);
    // board held by this phone (old app, nRF Connect, leaked link): not advertising
    reset(); sound.leaked=true; both(); Handler.run(4000); ck("board held by a stuck link on this phone: still connects", up(), st);
    reset(); sound.otherAppHolds=true; c.startList(); Handler.run(500); ck("the list shows a held board too", list.contains(S+" held")&&list.contains(N), list); c.pick("sound",S); Handler.run(3000); ck("picking the held board connects it", m.get("sound").isConnected(), st);
    // app killed and started again
    reset(); both(); Handler.run(4000); Handler.clear(); sound.link=null; sound.leaked=true; sensor.link=null; sensor.leaked=true; fresh(); feed(); both(); Handler.run(5000); ck("app killed and restarted: both connect", up(), st);
    // one board off
    reset(); sensor.power=false; both(); Handler.run(3500); ck("sensor board off: sound board connects without waiting", m.get("sound").isConnected(), st);
    Handler.run(30000); ck("... sensor ends as 'not found'", "error/notFound".equals(st.get("sensor"))&&BluetoothGatt.open==1, st);
    sensor.power=true; c.connect("sensor",""); Handler.run(3000); ck("... and connects when switched on", up(), st);
    // board restarts / silent
    sound.power=false; sound.drop(8); Handler.run(100); ck("board loses power: reported", "disconnected".equals(st.get("sound")), st); 
    c.reconnect("sound",""); Handler.run(6000); sound.power=true; Handler.run(3000); ck("board back after 6 s: reconnects", up(), st);
    sensor.mute=true; Handler.run(18000); ck("board sends nothing for 15 s: link dropped", "disconnected".equals(st.get("sensor")), st); sensor.mute=false; c.reconnect("sensor",""); Handler.run(3000); ck("... and reconnects", up(), st);
    sound.power=false; sound.drop(8); Handler.run(100); c.reconnect("sound",""); Handler.run(13000); ck("no answer: gives up after 12 s, not 30", "disconnected".equals(st.get("sound")), log.get(log.size()-1));
    // broken pairing
    reset(); sound.badKeys=true; c.connect("sound",""); Handler.run(3000); c.reconnect("sound",""); Handler.run(3000); ck("pairing broken: says so instead of looping", "error/pairing".equals(st.get("sound")), st);
    // unseen, but reachable by its fixed (random) address
    reset(); both(); Handler.run(4000); c.disconnect("sound"); Handler.run(100); c.connect("sound",""); c.disconnect("sound"); Handler.run(15000); ck("cancel while searching: nothing connects later", !m.get("sound").isConnected()&&sound.advertising(), st);
    reset(); both(); Handler.run(4000); BluetoothGatt.clock.clear(); m.get("sound").setClock(); m.get("sensor").setClock(); Handler.run(3000);
    ck("clock: one write to each board, no answer wanted, 16 characters", BluetoothGatt.clock.size()==2&&BluetoothGatt.clock.stream().allMatch(z->z.matches("\\S+ 1 t=20\\d{12} @\\d+")), BluetoothGatt.clock);
    b0=sound.beats; for(int i=0;i<30;i++){ m.get("sound").setClock(); Handler.run(1000);} ck("clock writes do not disturb the heartbeat", sound.beats-b0>=13&&up(), sound.beats-b0);
    c.disconnect("sound"); BluetoothGatt.clock.clear(); m.get("sound").setClock(); Handler.run(3000); ck("clock: nothing sent without a link", BluetoothGatt.clock.isEmpty(), null);
    System.out.println("RESULT: "+bad+" failed"); System.exit(bad>0?1:0);
  }
}
