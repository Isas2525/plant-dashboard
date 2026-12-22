package com.isas.plantmonitor; import android.os.Handler; import android.speech.tts.*; import android.media.AudioManager; import java.util.*;
public class SpeakerTest { static List<String> ev=new ArrayList<>(); static int bad=0;
 static void ck(String n,boolean c){System.out.println((c?"PASS ":"FAIL ")+n+(c?"":"  "+ev+" "+TextToSpeech.said)); if(!c)bad++;}
 static Speaker mk(){Handler.clear();ev.clear();TextToSpeech.said.clear();TextToSpeech.initStatus=0;TextToSpeech.langResult=1;TextToSpeech.initMs=400;TextToSpeech.startMs=200;TextToSpeech.open=0;TextToSpeech.made=0;TextToSpeech.speakFails=0;TextToSpeech.voices=null;TextToSpeech.def=null;AudioManager.vol=5;
  return new Speaker(new android.content.Context(),(s,c)->ev.add(s+(c==null?"":":"+c)));}
 static boolean is(String... e){return ev.equals(Arrays.asList(e));}
 public static void main(String[] a){ Speaker s=mk(); s.prepare(); Handler.run(1000); s.speak("こんにちは","ja"); Handler.run(100); ck("nothing before sound",ev.isEmpty()); Handler.run(5000); ck("ja: start, done",is("start","done")&&TextToSpeech.said.get(0).startsWith("ja_JP|"));
  s.speak("hi","en"); Handler.run(5000); ck("en voice",TextToSpeech.said.get(1).startsWith("en_US|"));
  s=mk(); s.prepare(); s.speak("x","ja"); Handler.run(9000); ck("tap before engine is ready",is("start","done"));
  s=mk(); s.speak("x","ja"); Handler.run(1000); s.stop(); Handler.run(9000); ck("stop button: done once",is("start","done"));
  s=mk(); s.speak("x","ja"); s.stop(); Handler.run(9000); ck("stop before engine ready: silent",is("done")&&TextToSpeech.said.isEmpty());
  s=mk(); s.speak("x","ja"); Handler.run(1000); s.stop(); s.speak("y","ja"); Handler.run(9000); ck("stop then again: old callback ignored",is("start","done","start","done"));
  s=mk(); TextToSpeech.initStatus=-1; s.speak("x","ja"); Handler.run(9000); ck("no engine",is("error:noEngine")); TextToSpeech.initStatus=0; ev.clear(); s.speak("x","ja"); Handler.run(9000); ck("works after installing engine",is("start","done"));
  s=mk(); TextToSpeech.langResult=-1; s.speak("x","ja"); Handler.run(9000); ck("voice missing",is("error:noVoice")); TextToSpeech.langResult=1; ev.clear(); s.speak("x","ja"); Handler.run(9000); ck("works after installing voice",is("start","done"));
  s=mk(); AudioManager.vol=0; s.speak("x","ja"); Handler.run(9000); ck("volume 0",is("error:muted")&&TextToSpeech.said.isEmpty());
  s=mk(); TextToSpeech.initMs=-1; s.speak("x","ja"); Handler.run(20000); ck("engine never answers",is("error:noEngine"));
  s=mk(); TextToSpeech.startMs=-1; s.speak("x","ja"); Handler.run(20000); ck("speech never starts",is("error:failed"));
  s=mk(); s.prepare(); Handler.run(1000); TextToSpeech.speakFails=1; s.speak("x","ja"); Handler.run(9000); ck("dead engine is restarted once",is("start","done")&&TextToSpeech.made==2);
  s=mk(); TextToSpeech.speakFails=5; s.speak("x","ja"); Handler.run(9000); ck("engine keeps failing",is("error:failed")&&TextToSpeech.made==2);
  s=mk(); TextToSpeech.def=new Voice("net",Locale.JAPAN,500,true); TextToSpeech.voices=new HashSet<>(Arrays.asList(TextToSpeech.def,new Voice("en-local",Locale.US,500,false),new Voice("ja-missing",Locale.JAPAN,500,false,"notInstalled"),new Voice("ja-local",Locale.JAPAN,300,false))); s.speak("x","ja"); Handler.run(9000); ck("offline voice chosen",TextToSpeech.said.get(0).startsWith("ja_JP|ja-local"));
  s=mk(); s.speak("x","ja"); Handler.run(1000); s.shutdown(); ev.clear(); Handler.run(20000); ck("closed app: silent, engine released",ev.isEmpty()&&TextToSpeech.open==0);
  System.out.println("failed: "+bad); } }
