# the far side: TCP and UDP answers on port 7000, HTTP on 8000, and a list of what arrives for the outside addresses
import re,socket,threading,sys
log=open(sys.argv[1],'a',buffering=1)
def tcp(fam,a):
    s=socket.socket(fam,socket.SOCK_STREAM); s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
    if fam==socket.AF_INET6: s.setsockopt(41,26,1)
    s.bind((a,7000)); s.listen(50)
    while True:
        c,_=s.accept(); c.sendall(b'hello'); c.close()
def udp(fam,a):
    s=socket.socket(fam,socket.SOCK_DGRAM)
    if fam==socket.AF_INET6: s.setsockopt(41,26,1)
    s.bind((a,7000))
    while True:
        d,f=s.recvfrom(2000); s.sendto(b'echo '+d,f)
def http():
    s=socket.socket(socket.AF_INET6); s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1); s.setsockopt(41,26,0); s.bind(('::',8000)); s.listen(50)
    media=open(sys.argv[2],'rb').read() if len(sys.argv)>2 else b''
    def one(c):
        try:
            q=c.recv(65536).decode('latin1'); path=q.split(' ')[1]; host=[l[6:] for l in q.split('\r\n') if l.lower().startswith('host: ')]
            log.write('HTTP %s %s on %s\n'%(host,path,c.getsockname()[0].replace('::ffff:','')))
            if path=='/redirect': c.sendall(b'HTTP/1.1 302 x\r\nLocation: http://outside.test:8000/\r\nContent-Length: 0\r\nConnection: close\r\n\r\n')
            else:
                b=media if path.endswith('.mp4') else b'<title>page '+c.getsockname()[0].replace('::ffff:','').encode()+b'</title>ok'
                t=b'video/mp4' if path.endswith('.mp4') else b'text/html'
                c.sendall(b'HTTP/1.1 200 OK\r\nAccess-Control-Allow-Origin: *\r\nContent-Type: '+t+b'\r\nContent-Length: %d\r\nConnection: close\r\n\r\n'%len(b)+b)
        except Exception as e: pass
        c.close()
    while True: threading.Thread(target=one,args=(s.accept()[0],),daemon=True).start()
for f,a in ((socket.AF_INET,''),(socket.AF_INET6,'::')):
    for g in (tcp,udp): threading.Thread(target=g,args=(f,a),daemon=True).start()
threading.Thread(target=http,daemon=True).start()
p=socket.socket(socket.AF_PACKET,socket.SOCK_RAW,socket.htons(3)); log.write('ready\n')
six=socket.inet_pton(socket.AF_INET6,'2001:db8:1::9')
while True:
    d,(i,_,kind,*_)=p.recvfrom(3000)
    if kind==4: continue
    if d[12:14]==b'\x08\x00' and d[23]==17 and d[36:38]==b'\0\x35': log.write('DNS %s\n'%'.'.join(re.findall('[a-z0-9_-]+',d[54:].split(b'\0')[0].decode('latin1'),re.I)))
    if d[12:14]==b'\x08\x00' and d[30:33]==bytes((203,0,113)): log.write('OUTSIDE v4 proto %d %s\n'%(d[23],socket.inet_ntoa(d[30:34])))
    if d[12:14]==b'\x86\xdd' and d[38:54]==six: log.write('OUTSIDE v6 proto %d\n'%d[20])
