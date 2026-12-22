from playwright.sync_api import sync_playwright
ASSETS = 'file:///home/claude/android/PlantMonitor/app/src/main/assets/index.html'
INIT = """
window.__calls = [];
window.AndroidBle = { connect(){__calls.push('connect')}, reconnectBoard(b){__calls.push('reconnect:'+b)},
  connectBoard(b,a){__calls.push('connectBoard:'+b+':'+a)}, disconnectBoard(b){__calls.push('disconnectBoard:'+b)},
  scanBoards(){__calls.push('scanBoards')}, stopScanBoards(){__calls.push('stopScanBoards')}, savedAddress(){return ''},
  disconnect(){__calls.push('disconnect')}, saveCsv(n,t){__calls.push('save:'+n); window.__csv=t; return 'Saved '+n} };
"""
def sensor(n, co2=772, soil='38.6', scd='ok'):
    return ['sample=%d'%n,'role=sensor','soil_pct=%s'%soil,'soil_V=1.979','soil_raw=405','temp_C=26.8','rh_pct=42.3','co2_ppm=%s'%co2,'scd=%s'%scd,'sd=log.csv','rtc=rx8130','up=%d'%(100+n),'audio=none']
def sound(n, insect='KO', pct=91, maybe='-'):
    return ['sample=%d'%n,'role=sound','micA_dBFS=-40.0','micB_dBFS=-50.0','micC_dBFS=-60.0','micD_dBFS=-35.0','sd=sounds5.csv','rtc=rx8130','up=%d'%(50+n),'insect=%s'%insect,'insect_pct=%s'%pct,'maybe=%s'%maybe,'buzz=none','audio=listening']
fails = []
def check(name, cond, extra=''):
    print(('PASS ' if cond else 'FAIL ') + name + (('  -> ' + str(extra)) if extra != '' else ''))
    if not cond: fails.append(name)
with sync_playwright() as p:
    b = p.chromium.launch(executable_path='/usr/bin/google-chrome', args=['--allow-file-access-from-files'])
    ctx = b.new_context(viewport={'width': 1180, 'height': 900})
    pg = ctx.new_page(); errs = []
    pg.on('pageerror', lambda e: errs.append(str(e))); pg.on('console', lambda m: errs.append(m.text) if m.type == 'error' else None)
    pg.add_init_script(INIT); pg.goto(ASSETS); pg.wait_for_timeout(300)
    ev = lambda o: pg.evaluate('o => window.__nativeBle(o)', o)
    txt = lambda sel: pg.inner_text(sel)
    feed = lambda board, lines: [ev({'type':'data','board':board,'text':l+'\n'}) for l in lines]
    check('starts in Japanese', txt('h1') == '植物モニター' and txt('#btnSensor') == '接続' and txt('#btnSound') == '接続', (txt('h1'), txt('#btnSensor')))
    check('default design is glass', 'design-glass' in pg.evaluate('document.body.className'))
    check('each board has its own connect button + connect both', pg.is_visible('#btnSensor') and pg.is_visible('#btnSound') and pg.is_visible('#connect'))
    check('banner asks to connect', 'ボードに接続' in txt('#bannerTitle'), txt('#bannerTitle'))
    # sound via "connect both" (auto), sensor via its own button + picker
    pg.click('#connect'); check('connect both calls native once', pg.evaluate('__calls') == ['connect'])
    ev({'type':'status','board':'sensor','state':'scanning'}); ev({'type':'status','board':'sound','state':'scanning'})
    ev({'type':'status','board':'sound','state':'connected','name':'PLANT-SOUND','address':'CD:AB:14:06:84:20'})
    ev({'type':'status','board':'sensor','state':'error','message':'PLANT-SENSOR was not found.'})
    pg.wait_for_timeout(100)
    check('sensor not found -> its button says 接続 again', txt('#btnSensor') == '接続' and txt('#btnSound') == '切断', (txt('#btnSensor'), txt('#btnSound')))
    pg.evaluate('__calls.length = 0'); pg.click('#btnSensor'); pg.wait_for_timeout(300)
    check('sensor button opens the board list and scans', pg.is_visible('#picker') and 'scanBoards' in pg.evaluate('__calls') and 'センサーボード' in txt('#pickerTitle'), txt('#pickerTitle'))
    ev({'type':'found','address':'CD:AB:14:06:84:20','name':'PLANT-SOUND','rssi':-60})
    ev({'type':'found','address':'CD:AB:14:06:84:21','rssi':-55})
    ev({'type':'found','address':'AA:BB:CC:DD:EE:FF','name':'SPR-PERIPHERAL','rssi':-70})
    ev({'type':'scanDone'}); pg.wait_for_timeout(300)
    rows = pg.query_selector_all('#pickerList li button')
    first = rows[0].inner_text() if rows else ''
    check('list: 3 boards, the 21 address suggested first', len(rows) == 3 and 'CD:AB:14:06:84:21' in first and 'おすすめ' in first, [r.inner_text().replace('\n',' ') for r in rows])
    used = [r for r in rows if 'PLANT-SOUND' in r.inner_text()][0]
    check('the sound board (already connected) is marked and disabled', used.is_disabled() and '音ボードで接続中' in used.inner_text())
    check('hint says how many were found', '3台見つかりました' in txt('#pickerHint'), txt('#pickerHint'))
    pg.evaluate('__calls.length = 0'); rows[0].click(); pg.wait_for_timeout(100)
    check('picking connects that address to the sensor slot', 'connectBoard:sensor:CD:AB:14:06:84:21' in pg.evaluate('__calls') and not pg.is_visible('#picker'), pg.evaluate('__calls'))
    check('sensor button now says キャンセル while connecting', txt('#btnSensor') == 'キャンセル')
    ev({'type':'status','board':'sensor','state':'connected','name':'PLANT-SENSOR','address':'CD:AB:14:06:84:21'})
    feed('sensor', sensor(1)); pg.wait_for_timeout(700)
    check('sensor button says 切断 once connected', txt('#btnSensor') == '切断')
    check('CO2 value shown', txt('#v_co2_ppm') == '772', txt('#v_co2_ppm'))
    check('pill words in Japanese', txt('#p_co2_ppm') == '良好' and txt('#p_soil_pct') == 'ちょうど良い', (txt('#p_co2_ppm'), txt('#p_soil_pct')))
    check('banner shows no missing board once both are connected', '接続されていません' not in txt('#bannerTitle'), txt('#bannerTitle'))
    s2, d2 = sensor(2, co2=1300, soil='22.0'), sound(1)
    for i in range(max(len(s2), len(d2))):
        if i < len(s2): feed('sensor', [s2[i]])
        if i < len(d2): feed('sound', [d2[i]])
    pg.wait_for_timeout(250)
    mid = txt('#v_co2_ppm')
    pg.wait_for_timeout(700)
    check('CO2 counts up smoothly to 1,300', mid not in ('772', '1,300') and txt('#v_co2_ppm') == '1,300', 'mid-way ' + mid + ', end ' + txt('#v_co2_ppm'))
    check('banner: ventilate first, +1 more (dry soil)', txt('#bannerTitle').startswith('換気してください') and 'ほか1件' in txt('#bannerTitle'), txt('#bannerTitle'))
    check('soil pill = 乾いている (under 30 %)', txt('#p_soil_pct') == '乾いている')
    pg.wait_for_timeout(300)
    check('insect card: コオロギ, 確信度 91%', txt('#insectName') == 'コオロギ' and '確信度 91%' in txt('#insectDetail'), (txt('#insectName'), txt('#insectDetail')))
    check('recent list has コオロギ', 'コオロギ' in txt('#recentList'), txt('#recentList'))
    feed('sound', sound(2, insect='HV', pct=88)); pg.wait_for_timeout(400)
    check('talking added to recent list (newest first)', txt('#recentList').split('\n')[1] == '人の声', txt('#recentList'))
    feed('sound', sound(3, insect='KO', pct=90)); feed('sound', sound(4, insect='KO', pct=90)); pg.wait_for_timeout(400)
    rows = [l for l in txt('#recentList').split('\n') if not l[:1].isdigit()]
    check('same sound again within a minute: one new row only', rows.count('コオロギ') == 2, rows)
    feed('sound', sound(5, insect='maybe', pct=60, maybe='TK,TO')); pg.wait_for_timeout(400)
    check('maybe list', 'ツクツクボウシ・トノサマバッタ かも' == txt('#insectName'), txt('#insectName'))
    # lines on the wrong link cannot complete a snapshot
    feed('sound', ['sample=9','role=sound','micA_dBFS=-20.0','co2_ppm=5000','audio=listening']); pg.wait_for_timeout(100)
    check('incomplete snapshot ignored', txt('#v_co2_ppm') == '1,300')
    # wrong pick: the sensor board connected into the sound slot gets moved automatically
    pg.evaluate("document.querySelector('#btnSound').click()"); pg.wait_for_timeout(100)    # disconnect sound
    check('sound button disconnects only the sound board', 'disconnectBoard:sound' in pg.evaluate('__calls') and pg.evaluate('window.__plantDashboard.links.sensor.mode') == 'live', pg.evaluate('__calls'))
    pg.evaluate("document.querySelector('#btnSensor').click()"); pg.wait_for_timeout(100)   # disconnect sensor too
    pg.evaluate('__calls.length = 0')
    pg.click('#btnSound'); pg.wait_for_timeout(200)
    ev({'type':'found','address':'CD:AB:14:06:84:21','rssi':-55}); ev({'type':'scanDone'}); pg.wait_for_timeout(200)
    pg.query_selector_all('#pickerList li button')[0].click()
    ev({'type':'status','board':'sound','state':'connected','name':'PLANT-SENSOR','address':'CD:AB:14:06:84:21'})
    pg.evaluate('__calls.length = 0'); feed('sound', sensor(30)); pg.wait_for_timeout(200)
    calls = pg.evaluate('__calls')
    check('wrong pick moved: sound slot closed, sensor slot opened with that address', 'disconnectBoard:sound' in calls and 'connectBoard:sensor:CD:AB:14:06:84:21' in calls and '入れ替えました' in txt('#notice'), (calls, txt('#notice')))
    ev({'type':'status','board':'sensor','state':'connected','name':'PLANT-SENSOR','address':'CD:AB:14:06:84:21'})
    pg.evaluate("document.querySelector('#btnSensor').click()")
    # settings
    pg.click('#openSettings'); pg.wait_for_timeout(400)
    check('settings opens', pg.is_visible('#settings'))
    pg.click('[data-setting=lang] button[data-v=en]'); pg.wait_for_timeout(200)
    check('switch to English: everything translates', txt('h1') == 'Plant Monitor' and txt('#p_soil_pct') == 'Dry' and txt('#insectName') != '' and 'Settings' in txt('#settings h2'),
          (txt('h1'), txt('#p_soil_pct'), txt('#bannerTitle')))
    check('English banner (disconnected -> asks to connect)', txt('#bannerTitle') == 'Connect your boards', txt('#bannerTitle'))
    pg.click('[data-setting=theme] button[data-v=light]'); pg.wait_for_timeout(100)
    check('light theme', 'theme-light' in pg.evaluate('document.body.className'))
    for d in ('a', 'b', 'c', 'glass'):
        pg.click('[data-setting=design] button[data-v=%s]' % d); pg.wait_for_timeout(80)
        check('design ' + d + ' applies', ('design-' + d) in pg.evaluate('document.body.className'))
    saved = pg.evaluate("localStorage.getItem('plantSettings')")
    check('settings saved', '"lang":"en"' in saved and '"theme":"light"' in saved, saved)
    pg.click('#closeSettings'); pg.wait_for_timeout(100)
    check('settings closes', not pg.is_visible('#settings'))
    # reload keeps settings
    pg.reload(); pg.wait_for_timeout(300)
    check('settings kept after restart', txt('h1') == 'Plant Monitor' and 'theme-light' in pg.evaluate('document.body.className'))
    pg.evaluate("localStorage.clear()"); pg.reload(); pg.wait_for_timeout(300)
    # reconnect only the board that dropped
    pg.click('#connect')
    ev({'type':'status','board':'sensor','state':'connected','name':'PLANT-SENSOR','address':'CD:AB:14:06:84:21'}); ev({'type':'status','board':'sound','state':'connected','name':'PLANT-SOUND','address':'CD:AB:14:06:84:20'})
    feed('sensor', sensor(1)); feed('sound', sound(1))
    pg.evaluate('__calls.length = 0'); ev({'type':'status','board':'sensor','state':'disconnected'}); pg.wait_for_timeout(1700)
    check('reconnects only the sensor board', pg.evaluate('__calls') == ['reconnect:sensor'], pg.evaluate('__calls'))
    check('sound stays live', pg.evaluate('window.__plantDashboard.links.sound.mode') == 'live')
    # export
    pg.click('#openSettings'); pg.click('#export'); csv = pg.evaluate('window.__csv') or ''
    check('export has both boards\' columns', 'co2_ppm' in csv.split('\n')[0] and 'micA_dBFS' in csv.split('\n')[0], csv.split('\n')[0])
    # legacy
    pg.click('#disconnect'); pg.click('#connect')
    ev({'type':'status','board':'sound','state':'connected','name':'SPR-PERIPHERAL','address':'CD:AB:14:06:84:20'})
    feed('sound', ['sample=9','soil_pct=40.0','soil_V=2.0','soil_raw=400','temp_C=25.0','rh_pct=50.0','co2_ppm=650','micA_dBFS=-30.0','micB_dBFS=-30.0','micC_dBFS=-30.0','micD_dBFS=-30.0','scd=ok','sd=log.csv','rtc=rx8130','up=9','insect=HA','insect_pct=88','maybe=-','buzz=none','audio=listening'])
    pg.wait_for_timeout(900)
    check('old one-board firmware still works', txt('#v_co2_ppm') == '650' and txt('#insectName') == 'ハチ', (txt('#v_co2_ppm'), txt('#insectName')))
    pg.evaluate("document.querySelector('#btnSound').click()")
    pg.click('#openSettings'); pg.click('#demo'); pg.wait_for_timeout(1500)
    check('demo shows both boards', txt('#v_co2_ppm') != '—' and 'デモ' in txt('#bannerTitle'), (txt('#v_co2_ppm'), txt('#bannerTitle')))
    check('no JS errors', not errs, errs)
    # browser mode
    pg2 = ctx.new_page(); e2 = []; pg2.on('pageerror', lambda e: e2.append(str(e))); pg2.goto(ASSETS); pg2.wait_for_timeout(300)
    check('browser mode loads without errors', not e2, e2)
    b.close()
print('FAILED:', fails if fails else 'none')
