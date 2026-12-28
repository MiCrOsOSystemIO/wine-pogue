'use strict';
/* Chromium sessions (cookies, storage, caches), what their requests may reach, and the app's own address schemes:
 *   ms-appx-web://<package>/path, ms-appx://...   files of the app's package
 *   ms-appdata://<package>/local|roaming|temp/... files of its data folders
 *   ms-local-stream://...                         answered by the app (IUriToStreamResolver)
 *   uwpweb-string://<id>/                         HTML given as a string
 * These are "standard" schemes to Chromium, so an address without a host (ms-appx-web:///path) gets the path's first
 * part as its host: appPath() puts that right. */
const { protocol, session, net } = require('electron');
const fs = require('fs');
const path = require('path');
const { Readable } = require('stream');
const wire = require('./wire.js');
const lan = require('./lan.js');

const APP_SCHEMES = ['ms-appx-web', 'ms-appx', 'ms-appdata', 'ms-local-stream', 'uwpweb-string'];
const sessions = new Set();
const pages = new Map();     // webContents id -> page (uwpweb.js, mshtml.js)
const strings = new Map();   // uwpweb-string's pages
let lastString = 0;

/* schemes of the app's own (WebView2's CustomSchemeRegistrations): name, s when secure, a when it has a host */
const ownSchemes = (process.env.WINE_UWP_WEBENGINE_SCHEMES || '').split(',').filter(Boolean).map(x => { const [name, flags] = x.split('|'); return { name, secure: /s/.test(flags), host: /a/.test(flags) }; });

function registerSchemes() {
  protocol.registerSchemesAsPrivileged([...APP_SCHEMES.map(scheme => ({
    scheme, privileges: { standard: true, secure: true, supportFetchAPI: true, corsEnabled: true, stream: true, codeCache: true },
  })), ...ownSchemes.map(s => ({ scheme: s.name, privileges: { standard: s.host, secure: s.secure, supportFetchAPI: true, corsEnabled: true, stream: true } })),
    /* Chromium's own, whose answers are sessions' (setup): films in them are read as they come */
    { scheme: 'file', privileges: { stream: true } }]);
}

/* a page's address for a string; the last few are kept, for reloads and going back */
function addString(html) {
  const id = ++lastString;
  strings.set(String(id), html);
  if (strings.size > 32) strings.delete(strings.keys().next().value);
  return `uwpweb-string://s${id}/`;     // (a number would be read as an IP address)
}

/* ---- files ---- */

const types = {
  html: 'text/html', htm: 'text/html', xhtml: 'application/xhtml+xml', js: 'text/javascript', mjs: 'text/javascript',
  css: 'text/css', json: 'application/json', svg: 'image/svg+xml', png: 'image/png', jpg: 'image/jpeg', jpeg: 'image/jpeg',
  gif: 'image/gif', webp: 'image/webp', avif: 'image/avif', ico: 'image/x-icon', bmp: 'image/bmp', txt: 'text/plain',
  xml: 'text/xml', woff: 'font/woff', woff2: 'font/woff2', ttf: 'font/ttf', otf: 'font/otf', eot: 'application/vnd.ms-fontobject',
  mp4: 'video/mp4', m4v: 'video/mp4', webm: 'video/webm', mp3: 'audio/mpeg', m4a: 'audio/mp4', aac: 'audio/aac',
  wav: 'audio/wav', ogg: 'audio/ogg', wasm: 'application/wasm', pdf: 'application/pdf', manifest: 'text/cache-manifest',
};
const typeOf = file => types[path.extname(file).slice(1).toLowerCase()] || '';

/* relative (from an address) below folder, whatever its letters' case, as on Windows; null when it isn't there */
function findFile(folder, relative) {
  let at = folder;
  let parts;
  try { parts = decodeURIComponent(relative).split(/[\\/]+/).filter(p => p && p !== '.'); } catch (e) { return null; }
  if (parts.includes('..') || parts.some(p => p.includes('\0'))) return null;
  for (const part of parts) {
    let next = path.join(at, part);
    if (!fs.existsSync(next)) {
      const lower = part.toLowerCase();
      let found;
      try { found = fs.readdirSync(at).find(n => n.toLowerCase() === lower); } catch (e) { return null; }
      if (!found) return null;
      next = path.join(at, found);
    }
    at = next;
  }
  return at;
}

/* one range of a file ("bytes=a-b"), or all of it: { status, headers, start, end } */
function fileAnswer(file, rangeHeader) {
  const stat = fs.statSync(file);
  const headers = { 'accept-ranges': 'bytes', 'cache-control': 'no-cache', 'access-control-allow-origin': '*' };
  const type = typeOf(file);
  if (type) headers['content-type'] = type;
  const m = /^bytes=(\d*)-(\d*)$/.exec(rangeHeader || '');
  let start = 0, end = stat.size - 1, status = 200;
  if (m && (m[1] || m[2])) {
    if (m[1]) { start = Number(m[1]); if (m[2]) end = Math.min(end, Number(m[2])); }
    else start = Math.max(0, stat.size - Number(m[2]));
    if (start > end) return { status: 416, headers: { ...headers, 'content-range': `bytes */${stat.size}`, 'content-length': '0' }, start: 0, end: -1 };
    status = 206;
    headers['content-range'] = `bytes ${start}-${end}/${stat.size}`;
  }
  headers['content-length'] = String(end - start + 1);
  return { status, headers, start, end };
}

function serveFile(folder, relative, request) {
  const file = folder && findFile(folder, relative);
  if (!file || !fs.statSync(file).isFile()) { wire.log(1, `not found: ${relative} in ${folder}`); return new Response('', { status: 404, headers: { 'access-control-allow-origin': '*' } }); }
  const a = fileAnswer(file, request.headers.get('range'));
  if (a.end < a.start || request.method === 'HEAD') return new Response(null, { status: a.status, headers: a.headers });
  if (a.end - a.start < 262144) {
    const buf = Buffer.allocUnsafe(a.end - a.start + 1), fd = fs.openSync(file, 'r');
    try { fs.readSync(fd, buf, 0, buf.length, a.start); } finally { fs.closeSync(fd); }
    return new Response(buf, { status: a.status, headers: a.headers });
  }
  return new Response(Readable.toWeb(fs.createReadStream(file, { start: a.start, end: a.end })), { status: a.status, headers: a.headers });
}

/* the path of an app address, whose host is the package's name or, for an address without one, the path's start */
function appPath(url, app) {
  const m = /^[a-z-]+:\/\/([^/?#]*)([^?#]*)/i.exec(url);
  if (!m) return '';
  const host = m[1].toLowerCase();
  return !host || host === app.name.toLowerCase() ? m[2] : `/${m[1]}${m[2]}`;
}

/* ---- sessions ---- */

const app = { name: '', package: '', local: '', roaming: '', temp: '' };   // the app's name and folders (Unix paths)

/* the page a request comes from: requests of workers and some of a page's own don't say, then any page of the session */
function pageOf(details, ses) {
  const page = pages.get(details.webContentsId);
  if (page) return page;
  for (const p of pages.values()) if (p.session === ses) return p;
  return null;
}

function isBlocked(url) {
  const m = /^(?:https?|wss?):\/\/(?:[^/?#]*@)?([^/:?#]*)/i.exec(url);
  if (!m) return false;
  const host = m[1].toLowerCase();
  return wire.config.blocked.some(name => name.endsWith('.') ? host.startsWith(name) : host === name || host.endsWith('.' + name));
}

/* offline (WINE_UWP_BLOCK_NET): only this computer, and what the app answers itself, which never gets to the network */
function isRemote(url) {
  const m = /^(?:https?|wss?|ftp):\/\/(?:[^/?#]*@)?(\[[^\]]*\]|[^/:?#]*)/i.exec(url);
  if (!m || /^(localhost|.*\.localhost|127\.[\d.]+|\[::1\])$/i.test(m[1])) return false;
  const host = m[1].toLowerCase();
  if (host === 'xboxlive.com' || host.endsWith('.xboxlive.com')) return false;
  for (const p of pages.values()) if ((p.maps && p.maps.has(host)) || p.intercept || (p.filters && p.filters.length)) return false;
  return true;
}

/* the web addresses that are the app itself: those its manifest lets use Windows' own objects (ApplicationContentUriRules
 * with a WindowsRuntimeAccess) and its start page. Only their hosts count: "https://*.example.com/a/*" is all of example.com */
let hosted = { folder: '', hosts: [] };
function isHosted(url) {
  if (hosted.folder !== app.package) {
    hosted = { folder: app.package, hosts: [] };
    let manifest = '';
    try { manifest = fs.readFileSync(findFile(app.package, 'AppxManifest.xml'), 'utf8').replace(/<!--[^]*?-->/g, ''); } catch (e) {}
    const add = match => hosted.hosts.push((/^[a-z*]+:\/\/(?:\*\.)?([^/:?#]*)/i.exec(match) || ['', '*'])[1].toLowerCase());
    for (const [rule] of manifest.matchAll(/<(?:\w+:)?Rule\b[^>]*>/g)) {
      const value = name => (new RegExp(`\\b${name}\\s*=\\s*["']([^"']*)`).exec(rule) || [])[1] || '';
      if (/^include$/i.test(value('Type')) && !/^(?:none)?$/i.test(value('WindowsRuntimeAccess'))) add(value('Match'));
    }
    for (const [, page] of manifest.matchAll(/\bStartPage\s*=\s*["'](https?:[^"']*)/gi)) add(page);
  }
  const m = /^(?:blob:|filesystem:)?[a-z]+:\/\/([^/:?#]*)/i.exec(url), host = m ? m[1].toLowerCase() : '';
  for (const p of pages.values()) if (p.maps && p.maps.has(host)) return true;     // a folder of the app's
  return hosted.hosts.some(h => h.includes('*') || host === h || host.endsWith('.' + h));
}

/* whether a request comes from a page of the web, which gets no look at the app's data folders: the frame or one it
 * is in is such a page (an empty or data: frame is as its parent); a navigation is judged by the frame around it */
const isWeb = url => /^(?:blob:|filesystem:)?(?:https?|wss?|ftp):/i.test(url) && !isHosted(url);
const ofWeb = frame => isWeb(frame.origin) || isWeb(frame.url);
function fromWeb(details, ses) {
  try {
    let frame = details.resourceType === 'subFrame' ? details.frame && details.frame.parent : details.frame;
    /* a worker's request says nothing of where it is from: refused when it can't be from a page of the app's own */
    if (!frame) return isWeb(details.referrer || '') || ![...pages.values()].some(p => p.session === ses && p.contents && !ofWeb(p.contents.mainFrame));
    for (; frame; frame = frame.parent) {
      if (ofWeb(frame)) return true;
      if (/^(?:ms-appx|ms-appdata|uwpweb-string|file)/i.test(frame.url)) return false;
    }
    return false;
  } catch (e) { return true; }      // the frame is gone
}

/* copies still being written: the helper waits for them before it ends (main.js) */
const copies = new Set();
function copyFile(from, to) {
  const copy = fs.promises.copyFile(from, to), done = () => copies.delete(copy);
  copies.add(copy);
  copy.then(done, done);
  return copy;
}
const copied = () => Promise.allSettled([...copies]);

function setup(ses) {
  if (sessions.has(ses)) return ses;
  sessions.add(ses);
  ses.setSpellCheckerEnabled(false);     // it would download dictionaries
  if (wire.config.offline)               // what isn't a request (WebRTC's own connections) gets a proxy that isn't there
    ses.setProxy({ proxyRules: 'socks5://127.0.0.1:9', proxyBypassRules: 'localhost;*.localhost;127.0.0.1/8;[::1]' }).catch(() => {});
  const guarded = lan.on && !wire.config.offline && lan.guard(ses);
  for (const scheme of ['ms-appx-web', 'ms-appx']) ses.protocol.handle(scheme, r => serveFile(app.package, appPath(r.url, app), r));
  /* Windows' own addresses of files, file:///C:/..., are in the drives' folders; others are Unix's */
  ses.protocol.handle('file', r => {
    const m = /^file:\/\/\/([a-z])(?::|%3a|\|)([^?#]*)/i.exec(r.url), folder = m && wire.config.drives.get(m[1].toLowerCase()), file = folder && findFile(folder, m[2]);
    if (!m) return net.fetch(r, { bypassCustomProtocolHandlers: true });
    if (!file || !fs.statSync(file).isFile()) { wire.log(1, `not found: ${r.url}`); return Response.error(); }
    const answer = serveFile(path.dirname(file), encodeURIComponent(path.basename(file)), r);
    answer.headers.delete('access-control-allow-origin');
    return answer;
  });
  ses.protocol.handle('ms-appdata', r => {
    const m = /^\/(local|roaming|temp)(\/.*)?$/i.exec(appPath(r.url, app));
    return m ? serveFile(app[m[1].toLowerCase()], m[2] || '', r) : new Response('', { status: 404 });
  });
  ses.protocol.handle('uwpweb-string', r => {
    const html = strings.get(new URL(r.url).host.slice(1));
    return html === undefined ? new Response('', { status: 404 }) : new Response(html, { headers: { 'content-type': 'text/html; charset=utf-8' } });
  });
  ses.protocol.handle('ms-local-stream', async r => {
    const page = pageOf({}, ses);
    const answer = page && await page.resource(r.url, r.method, r.headers, r.body ? Buffer.from(await r.arrayBuffer()) : null, 'stream');
    if (!answer) return new Response('', { status: 404 });
    if (!answer.headers['content-type']) { const t = typeOf(r.url.replace(/[?#].*/, '')); if (t) answer.headers['content-type'] = t; }
    return new Response(answer.body, { status: answer.status, headers: answer.headers });
  });
  for (const { name } of ownSchemes) ses.protocol.handle(name, async r => {
    const page = pageOf({}, ses), answer = page && await page.resource(r.url, r.method, r.headers, r.body ? Buffer.from(await r.arrayBuffer()) : null, 'scheme');
    return answer && !answer.modify ? new Response(answer.body, { status: answer.status, statusText: answer.reason, headers: answer.headers }) : Response.error();
  });
  ses.webRequest.onBeforeRequest((details, callback) => {
    if (guarded && /^(?:https?|wss?|ftp):/i.test(details.url)) guarded.then(() => request(details, callback), () => callback({ cancel: true }));
    else request(details, callback);
  });
  function request(details, callback) {
    if (wire.config.offline && isRemote(details.url)) { callback({ cancel: true }); return; }
    if (isBlocked(details.url)) { wire.log(0, `refused ${details.url}`); callback({ cancel: true }); return; }
    /* a whole page is left alone: nothing of the old one stays to read it */
    if (/^ms-appdata:/i.test(details.url) && details.resourceType !== 'mainFrame' && fromWeb(details, ses)) { wire.log(1, `refused to a web page: ${details.url}`); callback({ cancel: true }); return; }
    const page = pages.get(details.webContentsId);
    if (page && page.request) { page.request(details, callback); return; }
    callback({});
  }
  ses.webRequest.onBeforeSendHeaders((details, callback) => {
    const page = pages.get(details.webContentsId), requestHeaders = page && page.sendHeaders && page.sendHeaders(details);
    callback(requestHeaders ? { requestHeaders } : {});
  });
  ses.webRequest.onHeadersReceived((details, callback) => {
    const page = pages.get(details.webContentsId), responseHeaders = page && page.receivedHeaders && page.receivedHeaders(details);
    callback(responseHeaders ? { responseHeaders } : {});
  });
  ses.setPermissionRequestHandler((contents, permission, callback, details) => {
    const page = contents && pages.get(contents.id);
    if (page && page.permission) page.permission(permission, details, callback);
    else callback(false);
  });
  ses.setPermissionCheckHandler((contents, permission) => ['clipboard-sanitized-write', 'fullscreen', 'pointerLock', 'background-sync', 'storage-access'].includes(permission));
  ses.on('will-download', (event, item, contents) => {
    const page = contents && pages.get(contents.id);
    if (page && page.download) page.download(event, item);
    else event.preventDefault();
  });
  return ses;
}

/* folder: a Unix path, '' for the process's own */
const open = folder => setup(folder ? session.fromPath(folder) : session.defaultSession);
const openPrivate = name => setup(session.fromPartition(`private-${name}`));

module.exports = { registerSchemes, ownSchemes, addString, findFile, fileAnswer, typeOf, sessions, pages, app, open, openPrivate, isBlocked, net, copyFile, copied };
