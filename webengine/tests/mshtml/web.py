# web.py HTML PORT_FILE RESULT_FILE: a web site on this computer whose page reports to /done
import http.server, sys, time
html, port, result = sys.argv[1:]
class Site(http.server.BaseHTTPRequestHandler):
    def answer(self, body, code=200, **headers):
        self.send_response(code)
        for k, v in {'Content-Type': 'text/html', 'Content-Length': str(len(body)), **headers}.items(): self.send_header(k, v)
        self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        if self.path == '/redirect': return self.answer(b'', 302, Location='file:///C:/secret/secret.txt')
        if self.path == '/parts.html':      # in two parts, the second one starting inside the script
            one = b'<html><head><meta http-equiv="X-UA-Compatible" content="IE=8"><title>p</title></head><body><script>/*' + b'-' * 20000 + b'*/ var s ='
            two = b' \'<x:a><x:b c="1"/></x:a><img src="mk:@a">\';</script></body></html>'
            self.send_response(200); self.send_header('Content-Type', 'text/html'); self.send_header('Content-Length', str(len(one + two))); self.end_headers()
            self.wfile.write(one); self.wfile.flush(); time.sleep(0.5); self.wfile.write(two); return
        if self.path == '/own.xml': return self.answer(b'<own/>', **{'Content-Type': 'text/xml'})
        body = {'/': open(html, 'rb').read(), '/ok.txt': b'ok', '/other.html': b'<body>other</body>'}.get(self.path)
        self.answer(body or b'', 200 if body else 404)
    def do_POST(self):
        text = self.rfile.read(int(self.headers['Content-Length'])); self.answer(b'thanks'); open(result, 'wb').write(text + b'\n')
    def log_message(self, *args): pass
s = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Site); open(port, 'w').write(str(s.server_port)); s.serve_forever()
