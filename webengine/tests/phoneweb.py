# phoneweb.py: drives Windows Phone's web helper (uwpwebhost.exe) alone, as the phone runtime does, in a private prefix
import atexit, os, signal, struct, subprocess, sys, threading, time
HERE=os.path.dirname(os.path.abspath(__file__)); W=os.environ['WEB_TEST_WINE']; B=os.environ['WEB_TEST_DIR']; P=B+'/prefix'
if subprocess.run(['bash',HERE+'/programs.sh','launch']).returncode: sys.exit(77)
atexit.register(lambda: subprocess.run([W+'/bin/wineserver','-k'],env=dict(os.environ,WINEPREFIX=P))); signal.signal(signal.SIGTERM,lambda *a: sys.exit(143))
subprocess.run([W+'/bin/wineboot','-i'],env=dict(os.environ,WINEPREFIX=P,WINEDEBUG='-all',WINEDLLOVERRIDES='mscoree=d;mshtml=d')); subprocess.run([W+'/bin/wineserver','-w'],env=dict(os.environ,WINEPREFIX=P))
env=dict(os.environ,WINEPREFIX=P,WINEDEBUG=os.environ.get('DBG','err+all,fixme-all,warn+webengine,warn+uwpweb'),WINEDLLOVERRIDES='winedbg.exe=d',WINE_UWP_BLOCK_NET='1')
for v in ('DISPLAY','WAYLAND_DISPLAY'): env.pop(v,None)
log=open(B+'/phone.log','wb')
p=subprocess.Popen([W+'/bin/wine',B+'/launch-x86_64.exe'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=log,env=env)
S=lambda s: struct.pack('<I',len(s.encode('utf-16le'))//2)+s.encode('utf-16le'); I=lambda *a: struct.pack('<%di'%len(a),*a)
def send(t,data=b'',web=1): p.stdin.write(struct.pack('<III',len(data),t,web)+data); p.stdin.flush()
cv=threading.Condition(); events=[]; res={}; frames=[]; answer=[1]
def rd(b,o): n=struct.unpack_from('<I',b,o)[0]; return b[o+4:o+4+2*n].decode('utf-16le'),o+4+2*n
def reader():
    while True:
        h=p.stdout.read(12)
        if len(h)<12:
            with cv: events.append(('end',)); cv.notify_all()
            return
        n,t,w=struct.unpack('<III',h); b=p.stdout.read(n)
        with cv:
            if t==100: q,k=struct.unpack_from('<II',b); events.append(('question',k,rd(b,8)[0])); send(9,I(q,answer[0] if k==2 else 0))
            elif t==101: events.append(('navigated',rd(b,0)[0]))
            elif t==102: u,o=rd(b,0); events.append(('completed',u)+struct.unpack_from('<Ii',b,o))
            elif t==103: events.append(('notify',rd(b,0)[0]))
            elif t==104: res[struct.unpack_from('<I',b)[0]]=(struct.unpack_from('<i',b,4)[0],rd(b,8)[0])
            elif t==105: events.append(('history',)+struct.unpack_from('<II',b))
            elif t==106: frames.append((time.time(),)+struct.unpack_from('<ii',b)); send(17)
            elif t==107: events.append(('open',rd(b,0)[0]))
            elif t==108: events.append(('ready',struct.unpack('<i',b)[0]))
            cv.notify_all()
threading.Thread(target=reader,daemon=True).start()
oks=fails=0
def ok(c,what):
    global oks,fails
    if c: oks+=1
    else: fails+=1; print('FAIL',what)
def wait(f,t=15):
    end=time.time()+t
    with cv:
        while not (v:=[e for e in events if f(e)]):
            if time.time()>end: return None
            cv.wait(0.1)
        return v[-1]
req=0
def ask(t,data):
    global req
    req+=1; send(t,I(req)+data); end=time.time()+15
    with cv:
        while req not in res and time.time()<end: cv.wait(0.1)
        return res.get(req,(None,None))
js=lambda s: ask(8,S(s))[1]
def until(s,v,t=6):
    end=time.time()+t
    while (x:=js(s))!=v and time.time()<end: time.sleep(.05)
    return x
def go(u):
    with cv: events.clear()
    send(5,S(u)+S('')+I(0)); return wait(lambda e:e[0]=='completed')
def touch(*pts): send(18,I(len(pts),*[int(v) for q in pts for v in q]))
def drag(x,y,u,v,n=10):
    touch((1,x,y))
    for i in range(1,n+1): time.sleep(.016); touch((1,x+(u-x)*i/n,y+(v-y)*i/n))
    touch()

def wait_frame(t=8):
    end=time.time()+t
    while not frames and time.time()<end: time.sleep(.05)
