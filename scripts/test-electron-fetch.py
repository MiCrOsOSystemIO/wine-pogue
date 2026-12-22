#!/usr/bin/env python3
# Tests uwptool.py's fetch-electron without the network: a small file server in place of GitHub, made-up archives and
# folders of its own (one download for several callers, updates, hashes, cleaning up, what is in use, the runner's copy).
# Usage: scripts/test-electron-fetch.py
import fcntl,hashlib,http.server,os,shutil,subprocess,sys,tempfile,threading,zipfile
tmp=tempfile.TemporaryDirectory(); T=tmp.name; TOOL=os.path.join(os.path.dirname(os.path.abspath(__file__)),"uwptool.py")
os.makedirs(T+"/srv")
def mk(v,arch="x64",exe=b"#!/bin/sh\nsleep 30\n",real=None):
    p=f"{T}/srv/e-{v}-{arch}.zip"
    with zipfile.ZipFile(p,"w",zipfile.ZIP_DEFLATED) as z:
        for n,d,m in(("electron",exe,0o755),("version",(real or v).encode(),0o644),("locales/en.pak",b"x",0o644)):
            i=zipfile.ZipInfo(n); i.external_attr=(0o100000|m)<<16; z.writestr(i,d)
    return hashlib.sha256(open(p,"rb").read()).hexdigest()
hits=[]
class H(http.server.SimpleHTTPRequestHandler):
    def __init__(s,*a): super().__init__(*a,directory=T+"/srv")
    def log_message(s,f,*a): hits.append(a[0])
srv=http.server.ThreadingHTTPServer(("127.0.0.1",0),H); port=srv.server_port
threading.Thread(target=srv.serve_forever,daemon=True).start()
env={**os.environ,"XDG_DATA_HOME":T+"/data","XDG_CACHE_HOME":T+"/cache"}; env.pop("UWP_DATA_DIR",None)
store=T+"/data/wine-pogue/electron"
os.makedirs(T+"/cache/wine-pogue"); os.makedirs(T+"/r/uwp")
# the tool alone in a runner-like tree without a bundled Electron; its https-only rule lifted for the local server
src=open(TOOL).read().replace('if x.startswith("https://")]','if x.startswith("http")]')
import re as _r
src=_r.sub(r'(?s)ELECTRON_DOWNLOADS = \{.*?\n\}\n','ELECTRON_DOWNLOADS = {}\n',src,count=1)
tool=T+"/r/uwp/uwptool.py"; open(tool,"w").write(src)
def manifest(*l): open(T+"/cache/wine-pogue/downloads.txt","w").write("".join(f"electron/x64 {v} {s} 0 http://127.0.0.1:{port}/{f}\n" for v,s,f in l))
def run(**e):
    r=subprocess.run([sys.executable,"-I",tool,"fetch-electron"],env={**env,**e},capture_output=True,text=True)
    return r.returncode,r.stdout.strip().split("\n")[-1].split("\t"),r.stderr
def ok(c,w): print("ok  " if c else "FAIL",w); global bad; bad|=not c
bad=False
s1=mk("1.9.0"); s2=mk("1.10.0"); s3=mk("1.11.0")
manifest(("1.9.0",s1,"e-1.9.0-x64.zip"))
r=run(WINE_NO_RUNTIME_DOWNLOADS="1"); ok(r[0]==1 and r[1][0]=="FAILED" and not hits,"none here, downloads off: fails, no request")
ps=[subprocess.Popen([sys.executable,"-I",tool,"fetch-electron"],env=env,stdout=subprocess.PIPE,text=True) for _ in range(4)]
outs=[p.communicate()[0].strip().split("\n")[-1] for p in ps]
ok(len(set(outs))==1 and outs[0].startswith("ELECTRON\t1.9.0") and len(hits)==1,"four at once: one download, all get it")
ok(os.access(store+"/1.9.0-x64/electron",os.X_OK),"executable")
manifest(("1.10.0",s2,"e-1.10.0-x64.zip"))
lk=open(store+"/1.9.0-x64/.pogue-lock"); fcntl.flock(lk,fcntl.LOCK_SH)
r=run(); ok(r[1][1]=="1.10.0" and os.path.isdir(store+"/1.9.0-x64"),"newer pin fetched (1.10 > 1.9); the one in use kept")
lk.close(); run(); ok(not os.path.exists(store+"/1.9.0-x64"),"removed once free")
# running from it without the lock
os.remove(store+"/1.10.0-x64/electron"); shutil.copy("/bin/bash",store+"/1.10.0-x64/electron")
p=subprocess.Popen(["bash","-c","sleep 20; true"],executable=store+"/1.10.0-x64/electron")
manifest(("1.11.0",s3,"e-1.11.0-x64.zip")); r=run()
ok(r[1][1]=="1.11.0" and os.path.isdir(store+"/1.10.0-x64"),"a copy a process runs from is kept"); p.kill(); p.wait()
run(); ok(not os.path.exists(store+"/1.10.0-x64"),"then removed")
manifest(("1.9.0",s1,"e-1.9.0-x64.zip")); r=run(); ok(r[1][1]=="1.11.0","never back to an older pin")
hits.clear(); manifest(("1.12.0","0"*64,"e-1.11.0-x64.zip")); r=run()
ok(r[0]==0 and r[1][1]=="1.11.0" and "mismatch" in r[2] and len(hits)==1,"wrong hash refused, old copy stays")
run(); ok(len(hits)==1,"not downloaded again the same day")
s=mk("1.13.0",real="1.2.3"); manifest(("1.13.0",s,"e-1.13.0-x64.zip")); r=run(); ok(r[1][1]=="1.11.0" and "1.2.3" in r[2],"wrong version inside refused")
ok(sorted(os.listdir(store))==[".failed",".lock","1.11.0-x64"],"nothing left behind: %s"%sorted(os.listdir(store)))
# bundled one
os.makedirs(T+"/r/electron/x"); open(T+"/r/electron/version","w").write("1.20.0"); shutil.copy("/bin/sleep",T+"/r/electron/electron")
r=run(); ok(r[1][1]=="1.20.0" and r[1][2]==T+"/r/electron","the runner's own when newest"); ok(not os.path.exists(store+"/1.11.0-x64"),"and the older fetched one goes")
r=run(WINE_NO_RUNTIME_DOWNLOADS="1"); ok(r[1][1]=="1.20.0","downloads off: the bundled one")
print("BAD" if bad else "ALL OK"); sys.exit(bad)
