"""H.264 and AAC in an MP4 are really decoded: pictures move and have the right colour, the sound is the 440 Hz tone; and a pen, a PDF, a drive's file"""
import os, sys, base64; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from client import *
ok = bad = 0
def check(name, good, got=''):
    global ok, bad
    if good: ok += 1
    else: bad += 1; print('FAIL', name, got)
def until(js, want, secs=15):
    end = time.time() + secs
    while p.eval(js) != want and time.time() < end: time.sleep(0.1)
    return p.eval(js)
def pixel(x, y): w, h, pic = p.pic; o = (y * w + x) * 4; return pic[o + 2], pic[o + 1], pic[o]
movie = base64.b64encode(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'media', 'green.mp4'), 'rb').read()).decode()
e = Engine(drives={'C': DIR}); p = Page(e)
p.html('<body style="margin:0;height:3000px"><video id=v autoplay loop style="position:absolute;left:0;top:0;width:640px;height:360px" src="data:video/mp4;base64,' + movie + '''"></video><script>
var seen=0,log=[];(function f(){v.requestVideoFrameCallback(()=>{seen++;f()})})();
async function tone(){const c=new OfflineAudioContext(1,44100,44100),b=await c.decodeAudioData(await (await fetch(v.src)).arrayBuffer()),d=b.getChannelData(0);let n=0,peak=0;for(let i=4410;i<48510;i++){if(d[i-1]<0&&d[i]>=0)n++;peak=Math.max(peak,d[i])}window.heard=n*b.sampleRate/44100;window.peak=peak}
tone().catch(e=>window.heard=String(e));for(const n of ['pointerdown','pointermove','pointerup'])addEventListener(n,e=>log.push([n,e.pointerType,+e.pressure.toFixed(2),e.tiltX,e.tiltY]))</script>''')
p.wait(203)
check('the video plays', until('v.currentTime>0.5&&seen>10', 'true') == 'true', p.eval('[v.currentTime,seen,v.error&&v.error.message,v.readyState]'))
check('its size', p.eval('v.videoWidth+"x"+v.videoHeight', False) == '160x90', p.eval('v.videoWidth'))
check('H.264 and AAC say they play', p.eval("v.canPlayType('video/mp4; codecs=\"avc1.640028, mp4a.40.2\"')", False) == 'probably')
r, g, b = pixel(500, 300); check('green on the screen', r < 80 and 160 < g < 220 and b < 40, (r, g, b))
check('few frames dropped', p.eval('v.getVideoPlaybackQuality().droppedVideoFrames<10') == 'true', p.eval('v.getVideoPlaybackQuality().droppedVideoFrames'))
check('the sound is decoded', p.eval('v.webkitAudioDecodedByteCount>0') == 'true', p.eval('v.webkitAudioDecodedByteCount'))
until('window.heard!==undefined', 'true'); check('and is 440 Hz', p.eval('Math.abs(window.heard-440)<5&&window.peak>0.05') == 'true', p.eval('[String(window.heard),window.peak]'))
def pen(kind, x, y, down, force): p.post(119, u32(kind) + u32(0) + u32(x) + u32(y) + u32(0x100 if down else 0) + u32(1) + u32(0) + u32(0) + u32(1) + f64(force) + u32(20) + u32(10))
pen(1, 100, 100, True, 0.7); pen(0, 120, 110, True, 0.3); pen(2, 120, 110, False, 0)
want = '[["pointerdown","pen",0.7,20,10],["pointermove","pen",0.3,20,10],["pointerup","pen",0,20,10]]'
got = until('JSON.stringify(log.filter(x=>x[1]=="pen"))===' + repr(want), 'true', 8); check('a pen, its pressure and tilt', got == 'true', p.eval('log'))
media = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'media'); import shutil; shutil.copy(media + '/green.mp4', DIR + '/Green.mp4')
open(DIR + '/film.html', 'w').write('<video id=v src=green.mp4 autoplay loop></video><script>v.onseeked=()=>{window.sought=v.currentTime}</script>'); shutil.copy(DIR + '/Green.mp4', DIR + '/green.mp4')
for where, url in (('a Linux path', 'file://' + DIR + '/film.html'), ('a drive', 'file:///C:/FILM.html')):
    p.nav(url); p.wait(203); check('a film on ' + where, until('v.currentTime>0.3', 'true') == 'true', p.eval('[location.href,v.currentTime,v.error&&v.error.message]'))
    p.eval('v.pause();v.currentTime=2.5;0'); check('seeking in it', until('window.sought===2.5', 'true') == 'true', p.eval('[window.sought,v.currentTime]'))
pdf = DIR + '/a b.pdf'; open(pdf, 'wb').write(b'%PDF-1.4\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj 2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj 3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 300]>>endobj\ntrailer<</Root 1 0 R>>')
p.nav('file://' + pdf.replace(' ', '%20')); c = p.wait(203); check('a PDF opens', c.s().endswith('.pdf'))
end = time.time() + 15
while pixel(400, 28) != (60, 60, 60) and time.time() < end: time.sleep(0.1)
check("the PDF viewer's toolbar is drawn", pixel(400, 28) == (60, 60, 60), pixel(400, 28))
e.end(); print(ok, 'ok,', bad, 'failed'); sys.exit(bool(bad))
