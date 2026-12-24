import re
src=open('/home/claude/apptest/test_app26.py').read().split('with sync_playwright()')[0]
exec(src)
with sync_playwright() as p:
    b=p.chromium.launch(executable_path='/usr/bin/google-chrome',args=['--allow-file-access-from-files'])
    pg=b.new_context(viewport={'width':360,'height':760},device_scale_factor=2).new_page(); errs=[]
    pg.on('pageerror',lambda e:errs.append(str(e))); pg.add_init_script(INIT); pg.goto(ASSETS); pg.wait_for_timeout(300)
    import json
    ev=lambda d:pg.evaluate('window.__nativeBle(%s)'%json.dumps(d))
    feed=lambda bd,l:ev({'type':'data','board':bd,'text':'\n'.join(l)+'\n'})
    lab=lambda:pg.inner_text('#speakLabel')
    def tap():
        pg.evaluate('__calls.length=0'); pg.click('#speak'); c=[x for x in pg.evaluate('__calls') if x.startswith(('speak:','stop'))]; return c[0] if c else ''
    def say():
        r=tap(); ev({'type':'speech','state':'start'}); ev({'type':'speech','state':'done'}); return r
    con=lambda bd:ev({'type':'status','board':bd,'state':'connected','name':'PLANT-'+bd.upper(),'address':'x'})
    lang=lambda l:(pg.click('#openSettings'),pg.click('[data-setting=lang] button[data-v=%s]'%l),pg.click('#closeSettings'))
    r=say(); check('nothing connected',r.startswith('speak:ja:センサー情報も音声情報も、入ってきておりません'),r)
    pg.click('#connect'); con('sensor'); con('sound'); feed('sensor',sensor(1)); feed('sound',sound(1))
    r=say(); check('ja all',r=='speak:ja:土の水分は38.6パーセント、ちょうど良いです。気温は26.8度、快適です。湿度は42.3パーセント、快適です。シーオーツーは772ピーピーエム、良好です。コオロギの音が聞こえます。確信度は91パーセントです。',r)
    feed('sensor',['e=1300,29.0,70.0','s=22.0,450']); feed('sound',['i=?TK+TO,60']); r=say(); print(r); check('uses the live values',all(x in r for x in['22パーセント、乾いています','29度、暑い','70パーセント、高め','1300ピー','ツクツクボウシかトノサマバッタかもしれません']))
    r=tap(); check('button becomes stop',lab()=='停止' and 'on' in pg.get_attribute('#speak','class')); ev({'type':'speech','state':'start'}); check('pulses while talking','talking' in pg.get_attribute('#speak','class')); pg.screenshot(path='sp_ja_talk.png')
    r=tap(); check('second tap stops',r=='stopSpeaking' and lab()=='読み上げ',r)
    tap(); pg.evaluate('__calls.length=0'); lang('en'); check('changing language stops the old voice','stopSpeaking' in pg.evaluate('__calls') and lab()=='Read aloud',lab())
    for i in ('BG','HV','HA','off','wait'):
        feed('sound',['i=%s,88'%i]); r=say(); print('  ',i,r)
    check('en',r.startswith('speak:en:Soil moisture is 22 percent, dry.'),r); pg.screenshot(path='sp_en.png')
    feed('sound',['i=!MQ,0']); print('  ',say())
    feed('sensor',sensor(2,scd='none',co2='NA')); r=say(); check('no CO2 sensor: old numbers not read','not being measured' in r and 'degrees' not in r,r)
    ev({'type':'speech','state':'error','code':'muted'})
    for c,w in(('muted','volume'),('noVoice','English voice'),('noEngine','Play Store'),('failed','tap again')):
        tap(); ev({'type':'speech','state':'error','code':c}); check('error '+c,w in pg.inner_text('#notice') and lab()=='Read aloud')
    say(); check('old speech error cleared by next tap',pg.inner_text('#notice')=='')
    pg.click('#btnSound'); r=say(); check('sound board off is said','No sound information is coming in' in r and 'Soil' in r,r)
    pg.evaluate("window.__plantDashboard.links.sensor.latest.time-=20000;window.__plantDashboard.links.sensor.latest.liveAt=0"); r=say(); check('stale: no numbers','No sensor' in r and 'percent' not in r,r)
    lang('ja'); con('sensor'); con('sound'); feed('sensor',sensor(5)); feed('sound',sound(5)); pg.evaluate("window.__plantDashboard.links.sound.latest.time-=20000;window.__plantDashboard.links.sound.latest.liveAt=0"); r=say(); check('ja: sound silent',r.startswith('speak:ja:土の水分') and r.endswith('音声情報は入ってきておりません。'),r)
    pg.click('#btnSound'); r=say(); check('ja: sound off',r.endswith('音声情報は入ってきておりません。') and '音ボード' not in r and '音のデータ' not in r,r)
    con('sound'); feed('sound',sound(6)); pg.click('#btnSensor'); r=say(); check('ja: sensor off',r.startswith('speak:ja:センサー情報は入ってきておりません。コオロギ'),r)
    pg.set_viewport_size({'width':360,'height':760}); pg.wait_for_timeout(200); pg.screenshot(path='n26.png'); check('names on screen',pg.inner_text('#linkSensor >> xpath=..').startswith('センサー用マイコン') and pg.inner_text('#linkSound >> xpath=..').startswith('音声用マイコン'))
    check('names on one line',pg.evaluate("[...document.querySelectorAll('.bl b')].every(e=>e.getBoundingClientRect().height<30)"))
    lang('ja'); pg.click('#openSettings'); pg.click('#demo'); r=say(); check('demo says so',r.startswith('speak:ja:これはデモ'),r)
    for w in(320,360,412,800,1180):
        pg.set_viewport_size({'width':w,'height':760}); pg.wait_for_timeout(80)
        for l in('ja','en'):
            lang(l); o=pg.evaluate("[document.documentElement.scrollWidth-innerWidth, document.querySelector('.bt').clientWidth, document.querySelector('#speak').getBoundingClientRect().right-document.querySelector('#banner').getBoundingClientRect().right]"); check('fits %d %s'%(w,l),o[0]<=0 and o[2]<0 and o[1]>90 and pg.evaluate("document.querySelector('#openSettings').getBoundingClientRect().right<=innerWidth"),o)
    pg.screenshot(path='sp_tab.png'); check('no JS errors',not errs,errs)
    # web version
    pg2=b.new_page(); pg2.goto(ASSETS); pg2.evaluate("window.__s=[];window.speechSynthesis.speak=(u)=>__s.push(u.lang+u.text);0"); pg2.click('#openSettings');pg2.click('#demo');pg2.click('#speak'); check('web version speaks',pg2.evaluate('__s')[0].startswith('ja-JPこれはデモ'))
print('FAILED',fails)
