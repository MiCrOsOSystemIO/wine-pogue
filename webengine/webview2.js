'use strict';
/* A page of the WebView2 runtime (dlls/embeddedbrowserwebview in Wine): a web view (uwpweb.js) that also gives the app
 * its frames, requests and responses, downloads, menus, new windows, certificates, printing and developer tools.
 * Messages 300 and up; those the app waits for in its own time carry a cookie and are answered with ANSWER. */
const { app, BrowserWindow, nativeImage, nativeTheme } = require('electron');
const fs = require('fs');
const path = require('path');
const { S_OK, S_FALSE, E_FAIL } = require('./wire.js');
const sessions = require('./sessions.js');
const uwpweb = require('./uwpweb.js');
const texts = require('./texts.js');

const X = {   // from the app
  FILTERS: 300, CDP: 301, CDP_LISTEN: 302, EVAL: 303, EVAL_RESULT: 304, FRAME_MESSAGE: 305, FRAME_HOST: 306, PRINT: 307, FAVICON: 308,
  DOWNLOAD_OP: 309, BODY: 310, SHARED: 311, PROCESSES: 312, PERMISSION_SET: 313, PERMISSIONS: 314, EXTENSION: 315, OPTIONS: 316,
  SUSPEND: 317, COLOR_SCHEME: 318, MENU_COMMAND: 319, MOVE_FOCUS: 320, DEVTOOLS: 321, CLEAR: 322, MEMORY: 323, CAPTURE: 324, ADD_SCRIPT: 325,
  COOKIES: 326, LOCALE: 327, DELETE_PROFILE: 328, CLEAR_CERTIFICATES: 329, PRINT_NOW: 330, NO_ACCELERATOR: 331, FIND: 332, PDF_ITEMS: 333,
};
const Y = {   // to the app
  FRAME: 300, REQUEST: 301, RESPONSE: 302, NAV_STARTING: 303, DIALOG: 304, PERMISSION: 305, DOWNLOAD: 306, DOWNLOAD_STATE: 307, MENU: 308,
  AUTH: 309, CERTIFICATE: 310, CLIENT_CERTIFICATE: 311, NEW_WINDOW: 312, EXTERNAL: 313, FAVICON: 314, STATUS: 315, CDP: 316, TAB_OUT: 317,
  ZOOM: 318, PRINT: 319, SHARED_BACK: 320, PROCESSES: 321, FRAME_MESSAGE: 322, CRASHED: 323, DEVTOOLS: 324, FIND: 325, FOUND: 326, MESSAGE_FILES: 327, ANSWER: 399,
};
const F = { CREATED: 0, NAME: 1, DESTROYED: 2, STARTING: 3, LOADING: 4, DOM: 5, COMPLETED: 6 };   // of Y.FRAME
const O = { MESSAGES: 1, DIALOGS: 2, STATUS: 4, DEVTOOLS: 8, MENUS: 16, HOSTS: 32, ZOOM: 64, PINCH: 128, SWIPE: 256, ERROR_PAGE: 512, WANT_MENU: 1024, WANT_AUTH: 2048, WANT_RESPONSES: 4096, WANT_CERTIFICATES: 8192, ACCELERATORS: 16384 };

const CONTEXTS = ['', 'Document', 'Stylesheet', 'Image', 'Media', 'Font', 'Script', 'XHR', 'Fetch', 'TextTrack', 'EventSource', 'WebSocket', 'Manifest', 'SignedExchange', 'Ping', 'CSPViolationReport', 'Other'];
const lines = h => Object.entries(h || {}).map(([k, v]) => (Array.isArray(v) ? v : [v]).map(x => `${k}: ${x}`).join('\r\n')).join('\r\n');
const parse = text => { const list = []; for (const l of text.split(/\r?\n/)) { const m = /^([^:]+):\s*(.*)$/.exec(l); if (m) list.push([m[1].trim(), m[2]]); } return list; };

/* runs in Chromium's PDF viewer: hides the parts whose bits are in items, once they are there. Its toolbar has one save button and
 * no search button. */
const hidePdfItems = String(items => {
  let tries = 0;
  const hide = () => {
    const viewer = document.querySelector('pdf-viewer'), bar = viewer && viewer.shadowRoot && viewer.shadowRoot.querySelector('#toolbar'), root = bar && bar.shadowRoot;
    if (!root || !root.querySelector('#more')) { if (tries++ < 100) setTimeout(hide, 50); return; }
    const zoom = root.querySelectorAll('#zoom-controls cr-icon-button');
    const parts = [[1 | 4, [root.querySelector('#downloads')]], [2, [root.querySelector('#print')]], [8, [zoom[1]]], [16, [zoom[0]]], [32, [root.querySelector('#rotate')]],
      [64, [root.querySelector('#fit')]], [128, [root.querySelector('#twoPageViewButton')]], [256, [root.querySelector('#sidenavToggle'), viewer.shadowRoot.querySelector('#sidenav-container')]],
      [512, [root.querySelector('viewer-page-selector')]], [2048, [root.querySelector('#presentButton')]], [4096, [root.querySelector('#more')]]];
    for (const [bits, list] of parts) for (const e of list) if (e) e.style.display = items & bits ? 'none' : '';
  };
  hide();
});

/* WebView2's wildcards: * and ?, with \ before one that is meant */
function wildcard(pattern) {
  let re = '';
  for (let i = 0; i < pattern.length; i++) {
    const c = pattern[i];
    if (c === '\\' && i + 1 < pattern.length) re += pattern[++i].replace(/[^\w]/g, '\\$&');
    else re += c === '*' ? '.*' : c === '?' ? '.' : c.replace(/[^\w]/g, '\\$&');
  }
  return new RegExp(`^${re}$`, 'is');
}

/* a window a page opened, waiting for the app to say whose it becomes: what it asks for is held */
class Popup {
  constructor(win, opener) { this.win = win; this.opener = opener; this.held = []; this.session = opener.session; this.channel = opener.channel; this.waits = []; sessions.pages.set(win.webContents.id, this); this.id = win.webContents.id; }
  request(d, callback) { this.held.push([d, callback]); }
  initFor(event) { return { ...this.opener.initFor(event), hosts: [], scripts: [] }; }
  async ask() { return null; }
  told() {}
  serveNested() {}
  commandDone() {}
  release(page) { for (const [d, callback] of this.held.splice(0)) if (page) page.request(d, callback); else callback({ cancel: true }); }
}

/* ---- permissions the user or the app decided, kept in the profile ---- */
const KINDS = { geolocation: 3, notifications: 4, sensors: 5, 'clipboard-read': 6, fileSystem: 8, 'local-fonts': 10, midiSysex: 11, midi: 11, 'window-management': 12 };
class Permissions {
  constructor(ses) {
    this.file = ses.storagePath ? path.join(ses.storagePath, 'wine-permissions.json') : null;
    this.map = new Map();
    try { if (this.file) this.map = new Map(JSON.parse(fs.readFileSync(this.file, 'utf8'))); } catch (e) {}
  }
  static of(ses) { return ses.winePermissions || (ses.winePermissions = new Permissions(ses)); }
  get(kind, origin) { return this.map.get(`${kind} ${origin}`) || 0; }
  set(kind, origin, state) {
    if (state) this.map.set(`${kind} ${origin}`, state); else this.map.delete(`${kind} ${origin}`);
    if (this.file) try { fs.writeFileSync(this.file, JSON.stringify([...this.map])); } catch (e) {}
  }
}

const origin = url => { try { return new URL(url).origin; } catch (e) { return url || ''; } };

/* whether a frame's document may use an object given to some origins ("*" and "https://*.example.com" too); one of the
 * page's own may without being named */
function allowed(from, frame) {
  let own = origin(frame.url), top = '';
  try {
    top = origin(frame.top.url);
    if (frame.origin === 'null' && frame.top.origin !== 'null') own = 'null';      // a sandboxed one is nobody's, whatever its address
  } catch (e) {}
  return own === top || from.some(o => o === '*' || wildcard(o.replace(/\/$/, '')).test(own));
}

class Page extends uwpweb.Page {
  constructor(channel) {
    super(channel);
    this.filters = [];
    this.options = O.MESSAGES | O.DIALOGS | O.STATUS | O.DEVTOOLS | O.MENUS | O.HOSTS | O.ZOOM | O.PINCH | O.ERROR_PAGE | O.ACCELERATORS;
    this.heard = new Set();        // developer tools events the app listens to
    this.frames = new Map();       // frameTreeNodeId -> { frame, name, parent }
    this.navs = new Map();         // frame -> its navigation's id
    this.lastNav = 1000000;
    this.downloads = new Map();
    this.bodies = new Map();
    this.kind = 2;
    this.extra = new Map();        // request id -> headers the app changed
    this.trusted = new Set();
    this.ancestors = new Map();    // request id -> pages the app lets show a frame, whatever its server says
    this.skip = 0;
    this.pids = '';
  }

  answer(cookie, status, fill) { this.channel.post(Y.ANSWER, w => { w.u32(cookie).u32(status >>> 0); if (fill) fill(w); }); }

  listen(c) {
    super.listen(c);
    c.on('frame-created', (event, { frame }) => this.frameCreated(frame));
    c.on('did-frame-navigate', (event, url, status, text, main, pid, rid) => {
      if (this.pdfHidden && url.startsWith('chrome-extension:')) this.pdfToolbar();
      if (main || this.quiet) return;
      const frame = require('electron').webFrameMain.fromId(pid, rid), id = frame && frame.frameTreeNodeId;
      if (id === undefined) return;
      this.frameStatus = this.frameStatus || new Map();
      this.frameStatus.set(id, status > 0 ? status : 200);
      this.frame(F.LOADING, id, url);
      this.frameNames();
    });
    c.on('did-fail-load', (event, code, text, url, main, pid, rid) => {
      if (this.quiet || code === -3) return;
      if (main) { this.errorPage(c, text, code, url); return; }
      const frame = require('electron').webFrameMain.fromId(pid, rid);
      if (frame) this.frame(F.COMPLETED, frame.frameTreeNodeId, url, 0, uwpweb.netError(code));
    });
    c.on('found-in-page', (event, found) => { if (found.finalUpdate) this.channel.post(Y.FOUND, w => w.u32(found.activeMatchOrdinal).u32(found.matches)); });
    c.on('page-favicon-updated', (event, icons) => { this.icon = icons[0] || ''; this.channel.post(Y.FAVICON, w => w.str(this.icon)); });
    c.on('update-target-url', (event, url) => { if (this.options & O.STATUS) this.channel.post(Y.STATUS, w => w.str(url)); });
    c.on('certificate-error', (event, url, error, certificate, callback, main) => {
      const key = `${certificate.fingerprint} ${origin(url)}`;
      if (this.trusted.has(key)) { event.preventDefault(); callback(true); return; }
      if (!(this.options & O.WANT_CERTIFICATES)) return;
      event.preventDefault();
      this.channel.call(Y.CERTIFICATE, w => { w.str(url).str(error); this.certificate(w, certificate); }).then(({ status, r }) => {
        const action = status === S_OK ? r.u32() : 1;      // 0 always allow, 1 cancel, 2 default
        if (action === 0) this.trusted.add(key);
        callback(action === 0);
      });
    });
    c.on('select-client-certificate', (event, url, list, callback) => {
      event.preventDefault();
      this.channel.call(Y.CLIENT_CERTIFICATE, w => { w.str(url).u32(list.length); for (const x of list) this.certificate(w, x); }).then(({ status, r }) => { if (status === S_OK) callback(list[r.u32()]); else callback(); });
    });
    c.on('did-finish-load', () => { if (!this.quiet) this.processesNow(); });
    c.on('did-create-window', (win, d) => this.opened(win, d));
  }

  certificate(w, c) {
    w.str(c.subjectName).str(c.issuerName).f64(c.validStart).f64(c.validExpiry).str(c.serialNumber).str(c.data);
    const chain = [];
    for (let i = c.issuerCert; i && chain.length < 8 && i !== i.issuerCert; i = i.issuerCert) chain.push(i.data);
    w.u32(chain.length);
    for (const pem of chain) w.str(pem);
  }

  /* what browsers show for a page that didn't load, unless the app does that itself */
  errorPage(c, text, code, url) {
    if (!(this.options & O.ERROR_PAGE)) return;
    const say = { '-105': 'Its address could not be found.', '-137': 'Its address could not be found.', '-106': 'There is no internet connection.', '-120': 'There is no internet connection.', '-121': 'Its address could not be found.', '-102': 'It refused the connection.', '-118': 'It took too long to answer.', '-7': 'It took too long to answer.' };
    const body = { title: texts.text('This page can\u2019t be reached'), why: texts.text(say[code] || (code <= -200 && code > -300 ? 'Its certificate is not valid, so the connection isn\u2019t private.' : 'Something went wrong while loading it.')), rtl: texts.rtl, url: this.url(url), text };
    c.mainFrame.executeJavaScript(`(b=>{document.documentElement.dir=b.rtl?'rtl':'ltr';document.documentElement.innerHTML='<head><style>body{font:16px Segoe UI,sans-serif;max-width:600px;margin:15vh auto;padding:0 24px;color:#333;background:#fff}h1{font-size:24px;font-weight:600}p{overflow-wrap:anywhere}small{color:#767676}</style></head><body><h1></h1><p></p><p></p><small></small></body>';const t=document.querySelectorAll('h1,p,small');[b.title,b.url,b.why,b.text].forEach((x,i)=>{t[i].textContent=x});document.title=b.title})(${JSON.stringify(body)})`).catch(() => {});
  }

  /* ---- new windows ---- */

  windowOpened(d) {
    this.opening = d;
    return { action: 'allow', overrideBrowserWindowOptions: this.windowOptions(800, 600, true) };
  }

  opened(win, d) {
    const popup = new Popup(win, this), url = d.url, features = {};
    for (const part of String((this.opening && this.opening.features) || '').split(/[\s,]+/)) {
      const [k, v] = part.toLowerCase().split('='), name = { left: 'x', screenx: 'x', top: 'y', screeny: 'y', width: 'width', innerwidth: 'width', height: 'height', innerheight: 'height' }[k];
      if (name && /^\d+$/.test(v || '')) features[name] = Number(v);
    }
    const { pages } = require('./pages.js');
    this.channel.call(Y.NEW_WINDOW, w => w.str(this.url(url)).str(d.frameName).u32(this.gesture ? 1 : 0)
      .u32(features.x === undefined ? 0 : 1).u32(features.width === undefined ? 0 : 1).u32(features.x || 0).u32(features.y || 0).u32(features.width || 0).u32(features.height || 0)
      .str(this.url(this.contents.getURL())).u32(this.contents.mainFrame.frameTreeNodeId)).then(({ status, r }) => {
      const target = status === S_OK ? pages.get(r.u32()) : null;
      if (!target || !target.adopt) { popup.release(null); sessions.pages.delete(popup.id); if (!win.isDestroyed()) win.destroy(); return; }
      target.adopt(win);
      popup.release(target);
    });
  }

  /* another page's window becomes this page's */
  adopt(win) {
    const old = this.win, [width, height] = old.getContentSize();
    sessions.pages.delete(this.contentsId);
    old.removeAllListeners('close');
    old.destroy();
    this.frames.clear();
    this.quiet = false;
    this.attachWindow(win);
    win.setContentSize(width, height);
    this.applyZoom();
    this.ready = Promise.resolve();
    this.firstBlank = false;
    if (!this.visible) this.contents.stopPainting();
  }

  external(url, frame) {
    this.channel.call(Y.EXTERNAL, w => w.str(url).str(origin(this.contents.getURL())).u32(this.gesture ? 1 : 0).u32(frame ? 1 : 0));
  }

  /* ---- frames ---- */

  frame(kind, id, url, ok, status) {
    if (this.quiet) return;
    if (kind === F.STARTING) this.navs.set(id, ++this.lastNav);
    this.channel.post(Y.FRAME, w => w.u32(kind).u32(id).str(this.url(url)).u32(this.navs.get(id) || 0).u32(ok ? 1 : 0).u32(status || 0));
  }

  frameCreated(frame) {
    if (this.quiet || !frame || !frame.parent) return;
    const id = frame.frameTreeNodeId;
    if (this.frames.has(id)) { this.frames.get(id).frame = frame; return; }
    this.frames.set(id, { frame, name: frame.name });
    this.channel.post(Y.FRAME, w => w.u32(F.CREATED).u32(id).str(frame.name).u32(frame.parent.frameTreeNodeId).u32(frame.parent.parent ? 0 : 1).u32(0));
  }

  /* what became of the frames we know: gone, or named otherwise */
  frameNames() {
    for (const [id, f] of this.frames) {
      let now = null;
      try { now = !f.frame.isDestroyed() && !f.frame.detached ? f.frame.name : null; } catch (e) {}
      if (now === null) { const live = this.contents.mainFrame.framesInSubtree.find(x => x.frameTreeNodeId === id); if (live) { f.frame = live; now = live.name; } }
      if (now === null) { this.frames.delete(id); this.navs.delete(id); this.channel.post(Y.FRAME, w => w.u32(F.DESTROYED).u32(id).str('').u32(0).u32(0).u32(0)); }
      else if (now !== f.name) { f.name = now; this.channel.post(Y.FRAME, w => w.u32(F.NAME).u32(id).str(now).u32(0).u32(0).u32(0)); }
    }
  }

  frameOf(id) { if (!id) return this.contents.mainFrame; const f = this.frames.get(id); return f && !f.frame.isDestroyed() ? f.frame : null; }

  initFor(event) {
    const r = super.initFor(event), frame = event.senderFrame;
    if (!(this.options & O.HOSTS)) r.hosts = [];
    r.hosts = r.hosts.filter(([n]) => !/^\d+\//.test(n));       // a frame's own are kept as "its id/name"
    if (frame && frame.parent && this.options & O.HOSTS) { const f = this.frames.get(frame.frameTreeNodeId); r.hosts = f && f.hosts ? [...f.hosts].filter(([, from]) => allowed(from, frame)).map(([n]) => [n, false]) : []; }
    r.webview2 = true;
    return r;
  }

  told(kind, args, event) {
    const frame = event.senderFrame, sub = frame && frame.parent ? frame.frameTreeNodeId : 0;
    switch (kind) {
      case 'message':
        if (!(this.options & O.MESSAGES)) return;
        if (args[2]) this.channel.post(Y.MESSAGE_FILES, w => { w.u32(args[2].length); for (const p of args[2]) w.str(p); });    // the next message's
        if (sub) { this.channel.post(Y.FRAME_MESSAGE, w => w.u32(sub).str(this.url(frame.url)).str(args[0]).u32(args[1] === null ? 0 : 1).str(args[1])); return; }
        break;
      case 'loaded': if (sub) { this.frame(F.DOM, sub, frame.url); const s = this.frameStatus && this.frameStatus.get(sub) || 200; this.frame(F.COMPLETED, sub, frame.url, s < 400, s); this.frameNames(); } return;
      case 'print': this.channel.post(Y.PRINT); return;
      case 'accelerator': this.accelerator(args[0]); return;
      case 'tabout': this.channel.post(Y.TAB_OUT, w => w.u32(args[0] ? 1 : 0)); return;
      case 'buffer': this.channel.post(Y.SHARED_BACK, w => w.u32(args[0]).bytes(Buffer.from(args[1]))); return;
    }
    super.told(kind, args, event);
  }

  /* a key browsers act on, which the page left alone */
  accelerator(name) {
    const skip = this.skip;
    this.skip = 0;
    if (!(this.options & O.ACCELERATORS) || Date.now() - skip < 1000) return;
    const c = this.contents, steps = [0.25, 0.33, 0.5, 0.67, 0.75, 0.8, 0.9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5];
    const zoom = z => { if (z && this.options & O.ZOOM && z !== this.zoom) { this.zoom = z; this.applyZoom(); this.zoomed(); } };
    switch (name) {
      case 'reload': this.kind = 0; c.reload(); break;
      case 'refresh': this.kind = 0; c.reloadIgnoringCache(); break;
      case 'back': if (c.navigationHistory.canGoBack()) { this.kind = 1; c.navigationHistory.goBack(); } break;
      case 'forward': if (c.navigationHistory.canGoForward()) { this.kind = 1; c.navigationHistory.goForward(); } break;
      case 'print': this.channel.post(Y.PRINT); break;
      case 'devtools': if (this.options & O.DEVTOOLS) this.channel.post(Y.DEVTOOLS); break;
      case 'find': this.channel.post(Y.FIND, w => w.u32(0)); break;
      case 'findnext': this.channel.post(Y.FIND, w => w.u32(1)); break;
      case 'findback': this.channel.post(Y.FIND, w => w.u32(2)); break;
      case 'larger': zoom(steps.find(x => x > this.zoom + 0.001)); break;
      case 'smaller': zoom(steps.reverse().find(x => x < this.zoom - 0.001)); break;
      case 'normal': zoom(1); break;
    }
  }

  run(cmd, frame) {
    if (!frame && (cmd.k === 'host' || cmd.k === 'unhost') && /^\d+\//.test(cmd.name)) return Promise.resolve({ value: null });
    return super.run(cmd, frame);
  }

  unloading() {}      // stays: the page's script has asked already (uwpweb-preload.js)

  async ask(kind, args, event) {
    const from = event && event.senderFrame;
    if (kind === 'host' && args[0] === 'root' && from && from.parent) {
      const f = this.frames.get(from.frameTreeNodeId), given = f && f.hosts && f.hosts.get(args[2]);
      if (!given || !allowed(given, from)) return { error: `no host object ${args[2]}` };
      args = ['root', args[1], `${from.frameTreeNodeId}/${args[2]}`, args[3]];
    }
    if (kind === 'dialog' && !(this.options & O.DIALOGS)) {
      const { status, r } = await this.channel.call(Y.DIALOG, w => w.u32(args[0]).str(this.url(event && event.senderFrame ? event.senderFrame.url : this.contents.getURL())).str(args[1]).str(args[2]));
      return { ok: status === S_OK, text: r.str() };
    }
    return super.ask(kind, args, event);
  }

  /* ---- navigation and requests ---- */

  request(d, callback) {
    const sub = d.resourceType === 'subFrame';
    if (this.quiet || (d.resourceType !== 'mainFrame' && !sub)) { callback({}); return; }
    const id = sub && d.frame ? d.frame.frameTreeNodeId : 0;
    if (sub) this.navs.set(id, ++this.lastNav);
    const headers = [['User-Agent', this.agent], ['Accept', 'text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,*/*;q=0.8'], ['Upgrade-Insecure-Requests', '1'], ...(d.referrer ? [['Referer', d.referrer]] : [])];
    const given = headers.map(([k, v]) => `${k}: ${v}`).join('\r\n');
    const navigation = this.navigation;
    this.channel.call(Y.NAV_STARTING, w => w.str(this.url(d.url)).u32(id).u32(sub ? this.navs.get(id) : this.navigation).u32(this.gesture ? 1 : 0).u32(this.asked === d.id ? 1 : 0).u32(this.kind).str(given)).then(({ status, r }) => {
      if (!sub && this.navigation === navigation) { this.asked = d.id; this.kind = 2; }
      if (status === S_FALSE) {
        if (!sub) { this.refused(d, navigation); this.channel.post(uwpweb.E.COMPLETED, w => w.str(this.url(d.url)).u32(0).u32(navigation).u32(0).u32(0x80004004)); }
        callback({ cancel: true });
        return;
      }
      const now = r.str(), ancestors = r.str();
      if (sub && ancestors) this.ancestors.set(d.id, ancestors);
      if (now && now !== given) this.extra.set(sub ? `sub ${d.url}` : d.url, [parse(given).map(([k]) => k), parse(now)]);
      callback({});
    });
  }

  /* the headers the app changed as the navigation started */
  sendHeaders(d) {
    const key = d.resourceType === 'subFrame' ? `sub ${d.url}` : d.url, change = (d.resourceType === 'mainFrame' || d.resourceType === 'subFrame') && this.extra.get(key);
    if (!change) return null;
    this.extra.delete(key);
    return this.changeHeaders(change, d.requestHeaders);
  }

  changeHeaders(change, headers) {
    const out = { ...headers }, find = n => Object.keys(out).find(k => k.toLowerCase() === n.toLowerCase());
    for (const name of change[0]) if (!change[1].some(([k]) => k.toLowerCase() === name.toLowerCase())) { const k = find(name); if (k) delete out[k]; }
    for (const [name, value] of change[1]) { const k = find(name); if (k) out[k] = value; else out[name] = value; }
    return out;
  }

  receivedHeaders(d) {
    const given = this.ancestors.get(d.id);
    if (!given) return null;
    if (!(d.statusCode >= 300 && d.statusCode < 400)) this.ancestors.delete(d.id);
    const parent = d.frame && d.frame.parent ? origin(d.frame.parent.url) : '';
    if (!given.split(/\s+/).some(o => o && (o === '*' || wildcard(o.replace(/\/$/, '')).test(parent)))) return null;
    const out = {};
    for (const [name, values] of Object.entries(d.responseHeaders || {})) {
      if (/^x-frame-options$/i.test(name)) continue;
      out[name] = /^content-security-policy$/i.test(name) ? values.map(v => v.split(';').filter(x => !/^\s*frame-ancestors\b/i.test(x)).join(';')) : values;
    }
    return out;
  }

  extraPatterns() { return this.filters.map(f => ({ urlPattern: f.pattern, ...(CONTEXTS[f.context] ? { resourceType: CONTEXTS[f.context] } : {}) })); }

  wants(url, type) {
    if (type === 'Preflight') type = 'Fetch';
    if (type === 'Prefetch') type = 'Other';
    return this.filters.some(f => (!f.context || CONTEXTS[f.context] === type) && f.re.test(url));
  }

  async resource(url, method, headers, body, how) {
    if (this.wants(url, how === 'local' || how === 'scheme' ? 'Document' : how) || this.filters.some(f => !f.context && f.re.test(url))) {
      let list = headers ? (headers.entries ? [...headers.entries()] : Object.entries(headers)) : [];
      const change = (how === 'Document' || how === 'local' || how === 'scheme') && (this.extra.get(url) || this.extra.get(`sub ${url}`));
      if (change) list = Object.entries(this.changeHeaders(change, Object.fromEntries(list)));
      const { status, r } = await this.channel.call(Y.REQUEST, w => w.str(this.url(url)).str(method).str(list.map(([k, v]) => `${k}: ${v}`).join('\r\n')).bytes(body || Buffer.alloc(0)).u32(Math.max(1, CONTEXTS.indexOf(how) > 0 ? CONTEXTS.indexOf(how) : how === 'scheme' ? 1 : 16)));
      if (status === S_OK) return { status: r.u32() || 200, reason: r.str(), headers: Object.fromEntries(parse(r.str()).map(([k, v]) => [k.toLowerCase(), v])), headerList: null, body: Buffer.from(r.bytes()) };
      if (status === S_FALSE && r.u32()) return { modify: { url: r.str(), method: r.str(), headers: parse(r.str()).map(([name, value]) => ({ name, value })), body: Buffer.from(r.bytes()) } };
    }
    return how === 'local' ? super.resource(url, method, headers, body, how) : null;
  }

  debugMessage(method, p, session) {
    if (this.heard.has(method)) this.channel.post(Y.CDP, w => w.str(method).str(JSON.stringify(p)).str(session));
    if (method === 'Page.frameDetached') setTimeout(() => { if (this.win) this.frameNames(); }, 0);
    if (this.options & O.WANT_RESPONSES) {
      if (method === 'Network.requestWillBeSent') { this.bodies.set(p.requestId, { request: p.request }); if (this.bodies.size > 2000) this.bodies.delete(this.bodies.keys().next().value); }
      if (method === 'Network.responseReceived') {
        const b = this.bodies.get(p.requestId), q = b ? b.request : { url: p.response.url, method: 'GET', headers: {} };
        this.channel.post(Y.RESPONSE, w => w.str(this.url(q.url)).str(q.method).str(lines(p.response.requestHeaders || q.headers)).str(q.postData || '').u32(p.response.status).str(p.response.statusText).str(lines(p.response.headers)).str(p.requestId));
      }
      if (method === 'Network.loadingFinished' || method === 'Network.loadingFailed') { const b = this.bodies.get(p.requestId); if (b) { b.done = true; if (b.waits) for (const f of b.waits) f(); } }
    }
    super.debugMessage(method, p, session);
  }

  /* the buttons of the PDF viewer the app doesn't want (COREWEBVIEW2_PDF_TOOLBAR_ITEMS) */
  pdfToolbar() {
    const frames = this.contents.mainFrame.framesInSubtree.filter(f => /^chrome-extension:\/\/mhjfbmdgcfjbbpaeojofohoefgiehjai\//.test(f.url));
    for (const f of frames) f.executeJavaScript(`(${hidePdfItems})(${this.pdfHidden || 0})`).catch(e => this.channel.log(1, `PDF toolbar: ${e.message}`));
  }

  /* ---- downloads ---- */

  download(event, item) {
    item.pause();
    const id = ++this.lastDownload || (this.lastDownload = 1);
    const temp = path.join(app.getPath('temp'), `pogueweb-${process.pid}-w${this.channel.id}-${id}`);
    item.setSavePath(temp);
    const d = { item, target: '', began: Date.now(), asked: false };
    this.downloads.set(id, d);
    const state = (how, reason, got = item.getReceivedBytes(), total = item.getTotalBytes(), resume = how === 1 && item.canResume()) => {
      const rate = got / Math.max(1, Date.now() - d.began);
      this.channel.post(Y.DOWNLOAD_STATE, w => w.u32(id).f64(got).f64(total).u32(how).u32(reason).u32(how === 1 && resume ? 1 : 0).f64(rate > 0 && total > got ? Date.now() + (total - got) / rate : 0));
    };
    /* 0 in progress, 1 interrupted, 2 done; reasons 26 the user cancelled, 28 paused, 12 the network, 1 the file */
    item.on('updated', (e, how) => { if (d.target) state(how === 'interrupted' ? 1 : item.isPaused() ? 1 : 0, how === 'interrupted' ? 12 : item.isPaused() ? 28 : 0); });
    /* a small one may be here before the app has said where to */
    let answered;
    const answer = new Promise(done => { answered = done; });
    item.on('done', async (e, how) => {
      await answer;
      let reason = how === 'cancelled' ? 26 : how === 'completed' ? 0 : 12;
      /* asked now: the item may be gone by the time a large file is copied */
      const got = item.getReceivedBytes(), total = item.getTotalBytes(), resume = item.canResume();
      if (how === 'completed' && d.target) { try { await sessions.copyFile(temp, d.target); } catch (err) { this.channel.log(2, err.message); reason = 1; } }
      fs.rmSync(temp, { force: true });
      if (d.target) state(reason ? 1 : 2, reason, got, total, resume);
      this.downloads.delete(id);
    });
    this.channel.call(Y.DOWNLOAD, w => w.u32(id).str(item.getURL()).str(item.getFilename()).str(item.getMimeType()).f64(item.getTotalBytes()).str(item.getContentDisposition())).then(({ status, r }) => {
      if (status === S_OK) d.target = r.str();
      d.began = Date.now();
      answered();
      if (status !== S_OK) item.cancel();
      else if (item.getState() === 'progressing') item.resume();
    });
  }

  permission(name, details, callback) {
    if (['fullscreen', 'pointerLock', 'clipboard-sanitized-write'].includes(name)) { callback(true); return; }
    const kinds = name === 'media' ? [...(details.mediaTypes && details.mediaTypes.includes('audio') ? [1] : []), ...(details.mediaTypes && details.mediaTypes.includes('video') ? [2] : [])] : [KINDS[name] || 0];
    const from = origin(details.requestingUrl), store = Permissions.of(this.session);
    let sub = 0;
    if (details.isMainFrame === false) for (const [id, f] of this.frames) { try { if (f.frame.url === details.requestingUrl || (!sub && origin(f.frame.url) === from)) sub = id; } catch (e) {} }
    (async () => {
      for (const kind of kinds.length ? kinds : [0]) {
        let state = store.get(kind, from);
        if (!state) {
          const { status, r } = await this.channel.call(Y.PERMISSION, w => w.u32(kind).str(this.url(details.requestingUrl)).u32(this.gesture ? 1 : 0).u32(sub));
          state = status === S_OK ? r.u32() : 2;
          if (status === S_OK && r.u32()) store.set(kind, from, state);
        }
        if (state !== 1) { callback(false); return; }
      }
      callback(true);
    })();
  }

  menu(p, flags) {
    if (!(this.options & O.WANT_MENU)) return false;
    this.menuFrame = p.frame;
    const kind = p.mediaType === 'image' ? 1 : p.selectionText ? 2 : p.mediaType === 'audio' ? 3 : p.mediaType === 'video' ? 4 : 0;
    this.menuAt = p;
    this.channel.call(Y.MENU, w => w.u32(p.x).u32(p.y).u32(flags).u32(kind).u32(p.frame && p.frame.parent ? 0 : 1).str(this.url(p.pageURL)).str(this.url(p.frameURL || p.pageURL)).str(p.linkURL).str(p.linkText).str(p.srcURL).str(p.selectionText));
    return true;
  }

  async login(d, auth, callback) {
    if (!(this.options & O.WANT_AUTH)) return super.login(d, auth, callback);
    const { status, r } = await this.channel.call(Y.AUTH, w => w.str(d.url).str(`${auth.scheme[0].toUpperCase()}${auth.scheme.slice(1)} realm="${auth.realm}"`));
    if (status === S_OK) callback(r.str(), r.str());
    else if (status === S_FALSE) callback();
    else super.login(d, auth, callback);
  }

  /* the app is told when the engine's processes are others than before */
  processesNow() {
    const now = app.getAppMetrics().map(p => p.pid).sort().join(' ');
    if (now !== this.pids) { this.pids = now; this.channel.post(Y.PROCESSES); }
  }

  crashed(d) { this.channel.post(Y.CRASHED, w => w.str(d.reason).u32(d.exitCode)); this.frames.clear(); }
  zoomed() { this.channel.post(Y.ZOOM, w => w.f64(this.zoom)); }

  /* ---- the app's messages ---- */

  message(type, r, id) {
    if (type < 300) {
      if (type === uwpweb.M.RELOAD) this.kind = 0;
      else if (type === uwpweb.M.HISTORY) this.kind = 1;
      return super.message(type, r, id);
    }
    const c = this.contents;
    const cookie = [X.CDP, X.EVAL, X.EVAL_RESULT, X.PRINT, X.FAVICON, X.BODY, X.PERMISSIONS, X.PERMISSION_SET, X.EXTENSION, X.CLEAR, X.CAPTURE, X.SUSPEND, X.ADD_SCRIPT, X.COOKIES, X.CLEAR_CERTIFICATES, X.PRINT_NOW].includes(type) ? r.u32() : 0;
    const fail = e => { this.channel.log(1, `message ${type}: ${e && e.message || e}`); this.answer(cookie, E_FAIL, w => w.str(e && e.message || String(e))); };
    switch (type) {
      case X.FILTERS:
        this.filters = Array.from({ length: r.u32() }, () => { const pattern = r.str(), context = r.u32(); return { pattern, context, re: wildcard(pattern) }; });
        this.patterns();
        break;
      case X.CDP: {
        const session = r.str(), method = r.str(), params = r.str();
        return Promise.race([this.debug.sendCommand(method, params ? JSON.parse(params) : {}, session || undefined), new Promise((ok, no) => { this.crash = () => no(new Error('the page crashed')); })])
          .then(v => this.answer(cookie, S_OK, w => w.str(JSON.stringify(v))), e => this.answer(cookie, E_FAIL, w => w.str(JSON.stringify({ code: e.code || -32000, message: e.message }))));
      }
      case X.CDP_LISTEN: { const method = r.str(); if (r.u32()) this.heard.add(method); else this.heard.delete(method); break; }
      case X.EVAL: {
        const frame = r.u32(), code = r.str();
        return this.ready.then(() => { const f = this.frameOf(frame); return f ? this.run({ k: 'eval', code, json: true }, f) : { failed: true }; }).then(v => this.answer(cookie, S_OK, w => w.str(v.failed ? 'null' : v.value)), fail);
      }
      case X.EVAL_RESULT: {
        const code = r.str();
        return this.ready.then(() => this.debug.sendCommand('Runtime.evaluate', { expression: code, returnByValue: true, silent: true })).then(v => this.answer(cookie, S_OK, w => {
          const x = v.exceptionDetails;
          if (!x) { const value = v.result.value; w.u32(1).str(value === undefined ? 'null' : JSON.stringify(value)).u32(typeof value === 'string' ? 1 : 0).str(typeof value === 'string' ? value : ''); return; }
          const o = x.exception || {}, text = String(o.description || x.text || ''), named = /^(\w*Error): ?([^\n]*)/.exec(text);
          w.u32(0).str('').u32(0).str('').u32(x.lineNumber || 0).u32(x.columnNumber || 0).str(named ? named[1] : o.className || '').str(named ? named[2] : o.value !== undefined ? String(o.value) : text).str(JSON.stringify(o.value === undefined ? {} : o.value));
        }), fail);
      }
      case X.FRAME_MESSAGE: { const f = this.frameOf(r.u32()), text = r.str(), string = !!r.u32(); if (f) return this.run({ k: 'message', text, string }, f); break; }
      case X.FRAME_HOST: {
        const f = this.frames.get(r.u32()), name = r.str(), add = !!r.u32(), origins = Array.from({ length: r.u32() }, () => r.str());
        if (!f) break;
        f.hosts = f.hosts || new Map();
        if (add) f.hosts.set(name, origins); else f.hosts.delete(name);
        return this.run(add ? { k: 'host', name, onWindow: false } : { k: 'unhost', name }, f.frame);
      }
      case X.PRINT: {
        const o = { printBackground: !!r.u32(), landscape: !!r.u32(), displayHeaderFooter: !!r.u32() };
        const [scale, width, height, top, bottom, left, right] = Array.from({ length: 7 }, () => r.f64());
        Object.assign(o, { scale, pageSize: { width, height }, margins: { top, bottom, left, right } });
        const title = r.str(), footer = r.str(), esc = s => s.replace(/[&<>]/g, x => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' }[x]));
        o.pageRanges = r.str();
        if (o.displayHeaderFooter) {
          o.headerTemplate = `<div style="font-size:8px;width:100%;margin:0 24px;display:flex;justify-content:space-between"><span class="date"></span><span>${title ? esc(title) : '<span class="title"></span>'}</span></div>`;
          o.footerTemplate = `<div style="font-size:8px;width:100%;margin:0 24px;display:flex;justify-content:space-between"><span>${footer ? esc(footer) : '<span class="url"></span>'}</span><span><span class="pageNumber"></span>/<span class="totalPages"></span></span></div>`;
        }
        return c.printToPDF(o).then(data => this.answer(cookie, S_OK, w => w.bytes(data)), fail);
      }
      case X.PRINT_NOW: {
        const o = { silent: true, printBackground: !!r.u32(), landscape: !!r.u32() }, headers = !!r.u32();
        const [scale, width, height, top, bottom, left, right] = Array.from({ length: 7 }, () => r.f64());
        const title = r.str(), footer = r.str(), ranges = r.str(), printer = r.str(), px = inches => Math.round(inches * 96);
        o.copies = r.u32();
        o.pagesPerSheet = r.u32();
        o.collate = r.u32() !== 2;
        o.color = r.u32() !== 2;
        const duplex = r.u32();
        if (duplex) o.duplexMode = ['', 'simplex', 'longEdge', 'shortEdge'][duplex];
        if (printer) o.deviceName = printer;
        if (headers) { o.header = title || c.getTitle(); o.footer = footer || this.url(c.getURL()); }
        o.scaleFactor = Math.round(scale * 100);
        o.pageSize = { width: Math.round(width * 25400), height: Math.round(height * 25400) };
        o.margins = { marginType: 'custom', top: px(top), bottom: px(bottom), left: px(left), right: px(right) };
        o.pageRanges = ranges.split(',').map(x => /^\s*(\d+)?\s*(-)?\s*(\d+)?\s*$/.exec(x)).filter(m => m && (m[1] || m[3])).map(m => ({ from: Number(m[1] || 1) - 1, to: Number(m[3] || (m[2] ? 10000 : m[1])) - 1 }));
        return c.getPrintersAsync().catch(() => []).then(list => {
          if (!list.length || (printer && !list.some(p => p.name === printer))) { this.answer(cookie, S_OK, w => w.u32(1)); return; }     // no such printer
          c.print(o, (ok, why) => { if (!ok) this.channel.log(2, `print: ${why}`); this.answer(cookie, S_OK, w => w.u32(ok ? 0 : 2)); });
        });
      }
      case X.FIND: {
        const text = r.str(), forward = !!r.u32(), first = !!r.u32();
        if (text) c.findInPage(text, { forward, findNext: first }); else c.stopFindInPage('keepSelection');
        break;
      }
      case X.PDF_ITEMS: this.pdfHidden = r.u32(); this.pdfToolbar(); break;
      case X.NO_ACCELERATOR: this.skip = Date.now(); break;
      case X.FAVICON: {
        const jpeg = !!r.u32();
        if (!this.icon) { this.answer(cookie, S_OK, w => w.bytes(Buffer.alloc(0))); break; }
        return this.session.fetch(this.icon).then(a => a.arrayBuffer()).then(async b => {
          let image = nativeImage.createFromBuffer(Buffer.from(b));
          if (image.isEmpty()) {      // an SVG or ICO: drawn by the page's own engine
            const v = await this.debug.sendCommand('Runtime.evaluate', { awaitPromise: true, returnByValue: true, expression: `new Promise(d=>{const i=new Image;i.crossOrigin='anonymous';i.onload=()=>{const c=document.createElement('canvas');c.width=i.naturalWidth||32;c.height=i.naturalHeight||32;c.getContext('2d').drawImage(i,0,0,c.width,c.height);try{d(c.toDataURL())}catch(e){d('')}};i.onerror=()=>d('');i.src=${JSON.stringify(this.icon)}})` });
            if (v.result.value) image = nativeImage.createFromDataURL(v.result.value);
          }
          this.answer(cookie, S_OK, w => w.bytes(image.isEmpty() ? Buffer.alloc(0) : jpeg ? image.toJPEG(90) : image.toPNG()));
        }).catch(fail);
      }
      case X.DOWNLOAD_OP: { const d = this.downloads.get(r.u32()), op = r.u32(); if (d) [() => d.item.cancel(), () => d.item.pause(), () => { if (d.item.canResume() || d.item.isPaused()) d.item.resume(); }][op](); break; }
      case X.BODY: {
        const request = r.str(), b = this.bodies.get(request);
        const get = () => this.debug.sendCommand('Network.getResponseBody', { requestId: request }).then(v => this.answer(cookie, S_OK, w => w.bytes(Buffer.from(v.body, v.base64Encoded ? 'base64' : 'utf8'))), fail);
        if (b && !b.done) { (b.waits = b.waits || []).push(get); break; }
        return get();
      }
      case X.SHARED: { const f = this.frameOf(r.u32()), buffer = r.u32(), access = r.u32(), extra = r.str(), data = Buffer.from(r.bytes()); if (f) return this.run({ k: 'buffer', id: buffer, access, extra, data }, f); break; }
      case X.PROCESSES: return this.processes(id);
      case X.PERMISSION_SET: { const kind = r.u32(), from = origin(r.str()), state = r.u32(); Permissions.of(this.session).set(kind, from, state); this.answer(cookie, S_OK); break; }
      case X.PERMISSIONS: { const list = [...Permissions.of(this.session).map]; this.answer(cookie, S_OK, w => { w.u32(list.length); for (const [k, state] of list) { const at = k.indexOf(' '); w.u32(Number(k.slice(0, at))).str(k.slice(at + 1)).u32(state); } }); break; }
      case X.EXTENSION: return this.extension(cookie, r.u32(), r.str(), !!r.u32()).catch(fail);
      case X.OPTIONS: {
        const old = this.options;
        this.options = r.u32();
        this.settings.menus = !!(this.options & O.MENUS);
        this.settings.zoom = !!(this.options & O.ZOOM);
        if ((this.options ^ old) & O.WANT_RESPONSES) this.command(this.options & O.WANT_RESPONSES ? 'Network.enable' : 'Network.disable');
        c.setVisualZoomLevelLimits(1, this.options & O.PINCH ? 5 : 1).catch(() => {});
        break;
      }
      case X.SUSPEND: { const on = !!r.u32(); return this.debug.sendCommand('Page.setWebLifecycleState', { state: on ? 'frozen' : 'active' }).then(() => this.answer(cookie, S_OK), fail); }
      case X.COLOR_SCHEME: { const scheme = ['', 'light', 'dark'][r.u32()]; this.command('Emulation.setEmulatedMedia', { features: scheme ? [{ name: 'prefers-color-scheme', value: scheme }] : [] }); break; }
      case X.MENU_COMMAND: this.menuCommand(r.str()); break;
      case X.MOVE_FOCUS: return this.run({ k: 'edge', last: !!r.u32() });
      case X.DEVTOOLS: {
        const target = require('./pages.js').pages.get(r.u32());
        if (target && this.options & O.DEVTOOLS) { target.quiet = false; c.setDevToolsWebContents(target.contents); c.openDevTools({ mode: 'detach' }); }
        break;
      }
      case X.CLEAR: {
        const kinds = r.u32(), types = [];
        const add = (bit, name) => { if (kinds & bit) types.push(name); };
        add(0x1, 'fileSystems'); add(0x2, 'indexedDB'); add(0x4, 'localStorage'); add(0x10, 'cache'); add(0x40, 'cookies'); add(0x100, 'cache'); add(0x8000, 'serviceWorkers');
        const jobs = [];
        if (types.length) jobs.push(this.session.clearData({ dataTypes: [...new Set(types)] }));
        if (kinds & 0x800) jobs.push(this.session.clearAuthCache());
        if (kinds & 0x4000) { const p = Permissions.of(this.session); p.map.clear(); p.set(0, '', 0); }
        if (kinds & 0x1000) c.navigationHistory.clear();
        return Promise.all(jobs).then(() => this.answer(cookie, S_OK), fail);
      }
      case X.MEMORY: if (r.u32()) this.command('Memory.simulatePressureNotification', { level: 'moderate' }); break;
      case X.CAPTURE: { const jpeg = !!r.u32(); return this.ready.then(() => c.capturePage()).then(image => this.answer(cookie, image.isEmpty() ? E_FAIL : S_OK, w => w.bytes(image.isEmpty() ? Buffer.alloc(0) : jpeg ? image.toJPEG(90) : image.toPNG())), fail); }
      case X.ADD_SCRIPT: { const n = r.u32(); this.scripts.set(n, r.str()); this.answer(cookie, S_OK, w => w.u32(n)); break; }
      case X.COOKIES: { const url = r.str(); return this.session.cookies.get(url ? { url } : {}).then(list => this.answer(cookie, S_OK, w => this.putCookies(w, list)), fail); }
      case X.LOCALE: this.command('Emulation.setLocaleOverride', { locale: r.str() }); break;
      case X.DELETE_PROFILE: return this.session.clearStorageData().then(() => this.session.clearCache());
      case X.CLEAR_CERTIFICATES: this.trusted.clear(); this.answer(cookie, S_OK); break;
      default: throw new Error(`unknown message ${type}`);
    }
  }

  processes(id) {
    const kinds = { Browser: 0, Tab: 1, Utility: 2, 'Sandbox helper': 3, Zygote: 3, GPU: 4 }, own = this.contents.getOSProcessId();
    const frames = this.contents.mainFrame.framesInSubtree;
    this.channel.reply(id, S_OK, w => {
      const list = app.getAppMetrics();
      w.u32(list.length);
      for (const p of list) {
        w.u32(p.pid).u32(kinds[p.type] === undefined ? 2 : kinds[p.type]).u32(p.pid === own ? frames.length : 0).u32(p.memory ? p.memory.workingSetSize : 0);
        if (p.pid === own) for (const f of frames) w.str(f.name).str(this.url(f.url)).u32(f.frameTreeNodeId).u32(f.parent ? f.parent.frameTreeNodeId : 0);
      }
    });
  }

  async extension(cookie, op, name, on) {
    const ext = this.session.extensions || this.session, off = this.session.wineOff || (this.session.wineOff = new Map());
    const put = (w, e, enabled) => w.str(e.id).str(e.name).u32(enabled ? 1 : 0);
    if (op === 0) { const e = await ext.loadExtension(name); this.answer(cookie, S_OK, w => put(w.u32(1), e, true)); return; }
    if (op === 1) { const list = ext.getAllExtensions(); this.answer(cookie, S_OK, w => { w.u32(list.length + off.size); for (const e of list) put(w, e, true); for (const e of off.values()) put(w, e, false); }); return; }
    if (op === 2) { off.delete(name); if (ext.getExtension(name)) ext.removeExtension(name); this.answer(cookie, S_OK); return; }
    const e = ext.getExtension(name);
    if (!on && e) { off.set(name, { id: e.id, name: e.name, path: e.path }); ext.removeExtension(name); }
    else if (on && off.has(name)) { const { path: from } = off.get(name); off.delete(name); await ext.loadExtension(from); }
    this.answer(cookie, S_OK);
  }

  menuCommand(name) {
    const c = this.contents, p = this.menuAt || {}, { clipboard } = require('electron');
    const text = s => { clipboard.writeText(s); setTimeout(() => this.copied(), 50); };
    switch (name) {
      case 'back': if (c.navigationHistory.canGoBack()) c.navigationHistory.goBack(); break;
      case 'forward': c.navigationHistory.goForward(); break;
      case 'reload': this.kind = 0; c.reload(); break;
      case 'cut': case 'copy': case 'paste': case 'undo': case 'redo': case 'selectAll': case 'delete': c[name](); if (name === 'cut' || name === 'copy') setTimeout(() => this.copied(), 50); break;
      case 'pasteAndMatchStyle': c.pasteAndMatchStyle(); break;
      case 'copyLinkLocation': text(p.linkURL || ''); break;
      case 'copyImage': c.copyImageAt(p.x, p.y); setTimeout(() => this.copied(), 50); break;
      case 'copyImageLocation': text(p.srcURL || ''); break;
      case 'saveImageAs': case 'saveMediaAs': c.downloadURL(p.srcURL); break;
      case 'saveLinkAs': c.downloadURL(p.linkURL); break;
      case 'openLinkInNewWindow': c.mainFrame.executeJavaScript(`void window.open(${JSON.stringify(p.linkURL || '')})`, true).catch(() => {}); break;
    }
  }
}

module.exports = { Page };
