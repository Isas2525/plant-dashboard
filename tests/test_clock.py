exec(open('/home/claude/apptest/test_app26.py').read().split('with sync_playwright()')[0])
import json, datetime as D
with sync_playwright() as p:
    b=p.chromium.launch(executable_path='/usr/bin/google-chrome',args=['--allow-file-access-from-files'])
    pg=b.new_context(viewport={'width':1180,'height':900},timezone_id='Asia/Tokyo').new_page(); errs=[]; pg.on('pageerror',lambda e:errs.append(str(e))); pg.add_init_script(INIT); pg.goto(ASSETS)
    ev=lambda d:pg.evaluate('window.__nativeBle(%s)'%json.dumps(d))
    J=D.timezone(D.timedelta(hours=9)); n=[0]
    def feed(bd,off):
        n[0]+=1; l=(sensor if bd=='sensor' else sound)(n[0])
        if off is not None: l.insert(2,'clk='+(D.datetime.now(J)+D.timedelta(seconds=off)).strftime('%y%m%d%H%M%S'))
        ev({'type':'data','board':bd,'text':'\n'.join(l)+'\n'})
    sent=lambda:[c for c in pg.evaluate('__calls') if c.startswith('setClock')]
    tile=lambda bd:pg.inner_text('[data-tile=rtc_%s]'%bd).replace('\n',' '); 
    pg.click('#connect'); [ev({'type':'status','board':x,'state':'connected','name':'P','address':x}) for x in('sensor','sound')]; pg.click('#statusCard summary')
    feed('sensor',None); feed('sound',-2); check('old firmware and a right clock: nothing sent',sent()==[],(tile('sensor'),tile('sound')))
    check('tile shows the board time','スマホと同じ' in tile('sound') and 'スマホ' not in tile('sensor'))
    feed('sensor',-5*3600); feed('sound',86400*400); check('5 h slow and 400 days fast: both corrected',sent()==['setClock:sensor','setClock:sound'],sent()); check('tile says it is being set','合わせています' in tile('sensor'),tile('sensor'))
    [feed('sensor',-5*3600) for _ in range(5)]; check('not sent again within 10 s',len(sent())==2)
    feed('sensor',-1); check('then shown as right','スマホと同じ' in tile('sensor'),tile('sensor'))
    for i in range(5): pg.evaluate('window.__plantDashboard.links.sound.clockSentAt=0'); feed('sound',500)
    check('keeps failing: says so','合わせられません' in tile('sound'),tile('sound'))
    feed('sound',0); pg.screenshot(path='clk.png'); check('no JS errors',not errs,errs)
print('FAILED',fails)
