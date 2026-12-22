import json, sys
from playwright.sync_api import sync_playwright
ASSETS = 'file:///home/claude/android/PlantMonitor/app/src/main/assets/index.html'
# Fake Android bridge: records calls; the test drives window.__nativeBle like MainActivity does.
INIT = """
window.__calls = [];
window.AndroidBle = { connect(){__calls.push('connect')}, reconnectBoard(b){__calls.push('reconnect:'+b)},
  disconnect(){__calls.push('disconnect')}, saveCsv(n,t){__calls.push('save:'+n); window.__csv=t; return 'Saved '+n} };
"""
def sensor(n, co2=772, scd='ok'):
    return ['sample=%d'%n,'role=sensor','soil_pct=38.6','soil_V=1.979','soil_raw=405','temp_C=26.8','rh_pct=32.3','co2_ppm=%s'%co2,'scd=%s'%scd,'sd=log.csv','rtc=rx8130','up=%d'%(100+n),'audio=none']
def sound(n, insect='KO', pct=91, maybe='-'):
    return ['sample=%d'%n,'role=sound','micA_dBFS=-40.0','micB_dBFS=-50.0','micC_dBFS=-60.0','micD_dBFS=-35.0','sd=sounds5.csv','rtc=rx8130','up=%d'%(50+n),'insect=%s'%insect,'insect_pct=%s'%pct,'maybe=%s'%maybe,'buzz=none','audio=listening']
fails = []
def check(name, cond, extra=''):
    print(('PASS ' if cond else 'FAIL ') + name + (('  -> ' + str(extra)) if extra != '' else ''))
    if not cond: fails.append(name)
with sync_playwright() as p:
    b = p.chromium.launch(executable_path='/usr/bin/google-chrome', args=['--allow-file-access-from-files'])
    pg = b.new_page(viewport={'width': 1100, 'height': 1800})
    errs = []; pg.on('pageerror', lambda e: errs.append(str(e))); pg.on('console', lambda m: errs.append(m.text) if m.type == 'error' else None)
    pg.add_init_script(INIT); pg.goto(ASSETS); pg.wait_for_timeout(300)
    ev = lambda o: pg.evaluate('o => window.__nativeBle(o)', o)
    txt = lambda sel: pg.inner_text(sel)
    check('button says Connect devices', 'Connect devices' in txt('#connect'), txt('#connect'))
    pg.click('#connect'); check('connect calls native once', pg.evaluate('__calls') == ['connect'], pg.evaluate('__calls'))
    for bd in ('sensor','sound'): ev({'type':'status','board':bd,'state':'scanning'})
    ev({'type':'status','board':'sensor','state':'connected','name':'PLANT-SENSOR'})
    # sensor only: lines arrive one per notification
    for line in sensor(1): ev({'type':'data','board':'sensor','text':line+'\n'})
    pg.wait_for_timeout(100)
    check('CO2 card shows sensor value', txt('#co2_ppm') == '772', txt('#co2_ppm'))
    check('status: sensor only', 'sensor board only' in txt('#connection'), txt('#connection'))
    check('sound tile still searching', 'Searching' in txt('[data-tile=link_sound] small'), txt('[data-tile=link_sound] small'))
    # sound board connects; interleave lines from both boards (the real case)
    ev({'type':'status','board':'sound','state':'connected','name':'PLANT-SOUND'})
    s2, d2 = sensor(2, co2=900), sound(1)
    for i in range(max(len(s2), len(d2))):
        if i < len(s2): ev({'type':'data','board':'sensor','text':s2[i]+'\n'})
        if i < len(d2): ev({'type':'data','board':'sound','text':d2[i]+'\n'})
    pg.wait_for_timeout(100)
    check('interleaved: CO2 updated', txt('#co2_ppm') == '900', txt('#co2_ppm'))
    check('interleaved: mic A shows -40', '-40.0' in txt('#meters'), txt('#meters')[:60])
    check('insect panel shows cricket', 'Cricket' in txt('#insectName'), txt('#insectName'))
    check('status: both boards', 'both boards' in txt('#connection'), txt('#connection'))
    check('sd tiles per board', 'log.csv' in txt('[data-tile=sd_sensor] small') and 'sounds5.csv' in txt('[data-tile=sd_sound] small'),
          (txt('[data-tile=sd_sensor] small'), txt('[data-tile=sd_sound] small')))
    check('mics tile listening', 'Listening' in txt('[data-tile=mics] small'), txt('[data-tile=mics] small'))
    # a sensor snapshot must not reset the insect panel
    for line in sensor(3): ev({'type':'data','board':'sensor','text':line+'\n'})
    check('sensor snapshot keeps insect result', 'Cricket' in txt('#insectName'), txt('#insectName'))
    # lines sent on the wrong link are not mixed in: a sensor line on the sound link cannot complete a sound snapshot
    for line in ['sample=2','role=sound','micA_dBFS=-20.0','co2_ppm=5000','audio=listening']: ev({'type':'data','board':'sound','text':line+'\n'})
    check('incomplete sound snapshot ignored', '-40.0' in txt('#meters') and txt('#co2_ppm') == '772', (txt('#co2_ppm'), txt('#meters')[:40]))
    # maybe list
    for line in sound(3, insect='maybe', pct=60, maybe='TK,TO,KT'): ev({'type':'data','board':'sound','text':line+'\n'})
    check('maybe list', 'かもしれません' in txt('#insectName'), txt('#insectName'))
    # sensor link lost: reconnect only that board
    pg.evaluate('__calls.length = 0')
    ev({'type':'status','board':'sensor','state':'disconnected'})
    pg.wait_for_timeout(1700)
    check('reconnects only the sensor board', pg.evaluate('__calls') == ['reconnect:sensor'], pg.evaluate('__calls'))
    check('sound stays live while sensor reconnects', 'reconnecting' in txt('[data-tile=link_sensor] small').lower() and pg.evaluate('window.__plantDashboard.links.sound.mode') == 'live',
          (txt('[data-tile=link_sensor] small'), pg.evaluate('window.__plantDashboard.links.sound.mode')))
    # sensor board not found -> warning, sound continues
    ev({'type':'status','board':'sensor','state':'error','message':'PLANT-SENSOR was not found.'})
    check('sensor not found: still live (sound)', pg.evaluate('window.__plantDashboard.mode()') == 'live')
    check('alert about the missing board', 'Sensor board' in txt('#alerts'), txt('#alerts')[:200])
    # export has both boards' columns
    pg.click('#export'); csv = pg.evaluate('window.__csv') or ''
    head = csv.split('\n')[0]
    check('export header has sensor + sound columns', 'co2_ppm' in head and 'micA_dBFS' in head and 'insect' in head, head)
    check('export rows', len(csv.strip().split('\n')) >= 3, len(csv.strip().split('\n')))
    # legacy one-board firmware on the sound link
    pg.evaluate('__calls.length = 0'); pg.click('#disconnect')
    check('disconnect calls native', 'disconnect' in pg.evaluate('__calls'), pg.evaluate('__calls'))
    pg.click('#connect')
    ev({'type':'status','board':'sound','state':'connected','name':'SPR-PERIPHERAL'})
    legacy = ['sample=9','soil_pct=40.0','soil_V=2.0','soil_raw=400','temp_C=25.0','rh_pct=50.0','co2_ppm=650','micA_dBFS=-30.0','micB_dBFS=-30.0','micC_dBFS=-30.0','micD_dBFS=-30.0','scd=ok','sd=log.csv','rtc=rx8130','up=9','insect=HA','insect_pct=88','maybe=-','buzz=none','audio=listening']
    for line in legacy: ev({'type':'data','board':'sound','text':line+'\n'})
    check('legacy firmware: CO2 + insect', txt('#co2_ppm') == '650' and 'hornet' in txt('#insectName').lower(), (txt('#co2_ppm'), txt('#insectName')))
    pg.screenshot(path='app_live.png', full_page=False)
    pg.click('#disconnect')
    # demo
    pg.click('#demo'); pg.wait_for_timeout(1500)
    check('demo shows both boards', txt('#co2_ppm') != '—' and ('Cricket' in txt('#insectName') or 'Microphone off' in txt('#insectName')), (txt('#co2_ppm'), txt('#insectName')))
    pg.click('#demo')
    check('no JS errors', not errs, errs)
    # browser mode (no AndroidBle): page loads, connect button text
    pg2 = b.new_page(); errs2 = []; pg2.on('pageerror', lambda e: errs2.append(str(e))); pg2.goto(ASSETS); pg2.wait_for_timeout(300)
    check('browser mode loads without errors', not errs2, errs2)
    check('browser mode button', 'Connect a board' in pg2.inner_text('#connect'), pg2.inner_text('#connect'))
    # phone width
    pg3 = b.new_page(viewport={'width': 390, 'height': 1600}); pg3.add_init_script(INIT); pg3.goto(ASSETS); pg3.wait_for_timeout(200)
    pg3.evaluate("o => window.__nativeBle(o)", {'type':'status','board':'sensor','state':'connected','name':'PLANT-SENSOR'})
    for line in sensor(1): pg3.evaluate("o => window.__nativeBle(o)", {'type':'data','board':'sensor','text':line+'\n'})
    pg3.screenshot(path='app_phone.png', full_page=False)
    sm = pg3.inner_text('#statusSummary'); check('summary counts the missing board', 'warning' in sm, sm)
    b.close()
print('FAILED:', fails if fails else 'none')
