"""webengine/uwpweb.js without Wine: pages, scripts, host objects, input, frames"""
import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from client import *
ok = bad = 0
def check(name, got, want):
    global ok, bad
    if got == want: ok += 1
    else: bad += 1; print('FAIL', name, '\n  got ', got, '\n  want', want)
pkg = DIR + '/pkg'; os.makedirs(pkg + '/Www/sub', exist_ok=True); open(pkg + '/Www/Index.html', 'w').write('<title>pkg</title><script src="ms-appx-web:///www/a.js"></script><script src="sub/B.js"></script>'); open(pkg + '/Www/a.js', 'w').write('window.a=1'); open(pkg + '/Www/sub/b.js', 'w').write('window.b=2')
e = Engine(); t = time.time()
hosts = {}
def host(p, r):
    op, obj, name = r.u(), r.u(), r.s(); n = r.u(); hosts.setdefault('log', []).append((op, obj, name, n))
    if op == 5: return 0, u32(6) + u32(77)
    if op == 3 and name == 'reenter': st, d = p.call(104, s('window.inner=(window.inner||0)+1') + u32(1)); return 0, u32(4) + s('inner ' + R(d).s())
    if op == 1 and name == 'value': return 0, u32(3) + f64(42.5)
    if op == 1: return 1, b''
    if op == 3 and name == 'add': t1, a, t2, b = r.u(), r.f(), r.u(), r.f(); return 0, u32(3) + f64(a + b)
    if op == 3 and name == 'callme': r.u(); f = r.u(); st, d = p.call(131, u32(3) + u32(f) + s('') + u32(1) + u32(4) + s('hi')); q = R(d); q.u(); return 0, u32(4) + s('cb:' + q.s())
    if op == 2: hosts['set'] = name; return 0, u32(0)
    return 0x80020003 - (1 << 32), s('no member')
nav = []
def starting(p, r):
    u = r.s(); nav.append(u); return (1, b'') if 'refuse' in u else (0, b'')
p = Page(e, on={200: starting, 215: host, 216: lambda p, r: (0, s('typed'))}, package=pkg)
p.post(106, u32(1) + s('window.docscript=location.href')); p.post(109, s('obj') + u32(0)); p.post(109, s('App') + u32(1))
p.html('<title>one</title><body style="background:#0a0">hello<script>window.early=window.docscript;external.notify("n1");chrome.webview.postMessage({x:1});chrome.webview.postMessage("str")</script>')
c = p.wait(203); check('completed', (c.s(), c.u(), c.u(), c.u(), c.u()), ('about:blank', 0, 1, 1, 200)); print('first page %.2fs' % (time.time() - e.t0))
check('eval', p.eval('1+1'), '2'); check('evalstr', p.eval('"a"+1', False), 'a1'); check('evalerr', p.eval('nope.x')[0], 'FAILED'); check('undefined', p.eval('undefined'), 'null')
check('docscript', p.eval('window.early!==undefined'), 'true')
r = [x for x in p.events]
check('sync prop', p.eval('chrome.webview.hostObjects.sync.obj.value'), '42.5')
check('sync method', p.eval('chrome.webview.hostObjects.sync.obj.add(2,3)'), '5')
check('window object', p.eval('App.add(4,3)'), '7')
check('nested', p.eval('App.reenter()+App.reenter()'), '"inner 1inner 2"')
check('callback', p.eval('App.callme(x=>x+"!")'), '"cb:hi!"')
check('host error', p.eval('try{App.nothing()}catch(e){e.message}'), '"no member"')
p.eval('App.prop=5'); check('set', hosts.get('set'), 'prop')
p.eval('(async()=>{window.r1=await chrome.webview.hostObjects.obj.value;window.r2=await chrome.webview.hostObjects.obj.add(1,2);})()'); time.sleep(.3)
check('async', p.eval('[r1,r2]'), '[42.5,3]')
check('dialogs', p.eval('[alert("x"),confirm("y"),prompt("z","d")]'), '[null,true,"typed"]')
p.post(108, s('{"a":[1,2]}') + u32(0)); p.eval('window.got=[];chrome.webview.addEventListener("message",e=>got.push(e.data))'); p.post(108, s('{"a":[1,2]}') + u32(0)); p.post(108, s('plain') + u32(1))
check('messages', p.eval('got'), '[{"a":[1,2]},"plain"]')
st, d = p.call(105, s('eval') + u32(1) + s('6*7')); check('invoke eval', R(d).s(), '42')
p.nav('ms-appx-web:///www/index.html'); c = p.wait(203); check('appx', (c.s(), c.u(), c.u(), c.u()), ('ms-appx-web:///www/index.html', 0, 2, 1)); check('appx scripts', p.eval('[a,b,location.href]'), '[1,2,"ms-appx-web://test.app/www/index.html"]')
p.eval('location.href="ms-appx-web:///www/refuse.html"'); time.sleep(.4); check('refused stays', p.eval('document.title'), '"pkg"')
p.nav('mailto:a@b.c'); check('scheme', p.wait(211).s(), 'mailto:a@b.c')
p.eval('void open("https://example.test/x","n","width=300")'); w = p.wait(206); check('new window', w.s(), 'https://example.test/x')
p.nav('https://nohost.invalid/'); c = p.wait(203); check('dns fail', (c.s(), c.u(), c.u(), c.u(), hex(c.u())), ('https://nohost.invalid/', 0, 4, 0, '0x800c0005'))
time.sleep(.3); print([(t, R(r.d).s()) for t, r in p.events if t >= 200 and t < 212]); p.events.clear(); p.post(111, u32(-1)); c = p.wait(203); check('back', c.s(), 'ms-appx-web:///www/index.html')
p.post(124, s('app.local') + s(pkg) + u32(1)); p.nav('https://app.local/www/index.html'); c = p.wait(203); check('virtual host', (c.s(), p.eval('[b,isSecureContext]')), ('https://app.local/www/index.html', '[2,true]'))
def res(p, r): u = r.s(); m = r.s(); h = r.s(); how = r.s(); return (0, u32(200) + s('OK') + s('content-type: text/html') + by(f'<title>{how}</title><script>window.u="{u}"</script>'.encode())) if 'answered' in u or how == 'local' else (1, b'')
p.on[214] = res; p.post(125, u32(1)); p.nav('https://answered.test/x?q=1'); p.wait(203); check('answered', p.eval('u'), '"https://answered.test/x?q=1"'); p.post(125, u32(0))
p.nav('https://title.mgt.xboxlive.com/z'); p.wait(203); check('xbox local', p.eval('document.title'), '"local"')
check('blocked', p.eval('window.bl="wait";fetch("https://x.blocked.test/").catch(e=>{bl="refused"});1'), '1'); time.sleep(.2); check('blocked2', p.eval('bl'), '"refused"')
p.post(114, u32(10) + u32(20) + u32(30) + u32(255)); p.html('<body>x</body>'); p.wait(203); end = time.time() + 10
while time.time() < end and (not p.pic or tuple(p.pic[2][-4:-1]) != (30, 20, 10)): time.sleep(.02)
check('background', tuple(p.pic[2][-4:-1]) if p.pic else None, (30, 20, 10))
p.html('<meta http-equiv="Content-Security-Policy" content="script-src \'none\'"><title>csp</title>'); p.wait(203); check('csp eval', p.eval('document.title+1'), '"csp1"')
st, d = p.call(118, u32(0)); check('capture', R(d).b()[:4], b'\x89PNG')
# the app's data folders: for the app's own pages, not for the web's
import http.server
class Site(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        body = b'<title>web</title>'; self.send_response(200); self.send_header('content-type', 'text/html'); self.send_header('content-length', str(len(body))); self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
site = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Site); threading.Thread(target=site.serve_forever, daemon=True).start()
def settled(code, p=p):
    p.eval(f'window.got=undefined;(async()=>{{try{{window.got=await ({code})}}catch(e){{window.got="refused"}}}})();0'); end = time.time() + 5
    while (v := p.eval('window.got===undefined?null:got')) == 'null' and time.time() < end: time.sleep(.05)
    return v
data = 'ms-appdata://local/Www/a.js'; get = f'fetch("{data}").then(r=>r.ok?r.text():"refused")'
def element(tag): return f'new Promise(done=>{{const e=document.createElement("{tag}");e.onload=()=>done("loaded");e.onerror=()=>done("refused");e.src="{data}";document.head.append(e)}})'
def inside(code): return f"""new Promise(done=>{{addEventListener("message",e=>done(e.data),{{once:true}});const f=document.createElement("iframe");f.sandbox="allow-scripts";f.srcdoc='<script>{code}.then(t=>parent.postMessage(t,"*"),()=>parent.postMessage("refused","*"))<\\/script>';document.body.append(f)}})"""
def worker(): return f"""new Promise(done=>{{const w=new Worker(URL.createObjectURL(new Blob(['fetch("{data}").then(r=>r.ok?r.text():"refused").then(postMessage,()=>postMessage("refused"))'])));w.onmessage=e=>done(e.data)}})"""
p.nav('ms-appx-web:///www/index.html'); p.wait(203, test=lambda r: r.s().endswith('index.html'))
check('app page reads its data', settled(get), '"window.a=1"'); check('app page runs its data', settled(element('script')), '"loaded"'); check('app page: worker', settled(worker()), '"window.a=1"')
p.html('<body>s</body>'); p.wait(203); check('string page reads the data', settled(get), '"window.a=1"')
p.nav('https://app.local/www/index.html'); p.wait(203, test=lambda r: r.s().startswith('https')); check('virtual host reads the data', settled(get), '"window.a=1"')
p.nav(f'http://127.0.0.1:{site.server_port}/'); p.wait(203, test=lambda r: r.s().startswith('http'))
check('web page: fetch', settled(get), '"refused"'); check('web page: script', settled(element('script')), '"refused"')
check('web page: sandboxed frame', settled(inside(f'fetch("{data}").then(r=>r.text())')), '"refused"')
check('web page: worker', settled(worker()), '"refused"')
# an app whose own pages are on the web: its manifest names them
def hosted(name, rules):
    folder = f'{DIR}/{name}'; os.makedirs(folder + '/Www', exist_ok=True); open(folder + '/Www/a.js', 'w').write('window.a=1'); open(folder + '/AppxManifest.xml', 'w').write(f'<Package><Applications><Application Id="App"><uap:ApplicationContentUriRules>{rules}</uap:ApplicationContentUriRules></Application></Applications></Package>')
    e = Engine(profile=folder + '-profile'); p = Page(e, on={200: lambda p, r: (0, b'')}, package=folder)
    got = []
    for host in ('127.0.0.1', 'localhost'): p.nav(f'http://{host}:{site.server_port}/'); p.wait(203, test=lambda r: r.s().startswith('http://' + host)); got += [settled(get, p), settled(worker(), p)]
    e.end(); return got
yes, no = '"window.a=1"', '"refused"'
check('hosted app', hosted('hosted', '<uap:Rule Type="include" Match="http://127.0.0.1/*" WindowsRuntimeAccess="all"/>'), [yes, yes, no, no])
check('rules without access', hosted('ruled', '<uap:Rule Type="include" Match="http://127.0.0.1/*"/><uap:Rule Type="include" Match="http://localhost/" WindowsRuntimeAccess="none"/><!--<uap:Rule Type="include" Match="http://localhost/" WindowsRuntimeAccess="all"/>-->'), [no] * 4)
site.shutdown()
print('navigations', nav[:6]); print('frames', p.frames); print('exit', e.end()); print(f'{ok} ok, {bad} failed, {time.time()-t:.1f}s'); sys.exit(bad > 0)
