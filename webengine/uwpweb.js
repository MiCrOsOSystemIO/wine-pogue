'use strict';
/* A web view of an app (XAML's WebView and WebView2, Win32's WebView2, Windows Phone's WebBrowser): the other end of
 * dlls/uwpweb/engine.c, whose message numbers these are. */
const { BrowserWindow, ClipboardItem, ipcMain, clipboard, webFrameMain } = require('electron');
const fs = require('fs');
const path = require('path');
const { S_OK, S_FALSE, E_FAIL } = require('./wire.js');
const phone = require('./phone.js');
const sessions = require('./sessions.js');

const M = {   // from the app
  CREATE: 100, SIZE: 101, NAVIGATE: 102, NAVIGATE_STRING: 103, EVAL: 104, INVOKE: 105, ADD_SCRIPT: 106, REMOVE_SCRIPT: 107,
  POST_MESSAGE: 108, ADD_HOST: 109, REMOVE_HOST: 110, HISTORY: 111, RELOAD: 112, STOP: 113, BACKGROUND: 114, SCRIPT_ENABLED: 115,
  ZOOM: 116, FOCUS: 117, CAPTURE: 118, MOUSE: 119, TOUCH: 120, KEY: 121, IME: 122, FRAME_DONE: 123, MAP_HOST: 124, INTERCEPT: 125,
  COOKIES: 126, CLIPBOARD: 127, PAD: 128, SETTINGS: 129, CLEAR_DATA: 130, JS_OBJECT: 131, EXIT_FULLSCREEN: 132, USER_AGENT: 133,
  EDIT: 134, DEVTOOLS: 135, PRINT_PDF: 136, MUTE: 137, DRAG: 138, PINCH: 139,
};
const E = {   // to the app
  NAV_STARTING: 200, CONTENT_LOADING: 201, DOM_LOADED: 202, COMPLETED: 203, NOTIFY: 204, WEB_MESSAGE: 205, NEW_WINDOW: 206,
  TITLE: 207, HISTORY: 208, CLOSE: 209, SOURCE: 210, SCHEME: 211, FRAME: 212, CURSOR: 213, RESOURCE: 214, HOST: 215, DIALOG: 216,
  FILES: 217, DOWNLOAD: 218, DOWNLOAD_STATE: 219, MENU: 220, CARET: 221, CLIPBOARD: 222, CRASHED: 223, FULLSCREEN: 224, AUTH: 225,
  GAMEPAD: 226, COOKIE: 227, PERMISSION: 228, AUDIO: 229,
};
const CREATE_SCRIPT = 1, CREATE_VISIBLE = 2, CREATE_PHONE = 4, CREATE_TOUCH = 8, CREATE_PRIVATE = 16, CREATE_POPUPS = 32;

const byFrame = e => sessions.pages.get(e.sender.id);

/* ---- what pages' scripts ask (uwpweb-preload.js) ---- */

/* A script that waits for the app. The renderer is held in sendSync until returnValue is set; when the app itself wants
 * something of the page before it answers, that is what sendSync returns, and the script comes back with the result. */
ipcMain.on('uwpweb:sync', (event, kind, args) => {
  const page = byFrame(event);
  if (!page) { event.returnValue = { value: null }; return; }
  if (kind === 'init') { event.returnValue = { value: page.initFor(event) }; return; }
  const wait = { event, answered: false, value: null };
  page.waits.push(wait);
  page.serveNested();
  Promise.resolve(page.ask(kind, args, event)).catch(e => { page.channel.log(2, e.stack); return { error: String(e.message) }; }).then(value => {
    wait.answered = true;
    wait.value = value;
    page.serveNested();
  });
});
ipcMain.on('uwpweb:nested', (event, id, result) => {
  const page = byFrame(event);
  if (!page) { event.returnValue = { value: null }; return; }
  const wait = page.waits[page.waits.length - 1];
  if (wait) wait.event = event;
  page.commandDone(id, result);
  page.serveNested();
});
ipcMain.on('uwpweb:done', (event, id, result) => { const page = byFrame(event); if (page) page.commandDone(id, result); });
ipcMain.on('uwpweb:tell', (event, kind, args) => { const page = byFrame(event); if (page) page.told(kind, args, event); });
ipcMain.handle('uwpweb:ask', async (event, kind, args) => { const page = byFrame(event); return page ? page.ask(kind, args, event) : null; });

/* ---- values of host objects: [tag, value] in scripts, tag and data in messages ---- */

const V = { UNDEFINED: 0, NULL: 1, BOOL: 2, NUMBER: 3, STRING: 4, DATE: 5, HOST: 6, JS: 7, ARRAY: 8, INT: 9 };
function putValue(w, v) {
  const [tag, x] = v || [0];
  w.u32(tag);
  switch (tag) {
    case V.BOOL: case V.HOST: case V.JS: case V.INT: w.u32(Number(x)); break;
    case V.NUMBER: case V.DATE: w.f64(x); break;
    case V.STRING: w.str(x); break;
    case V.ARRAY: w.u32(x.length); for (const y of x) putValue(w, y); break;
  }
}
function getValue(r) {
  const tag = r.u32();
  switch (tag) {
    case V.BOOL: return [tag, !!r.u32()];
    case V.HOST: case V.JS: return [tag, r.u32()];
    case V.INT: return [V.NUMBER, r.i32()];
    case V.NUMBER: case V.DATE: return [tag, r.f64()];
    case V.STRING: return [tag, r.str()];
    case V.ARRAY: return [tag, Array.from({ length: r.u32() }, () => getValue(r))];
  }
  return [tag];
}

/* ---- a page ---- */

class Page {
  constructor(channel) {
    this.channel = channel;
    this.scripts = new Map();
    this.hosts = new Map();       // name -> on window
    this.waits = [];              // scripts waiting for the app, innermost last
    this.commands = new Map();    // id -> { done, cmd, frame }; what the app asked of the page
    this.queue = [];              // commands for a page whose script waits
    this.lastCommand = 0;
    this.maps = new Map();        // virtual host -> folder
    this.intercept = false;
    this.inflight = 0;            // pictures the app hasn't drawn yet
    this.slot = 0;
    this.navigation = 0;
    this.back = this.forward = false;
    this.emptyHost = false;       // the app wrote ms-appx-web:///...: it gets its addresses that way too
    this.modified = false;
    this.settings = { menus: false, zoom: true };
  }

  close() {
    for (const w of this.waits) if (w.event) { try { w.event.returnValue = { value: { error: 'closed' } }; } catch (e) {} }
    this.waits = [];
    if (!this.win) return;
    sessions.pages.delete(this.contentsId);
    if (!this.win.isDestroyed()) this.win.destroy();
    this.win = null;
  }

  /* the address as the app knows it */
  url(u) {
    if (!u) return '';
    if (u.startsWith('uwpweb-string:')) return 'about:blank';
    if (this.emptyHost) u = u.replace(/^(ms-appx(?:-web)?:\/\/)([^/]*)/i, (all, scheme, host) => host === sessions.app.name.toLowerCase() ? scheme : `${scheme}/${host}`);
    return u;
  }

  create(r) {
    const width = r.u32(), height = r.u32(), flags = r.u32();
    this.scale = r.f64() || 1;
    this.agent = r.str();
    Object.assign(sessions.app, { name: r.str(), package: r.str(), local: r.str(), roaming: r.str(), temp: r.str() });
    const profile = r.str();
    this.phone = !!(flags & CREATE_PHONE);
    this.touch = !!(flags & (CREATE_TOUCH | CREATE_PHONE));
    this.visible = !!(flags & CREATE_VISIBLE);
    this.zoom = 1;
    this.session = flags & CREATE_PRIVATE ? sessions.openPrivate(profile) : sessions.open(profile);
    this.javascript = !!(flags & CREATE_SCRIPT);
    this.attachWindow(new BrowserWindow(this.windowOptions(width, height)));
    /* a document from the start, as scripts may be run before any navigation */
    this.quiet = true;
    this.ready = this.contents.loadURL('about:blank').catch(() => {}).then(() => { this.quiet = false; });
  }

  windowOptions(width, height, popup) {
    return {
      show: false, frame: false, width: Math.max(1, width), height: Math.max(1, height), useContentSize: true, enableLargerThanScreen: true,
      backgroundColor: '#ffffff', skipTaskbar: true,
      webPreferences: {
        offscreen: true, sandbox: true, contextIsolation: true, nodeIntegration: false, nodeIntegrationInSubFrames: true,
        preload: path.join(__dirname, 'uwpweb-preload.js'), backgroundThrottling: false, ...(popup ? {} : { session: this.session }),
        javascript: this.javascript, spellcheck: false, disableDialogs: true, webviewTag: false, zoomFactor: this.phone ? 1 : this.scale,
        plugins: true, disableHtmlFullscreenWindowResize: true,
      },
    };
  }

  attachWindow(win) {
    this.win = win;
    const c = this.contents = win.webContents;
    this.contentsId = c.id;
    sessions.pages.set(c.id, this);
    this.session.setUserAgent(this.agent, require('./wire.js').config.language);
    c.setFrameRate(60);
    c.setUserAgent(this.agent);
    this.listen(c);
    this.debug = c.debugger;
    this.debug.attach('1.3');
    this.debug.on('message', (event, method, params, session) => { if (this.contents === c) this.debugMessage(method, params, session || undefined); });
    this.setAgent();
    this.command('Emulation.setFocusEmulationEnabled', { enabled: true });
    if (this.touch) this.command('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 10 });
    this.command('Page.setInterceptFileChooserDialog', { enabled: true });
    this.command('Page.enable');
    this.command('Input.setInterceptDrags', { enabled: true });
    this.metrics();
    this.patterns();
  }

  command(method, params, session) {
    return this.debug.sendCommand(method, params || {}, session).catch(e => { if (this.win) this.channel.log(1, `${method}: ${e.message}`); return null; });
  }

  setAgent() {
    const m = /Chrome\/(\d+)[\d.]*/.exec(this.agent), edge = /Edg\/([\d.]+)/.exec(this.agent), major = m ? m[1] : process.versions.chrome.split('.')[0];
    const full = process.versions.chrome;
    const brands = version => [{ brand: 'Chromium', version: version || major }, { brand: 'Not_A Brand', version: version ? '24.0.0.0' : '24' },
      ...(edge ? [{ brand: 'Microsoft Edge', version: version || major }, { brand: 'Microsoft Edge WebView2', version: version || major }] : [])];
    this.command('Emulation.setUserAgentOverride', {
      userAgent: this.agent, acceptLanguage: require('./wire.js').config.language, platform: this.phone ? 'Windows Phone' : 'Win32',
      ...(m && !this.phone ? { userAgentMetadata: { brands: brands(), fullVersionList: brands(full), platform: 'Windows', platformVersion: '15.0.0', architecture: 'x86', bitness: '64', model: '', mobile: false, wow64: false } } : {}),
    });
  }

  /* phones lay pages out by their viewport tag and pinch them larger */
  metrics() {
    if (!this.phone) return;
    /* (pictures come in the view's own size whatever the device's scale is, so phone.js makes the pages larger) */
    const [width, height] = this.win.getContentSize();
    this.command('Emulation.setDeviceMetricsOverride', {
      width: 0, height: 0, deviceScaleFactor: 1, mobile: true,
      screenWidth: Math.round(width / this.scale), screenHeight: Math.round(height / this.scale),
    });
  }

  applyZoom() { if (!this.phone) this.contents.setZoomFactor(Math.min(5, Math.max(0.25, this.scale * this.zoom))); }

  /* ---- Chromium's events ---- */

  listen(c) {
    const info = (w, url, frame) => w.str(this.url(url)).u32(frame ? 1 : 0).u32(this.navigation);
    c.on('paint', (event, dirty, image) => this.painted(dirty, image));
    c.on('did-start-navigation', d => {
      if (this.quiet || d.isSameDocument) return;
      if (d.isMainFrame) { this.navigation++; this.going = false; this.loading = true; this.failed = false; this.asked = null; }
      /* about:, data: and blob: pages make no request that could be held: the app is told, but can't refuse */
      if (/^(about|data|blob|javascript):/i.test(d.url)) this.channel.post(E.NAV_STARTING, w => info(w, d.url, !d.isMainFrame).u32(0).u32(0));
    });
    c.on('did-navigate', (event, url, status) => {
      this.documentGone(true);
      if (this.quiet) return;
      this.applyZoom();
      this.status = status > 0 ? status : 200;
      this.channel.post(E.SOURCE, w => info(w, url, false));
      this.channel.post(E.CONTENT_LOADING, w => info(w, url, false));
      this.history();
    });
    c.on('did-navigate-in-page', (event, url, main) => {
      if (this.quiet || !main) return;
      this.channel.post(E.SOURCE, w => info(w, url, false));
      this.history();
    });
    c.on('did-frame-navigate', (event, url, status, text, main, process, routing) => {
      if (!main) this.documentGone(false, webFrameMain.fromId(process, routing));
      if (!main && !this.quiet) this.channel.post(E.CONTENT_LOADING, w => info(w, url, true));
    });
    c.on('dom-ready', () => { if (!this.quiet && !this.failed) this.channel.post(E.DOM_LOADED, w => info(w, c.getURL(), false)); });
    c.on('did-finish-load', () => {
      if (this.quiet || this.failed || !this.loading) return;
      this.loading = false;
      const status = this.status || 200;
      this.channel.post(E.COMPLETED, w => info(w, c.getURL(), false).u32(status < 400 ? 1 : 0).u32(status));
      this.history();
    });
    c.on('did-fail-load', (event, code, text, url, main) => {
      if (this.quiet) return;
      this.channel.log(1, `failed: ${text} ${code} ${url}`);
      if (main) {
        if (code === -3 && this.stopped === url) { this.stopped = null; return; }   // refused by the app, or replaced
        if (code === -3 && this.contents.isLoadingMainFrame()) return;
        this.failed = true;
        this.loading = false;
      }
      this.channel.post(E.COMPLETED, w => info(w, url, !main).u32(0).u32(netError(code)));
    });
    c.on('page-title-updated', (event, title) => { if (!this.quiet) this.channel.post(E.TITLE, w => w.str(title.startsWith('uwpweb-string:') ? '' : title)); });
    c.setWindowOpenHandler(d => {
      if (this.windowOpened && scheme(d.url)) return this.windowOpened(d);
      const size = name => { const m = new RegExp(`(?:^|,)\\s*${name}\\s*=\\s*(\\d+)`, 'i').exec(d.features || ''); return m ? Number(m[1]) : 0; };
      if (scheme(d.url)) this.channel.post(E.NEW_WINDOW, w => w.str(this.url(d.url)).str(this.url(d.referrer && d.referrer.url)).u32(1).str(d.frameName).u32(size('width')).u32(size('height')));
      else this.external(d.url, false);
      return { action: 'deny' };
    });
    /* mailto:, ms-windows-store: ...: the app's or the system's, never Chromium's */
    const other = d => {
      if (scheme(d.url)) return;
      d.preventDefault();
      this.external(d.url, !d.isMainFrame);
    };
    c.on('will-frame-navigate', other);
    c.on('will-redirect', other);
    c.on('will-prevent-unload', event => this.unloading(event));
    this.win.on('close', event => { event.preventDefault(); this.channel.post(E.CLOSE); });
    c.on('cursor-changed', (event, type, image, scale, size, hotspot) => this.cursor(type, image, hotspot));
    c.on('context-menu', (event, p) => {
      const f = p.editFlags, flags = (p.isEditable ? 1 : 0) | (f.canCut ? 2 : 0) | (f.canCopy ? 4 : 0) | (f.canPaste ? 8 : 0) | (f.canSelectAll ? 16 : 0) |
        (p.inputFieldType === 'password' ? 32 : 0) | (p.menuSourceType === 'touch' ? 64 : 0);
      this.menuFrame = p.frame;
      if (this.menu && this.menu(p, flags)) return;
      this.channel.post(E.MENU, w => w.u32(p.x).u32(p.y).u32(flags).str(p.selectionText).str(p.linkURL).str(p.srcURL).str(p.mediaType));
    });
    c.on('render-process-gone', (event, d) => {
      this.channel.log(2, `the page's process ended: ${d.reason}`);
      for (const { done } of this.commands.values()) done({ failed: true });
      this.commands.clear();
      if (this.crash) this.crash();
      this.waits = [];
      this.queue = [];
      if (this.crashed) this.crashed(d);
      this.channel.post(E.CRASHED, w => w.str(d.reason).u32(d.exitCode));
    });
    c.on('enter-html-full-screen', () => this.channel.post(E.FULLSCREEN, w => w.u32(1)));
    c.on('leave-html-full-screen', () => this.channel.post(E.FULLSCREEN, w => w.u32(0)));
    c.on('login', (event, d, auth, callback) => { event.preventDefault(); this.login(d, auth, callback); });
    /* control and the wheel */
    c.on('zoom-changed', (event, direction) => {
      if (!this.settings.zoom || this.phone) return;
      const steps = [0.25, 0.33, 0.5, 0.67, 0.75, 0.8, 0.9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5];
      const next = direction === 'in' ? steps.find(x => x > this.zoom + 0.001) : steps.reverse().find(x => x < this.zoom - 0.001);
      if (!next) return;
      this.zoom = next;
      this.applyZoom();
      if (this.zoomed) this.zoomed();
    });
    c.on('audio-state-changed', e => this.channel.post(E.AUDIO, w => w.u32(e.audible ? 1 : 0)));
    c.on('console-message', e => this.channel.log(e.level === 'error' || e.level === 'warning' ? 1 : 0, `${e.level} ${e.message.slice(0, 2000)} (${e.sourceId}:${e.lineNumber})`));
    c.on('preload-error', (event, file, error) => this.channel.log(2, `${file}: ${error.stack}`));
  }

  /* an address that isn't the web's: the app's or the system's */
  external(url, frame) { this.channel.post(E.SCHEME, w => w.str(url).u32(frame ? 1 : 0)); }

  async login(d, auth, callback) {
    const { status, r } = await this.channel.call(E.AUTH, w => w.str(auth.isProxy ? '' : d.url).str(auth.host).str(auth.realm).u32(auth.isProxy ? 1 : 0));
    if (status === S_OK) callback(r.str(), r.str()); else callback();
  }

  history() {
    const h = this.contents.navigationHistory;
    /* the empty page every view starts with is not one to go back to */
    const back = h.canGoBack() && !(h.getActiveIndex() === 1 && this.firstBlank !== false && h.getEntryAtIndex(0).url === 'about:blank'), forward = h.canGoForward();
    if (back === this.back && forward === this.forward) return;
    this.back = back;
    this.forward = forward;
    this.channel.post(E.HISTORY, w => w.u32(back ? 1 : 0).u32(forward ? 1 : 0));
  }

  /* every request of the page (webRequest): a new document's is held until the app has said whether it may go there */
  request(d, callback) {
    const frame = d.resourceType === 'subFrame';
    /* a phone's apps signed in there: Microsoft's account servers are never contacted */
    if (this.phone && /^https?:\/\/([^/?#]*@)?login\.live\.com\.?([:/?#]|$)/i.test(d.url)) { callback({ cancel: true }); return; }
    if (this.quiet || (d.resourceType !== 'mainFrame' && !frame)) { callback({}); return; }
    const navigation = this.navigation;
    this.channel.call(E.NAV_STARTING, w => w.str(this.url(d.url)).u32(frame ? 1 : 0).u32(this.navigation).u32(this.gesture ? 1 : 0).u32(this.asked === d.id ? 1 : 0)).then(({ status }) => {
      if (!frame) this.asked = d.id;     // asked again: redirected
      if (status !== S_FALSE) { callback({}); return; }
      if (!frame) this.refused(d, navigation);
      callback({ cancel: true });
    });
  }

  /* stop() ends whatever is loading: when the app went on to another page before it refused this one, that is the other page */
  refused(d, navigation) {
    if (this.navigation !== navigation || this.going) return;
    this.stopped = d.url;
    this.loading = false;
    this.contents.stop();
  }

  /* ---- pictures: written to the shared memory, two at a time, the app says when it has drawn one ---- */

  painted(dirty, image) {
    this.image = image;
    if (!this.dirty) this.dirty = { ...dirty };
    else {
      const x = Math.min(this.dirty.x, dirty.x), y = Math.min(this.dirty.y, dirty.y);
      this.dirty = { x, y, width: Math.max(this.dirty.x + this.dirty.width, dirty.x + dirty.width) - x, height: Math.max(this.dirty.y + this.dirty.height, dirty.y + dirty.height) - y };
    }
    this.pump();
  }

  pump() {
    if (!this.image || this.inflight >= 2 || this.channel.shared === -1) return;
    const { width, height } = this.image.getSize(), stride = width * 4;
    const image = this.image;
    let { x, y, width: dw, height: dh } = this.dirty;
    this.image = this.dirty = null;
    if (!width || !height) return;
    /* a picture of another size is drawn whole */
    if (width !== this.lastWidth || height !== this.lastHeight) { x = y = 0; dw = width; dh = height; this.lastWidth = width; this.lastHeight = height; }
    x = Math.max(0, x); y = Math.max(0, y);
    dw = Math.min(dw, width - x); dh = Math.min(dh, height - y);
    if (dw <= 0 || dh <= 0) return;
    /* only the rows that changed are copied out of Chromium's picture */
    const bitmap = (dh < height ? image.crop({ x: 0, y, width, height: dh }) : image).toBitmap();
    if (bitmap.length !== stride * dh) return;
    const offset = this.slot * stride * height;
    if (offset + stride * height > (this.sharedSize || 0)) { this.sharedSize = 2 * stride * height; fs.ftruncateSync(this.channel.shared, this.sharedSize); }
    for (let at = 0; at < bitmap.length;) at += fs.writeSync(this.channel.shared, bitmap, at, bitmap.length - at, offset + y * stride + at);
    this.slot ^= 1;
    this.inflight++;
    this.channel.post(E.FRAME, w => w.u32(offset).u32(width).u32(height).u32(x).u32(y).u32(dw).u32(dh));
  }

  cursor(type, image, hotspot) {
    if (type === this.lastCursor && type !== 'custom') return;
    this.lastCursor = type;
    if (type !== 'custom' || !image || image.isEmpty()) { this.channel.post(E.CURSOR, w => w.str(type).u32(0).u32(0).u32(0).u32(0).bytes(Buffer.alloc(0))); return; }
    const { width, height } = image.getSize();
    this.channel.post(E.CURSOR, w => w.str(type).u32(width).u32(height).u32(hotspot.x).u32(hotspot.y).bytes(image.toBitmap()));
  }

  /* ---- scripts ---- */

  initFor(event) {
    const main = event.senderFrame && !event.senderFrame.parent;
    return { scripts: [...(this.phone ? [phone.script(this.scale)] : []), ...this.scripts.values()], hosts: [...this.hosts], phone: this.phone, top: main, touch: this.touch, scale: this.scale };
  }

  /* something for the page's own script world: a promise of { value } or { failed, text } */
  run(cmd, frame) {
    const id = ++this.lastCommand;
    return new Promise(done => {
      this.commands.set(id, { done, cmd, frame });
      if (this.waits.length) { this.queue.push({ id, cmd, frame }); this.serveNested(); return; }
      const target = frame || this.contents.mainFrame;
      try { target.send('uwpweb:command', id, cmd); } catch (e) { this.commandDone(id, { failed: true, text: e.message }); }
    });
  }

  commandDone(id, result) { const c = this.commands.get(id); if (c) { this.commands.delete(id); c.done(result || { failed: true }); } }

  /* another document is there: what the one before was asked and went with it unanswered gets the answer of a script without
   * a result, as in WebView2. (What the new one got already has a moment to answer.) */
  documentGone(main, frame) {
    const last = this.lastCommand;
    setTimeout(() => {
      if (this.waits.length) return;
      for (const [id, { cmd, frame: of }] of [...this.commands]) {
        if (id > last || (main ? of && !of.isDestroyed() && of !== this.contents.mainFrame : of !== frame)) continue;
        this.commandDone(id, cmd.k === 'eval' || cmd.k === 'invoke' || cmd.k === 'message' ? { value: cmd.json ? 'null' : '' } : null);
      }
    }, 500);
  }

  serveNested() {
    while (this.waits.length) {
      const wait = this.waits[this.waits.length - 1];
      if (!wait.event) return;      // its script is busy with a command
      /* (one for another frame waits until no script does) */
      const own = this.queue.findIndex(q => (q.frame || this.contents.mainFrame) === wait.event.senderFrame);
      if (own >= 0) { const [{ id, cmd }] = this.queue.splice(own, 1), event = wait.event; wait.event = null; event.returnValue = { nested: { id, cmd } }; return; }
      if (!wait.answered) return;
      this.waits.pop();
      wait.event.returnValue = { value: wait.value };
    }
    for (const { id, cmd, frame } of this.queue.splice(0)) { try { (frame || this.contents.mainFrame).send('uwpweb:command', id, cmd); } catch (e) { this.commandDone(id, { failed: true, text: e.message }); } }
  }

  /* what a script tells the app */
  told(kind, args, event) {
    const url = event.senderFrame ? event.senderFrame.url : this.contents.getURL();
    switch (kind) {
      case 'notify': this.channel.post(E.NOTIFY, w => w.str(this.url(url)).str(args[0])); break;
      case 'message': this.channel.post(E.WEB_MESSAGE, w => w.str(this.url(url)).str(args[0]).u32(args[1] === null ? 0 : 1).str(args[1])); break;
      case 'close': this.channel.post(E.CLOSE); break;
      case 'pinched': this.pinched = args[0]; this.channel.log(0, `shown ${args[0]} times as large`); break;
      case 'loaded': if (!this.quiet && event.senderFrame && event.senderFrame.parent) {
        this.channel.post(E.DOM_LOADED, w => w.str(this.url(url)).u32(1).u32(this.navigation));
        this.channel.post(E.COMPLETED, w => w.str(this.url(url)).u32(1).u32(this.navigation).u32(1).u32(200));
      } break;
      case 'caret': this.channel.post(E.CARET, w => { for (const v of args.slice(0, 4)) w.u32(Math.round(v * this.scale * this.zoom)); w.str(args[4]); }); break;
      case 'gesture': this.gesture = true; clearTimeout(this.gestureTimer); this.gestureTimer = setTimeout(() => { this.gesture = false; }, 1000); break;
      case 'copied': setTimeout(() => this.copied(), 20); break;
      case 'gamepad': this.channel.post(E.GAMEPAD); break;
      case 'release': this.channel.post(E.HOST, w => w.u32(OP.release).u32(args[0]).str('').u32(0)); break;
    }
  }

  unloading(event) { event.preventDefault(); }      // "leave this page?" is never asked

  /* what a script asks the app, and waits for (or gets as a promise) */
  async ask(kind, args) {
    if (kind === 'host') {
      const [op, object, name, values] = args;
      const { status, r } = await this.channel.call(E.HOST, w => { w.u32(OP[op]).u32(object).str(name).u32(values.length); for (const v of values) putValue(w, v); });
      if (status === S_FALSE) return { method: true };
      if (status !== S_OK) return { error: r.str() || `0x${(status >>> 0).toString(16)}`, status };
      return { value: getValue(r) };
    }
    if (kind === 'dialog') {
      const { status, r } = await this.channel.call(E.DIALOG, w => w.u32(args[0]).str(this.url(this.contents.getURL())).str(args[1]).str(args[2]));
      return { ok: status === S_OK, text: r.str() };
    }
    if (kind === 'clipboard') { await this.channel.call(E.CLIPBOARD, w => w.u32(0)); await this.clipboardSet; return null; }
    return null;
  }

  /* what a page copied is the app's clipboard's too */
  async copied() {
    const text = await clipboard.readText();
    let html = '';
    for (const item of await clipboard.read()) if (item.types.includes('text/html')) html = await (await item.getType('text/html')).text();
    if (text === this.lastText && html === this.lastHtml) return;
    this.lastText = text;
    this.lastHtml = html;
    this.channel.post(E.CLIPBOARD, w => w.u32(1).str(text).str(html));
  }

  async setClipboard(text, html) {
    this.lastText = text;
    this.lastHtml = html;
    if (!text && !html) return;
    const parts = {};
    if (text) parts['text/plain'] = new Blob([text], { type: 'text/plain' });
    if (html) parts['text/html'] = new Blob([html], { type: 'text/html' });
    await clipboard.write([new ClipboardItem(parts)]);
  }

  /* ---- requests the app answers ---- */

  /* the app's answer to a request, or null when it has none */
  async resource(url, method, headers, body, how) {
    const list = headers ? [...(headers.entries ? headers.entries() : Object.entries(headers))].map(([k, v]) => `${k}: ${v}`).join('\r\n') : '';
    const { status, r } = await this.channel.call(E.RESOURCE, w => w.str(this.url(url)).str(method).str(list).str(how).bytes(body || Buffer.alloc(0)));
    if (status !== S_OK) return null;
    const answer = { status: r.u32() || 200, reason: r.str(), headers: {}, body: null };
    for (const line of r.str().split(/\r?\n/)) { const m = /^([^:]+):\s*(.*)$/.exec(line); if (m) answer.headers[m[1].toLowerCase()] = m[2]; }
    answer.body = Buffer.from(r.bytes());
    return answer;
  }

  /* which addresses are stopped at (Chromium's Fetch domain) for the app to answer */
  patterns() {
    const list = [];
    if (this.intercept) list.push({ urlPattern: 'http*://*' });
    else {
      for (const host of this.maps.keys()) list.push({ urlPattern: `http*://${host}/*` });
      for (const host of LOCAL_HOSTS) list.push({ urlPattern: `http*://${host}/*` });
      if (this.extraPatterns) list.push(...this.extraPatterns());
    }
    if (this.phone) list.push({ urlPattern: '*', resourceType: 'Stylesheet', requestStage: 'Response' });
    this.patternList = list;
    this.command('Fetch.enable', { patterns: list });
    this.command('Target.setAutoAttach', { autoAttach: true, waitForDebuggerOnStart: false, flatten: true });
  }

  debugMessage(method, p, session) {
    switch (method) {
      case 'Fetch.requestPaused': this.paused(p, session).catch(e => { this.channel.log(2, e.stack); this.command('Fetch.continueRequest', { requestId: p.requestId }, session); }); break;
      case 'Target.attachedToTarget': if (/worker|iframe/.test(p.targetInfo.type)) this.command('Fetch.enable', { patterns: this.patternList }, p.sessionId); break;
      case 'Input.dragIntercepted': this.drag = p.data; this.dragOver = false; break;
      case 'Page.fileChooserOpened': this.chooseFiles(p); break;
    }
  }

  /* a phone's style sheets, in today's words (phone.js) */
  async styles(p, session) {
    const type = (p.responseHeaders || []).find(h => h.name.toLowerCase() === 'content-type');
    const got = p.responseErrorReason || p.responseStatusCode !== 200 ? null : await this.command('Fetch.getResponseBody', { requestId: p.requestId }, session);
    const charset = type && /charset=["']?([\w-]+)/i.exec(type.value), bytes = got && Buffer.from(got.body, got.base64Encoded ? 'base64' : 'utf8');
    if (!got || !bytes.includes('-ms-')) { await this.command('Fetch.continueRequest', { requestId: p.requestId }, session); return; }
    let text;
    try { text = new TextDecoder(charset ? charset[1] : 'utf-8').decode(bytes); } catch (e) { text = bytes.toString('utf8'); }
    const headers = p.responseHeaders.filter(h => !/^content-(type|length|encoding)$/i.test(h.name));
    headers.push({ name: 'content-type', value: 'text/css; charset=utf-8' });
    await this.command('Fetch.fulfillRequest', { requestId: p.requestId, responseCode: 200, responseHeaders: headers, body: Buffer.from(phone.translate(text)).toString('base64') }, session);
  }

  async paused(p, session) {
    if (p.responseStatusCode || p.responseErrorReason) { await this.styles(p, session); return; }
    const url = p.request.url, host = (/^https?:\/\/(?:[^/?#]*@)?([^/:?#]*)/i.exec(url) || [])[1];
    const fulfil = (status, headers, body, phrase) => this.command('Fetch.fulfillRequest', {
      requestId: p.requestId, responseCode: status, body: body && body.length ? body.toString('base64') : undefined,
      responsePhrase: phrase || undefined, responseHeaders: Object.entries(headers).map(([name, value]) => ({ name, value: String(value) })),
    }, session);
    if (host && this.maps.has(host.toLowerCase())) {
      const { folder, access } = this.maps.get(host.toLowerCase());
      let rel = new URL(url).pathname;
      if (rel.endsWith('/')) rel += 'index.html';
      const file = sessions.findFile(folder, rel);
      if (!file || !fs.statSync(file).isFile()) { await fulfil(404, {}, null); return; }
      const h = Object.entries(p.request.headers).find(([k]) => k.toLowerCase() === 'range');
      const a = sessions.fileAnswer(file, h && h[1]);
      if (!access) delete a.headers['access-control-allow-origin'];
      if (h && a.end - a.start > 4194304) {      // a large video in pieces
        a.end = a.start + 4194303;
        a.headers['content-range'] = `bytes ${a.start}-${a.end}/${a.headers['content-range'].split('/')[1]}`;
        a.headers['content-length'] = String(a.end - a.start + 1);
      }
      const buf = Buffer.alloc(Math.max(0, a.end - a.start + 1)), fd = fs.openSync(file, 'r');
      try { fs.readSync(fd, buf, 0, buf.length, a.start); } finally { fs.closeSync(fd); }
      await fulfil(a.status, a.headers, buf);
      return;
    }
    const local = host && LOCAL_HOSTS.some(n => n.startsWith('*.') ? host.endsWith(n.slice(1)) : host === n);
    if (this.intercept || local || (this.wants && this.wants(url, p.resourceType))) {
      let body = null;
      if (p.request.hasPostData) body = p.request.postDataEntries ? Buffer.concat(p.request.postDataEntries.map(e => Buffer.from(e.bytes || '', 'base64'))) : Buffer.from(p.request.postData || '');
      const answer = await this.resource(url, p.request.method, p.request.headers, body, local ? 'local' : p.resourceType);
      if (answer && answer.modify) {
        const m = answer.modify;
        await this.command('Fetch.continueRequest', { requestId: p.requestId, url: m.url && m.url !== url ? m.url : undefined, method: m.method, headers: m.headers, postData: m.body.length ? m.body.toString('base64') : undefined }, session);
        return;
      }
      if (answer) {
        if (local && !answer.headers['access-control-allow-origin']) {
          const origin = p.request.headers.Origin || p.request.headers.origin;
          if (origin) { answer.headers['access-control-allow-origin'] = origin; answer.headers['access-control-allow-credentials'] = 'true'; answer.headers['access-control-allow-headers'] = p.request.headers['Access-Control-Request-Headers'] || '*'; }
        }
        delete answer.headers['content-encoding'];
        delete answer.headers['transfer-encoding'];
        await fulfil(answer.status, answer.headers, answer.body, answer.reason);
        return;
      }
    }
    await this.command('Fetch.continueRequest', { requestId: p.requestId }, session);
  }

  async chooseFiles(p) {
    const { status, r } = await this.channel.call(E.FILES, w => w.u32(p.mode === 'selectMultiple' ? 1 : 0).str(''));
    const files = status === S_OK ? Array.from({ length: r.u32() }, () => r.str()) : [];
    if (files.length && p.backendNodeId) await this.command('DOM.setFileInputFiles', { files, backendNodeId: p.backendNodeId });
  }

  download(event, item) {
    item.pause();
    const id = ++this.lastDownload || (this.lastDownload = 1);
    /* where to is known only when the app has said so: it is written to a temporary place meanwhile */
    const temp = path.join(require('electron').app.getPath('temp'), `pogueweb-${process.pid}-${this.channel.id}-${id}`);
    item.setSavePath(temp);
    /* a small one may be here before the app has answered */
    const ended = new Promise(done => item.once('done', (e, how) => done(how)));
    this.channel.call(E.DOWNLOAD, w => w.u32(id).str(item.getURL()).str(item.getFilename()).str(item.getMimeType()).f64(item.getTotalBytes()).str(item.getContentDisposition())).then(async ({ status, r }) => {
      if (status !== S_OK) {
        item.cancel();
        await ended;
        fs.rmSync(temp, { force: true });
        return;
      }
      const target = r.str();
      const state = (done, name) => this.channel.post(E.DOWNLOAD_STATE, w => w.u32(id).f64(item.getReceivedBytes()).f64(item.getTotalBytes()).u32(done).str(name));
      item.on('updated', () => state(0, target));
      if (item.getState() === 'progressing') item.resume();
      let how = await ended;
      /* asked now: the item may be gone by the time a large file is copied */
      const got = item.getReceivedBytes(), total = item.getTotalBytes();
      if (how === 'completed') { try { await sessions.copyFile(temp, target); } catch (err) { this.channel.log(2, err.message); how = 'interrupted'; } }
      fs.rmSync(temp, { force: true });
      this.channel.post(E.DOWNLOAD_STATE, w => w.u32(id).f64(got).f64(total).u32(how === 'completed' ? 1 : 2).str(target));
    });
  }

  permission(name, details, callback) {
    if (['fullscreen', 'pointerLock', 'clipboard-sanitized-write'].includes(name)) { callback(true); return; }
    this.channel.call(E.PERMISSION, w => w.str(name).str(this.url(details.requestingUrl))).then(({ status }) => callback(status === S_OK));
  }

  /* ---- the app's messages ---- */

  message(type, r, id) {
    if (type === M.CREATE) { this.create(r); return; }
    if (!this.win) throw new Error(`message ${type} before the page is made`);
    const c = this.contents;
    switch (type) {
      case M.SIZE: {
        const width = Math.max(1, r.u32()), height = Math.max(1, r.u32()), visible = !!r.u32(), scale = r.f64() || 1;
        const [w, h] = this.win.getContentSize();
        const scaled = scale !== this.scale;
        if (scaled) { this.scale = scale; this.applyZoom(); }
        if (w !== width || h !== height) this.win.setContentSize(width, height);
        if (scaled || w !== width || h !== height) this.metrics();
        if (visible !== this.visible) { this.visible = visible; if (visible) { c.startPainting(); c.invalidate(); } else c.stopPainting(); }
        break;
      }
      case M.NAVIGATE: {
        const url = r.str(), method = r.str(), headers = r.str(), body = Buffer.from(r.bytes());
        return this.ready.then(() => this.navigate(url, method, headers, body));
      }
      case M.NAVIGATE_STRING: { const html = r.str(); return this.ready.then(() => this.navigate(sessions.addString(html), '', '', Buffer.alloc(0))); }
      case M.EVAL: {
        const code = r.str(), json = !!r.u32();
        return this.ready.then(() => this.run({ k: 'eval', code, json })).then(v => this.channel.reply(id, v.failed ? E_FAIL : S_OK, w => w.str(v.failed ? v.text : v.value)));
      }
      case M.INVOKE: {
        const name = r.str(), args = Array.from({ length: r.u32() }, () => r.str());
        return this.ready.then(() => this.run({ k: 'invoke', name, args })).then(v => this.channel.reply(id, v.failed ? E_FAIL : S_OK, w => w.str(v.failed ? v.text : v.value)));
      }
      case M.ADD_SCRIPT: { const n = r.u32(); this.scripts.set(n, r.str()); break; }
      case M.REMOVE_SCRIPT: this.scripts.delete(r.u32()); break;
      case M.POST_MESSAGE: { const text = r.str(), string = !!r.u32(); return this.ready.then(() => this.run({ k: 'message', text, string })); }
      case M.ADD_HOST: { const name = r.str(), onWindow = !!r.u32(); this.hosts.set(name, onWindow); return this.run({ k: 'host', name, onWindow }); }
      case M.REMOVE_HOST: { const name = r.str(); this.hosts.delete(name); return this.run({ k: 'unhost', name }); }
      case M.HISTORY: { const n = r.i32(); if (n < 0 ? this.back : this.forward) c.navigationHistory.goToOffset(n); break; }
      case M.RELOAD: c.reload(); break;
      case M.STOP: c.stop(); break;
      case M.BACKGROUND: { const [red, green, blue, alpha] = [r.u32(), r.u32(), r.u32(), r.u32()]; this.win.setBackgroundColor(`#${[alpha, red, green, blue].map(v => v.toString(16).padStart(2, '0')).join('')}`); c.invalidate(); break; }
      case M.SCRIPT_ENABLED: this.command('Emulation.setScriptExecutionDisabled', { value: !r.u32() }); break;
      case M.ZOOM: this.zoom = r.f64(); this.applyZoom(); break;
      case M.FOCUS: { const on = !!r.u32(); this.command('Emulation.setFocusEmulationEnabled', { enabled: on }); if (on) this.win.focusOnWebView(); else this.win.blurWebView(); break; }
      case M.CAPTURE: { const jpeg = !!r.u32(); return c.capturePage().then(image => this.channel.reply(id, image.isEmpty() ? E_FAIL : S_OK, w => w.bytes(image.isEmpty() ? Buffer.alloc(0) : jpeg ? image.toJPEG(90) : image.toPNG()))); }
      case M.MOUSE: this.mouse(r); break;
      case M.TOUCH: this.touches(r); break;
      case M.PINCH: this.pinch(r.i32(), r.i32(), r.f64()); break;
      case M.KEY: this.after(() => this.key(r)); break;
      case M.IME: {
        const kind = r.u32(), text = r.str(), start = r.u32(), end = r.u32();
        if (kind === 0) this.command('Input.imeSetComposition', { text, selectionStart: start, selectionEnd: end });
        else if (kind === 1) this.command('Input.insertText', { text });
        else this.command('Input.imeSetComposition', { text: '', selectionStart: 0, selectionEnd: 0 });
        break;
      }
      case M.FRAME_DONE: this.inflight = Math.max(0, this.inflight - 1); this.pump(); break;
      case M.MAP_HOST: {
        const host = r.str().toLowerCase(), folder = r.str(), access = r.u32();
        if (folder) this.maps.set(host, { folder, access }); else this.maps.delete(host);
        this.patterns();
        break;
      }
      case M.INTERCEPT: this.intercept = !!r.u32(); this.patterns(); break;
      case M.COOKIES: return this.cookies(r, id);
      case M.CLIPBOARD: return (this.clipboardSet = this.setClipboard(r.str(), r.str()));
      case M.PAD: return this.run({ k: 'pad', action: r.str() }).then(v => this.channel.reply(id, v.value ? S_OK : S_FALSE));
      case M.SETTINGS: { const f = r.u32(); this.settings = { menus: !!(f & 1), zoom: !!(f & 2) }; break; }
      case M.CLEAR_DATA: {
        const kinds = r.u32(), jobs = [];
        const storages = [[1, 'cookies'], [2, 'localstorage'], [4, 'indexdb'], [8, 'serviceworkers'], [16, 'cachestorage'], [32, 'filesystem'], [64, 'websql'], [128, 'shadercache']].filter(([bit]) => kinds & bit).map(([, name]) => name);
        if (storages.length) jobs.push(this.session.clearStorageData({ storages }));
        if (kinds & 256) jobs.push(this.session.clearCache());
        if (kinds & 512) jobs.push(this.session.clearAuthCache());
        return Promise.all(jobs).then(() => this.channel.reply(id, S_OK));
      }
      case M.JS_OBJECT: {
        const op = ['', 'get', 'set', 'call', 'release'][r.u32()], object = r.u32(), name = r.str(), values = Array.from({ length: r.u32() }, () => getValue(r));
        return this.run({ k: 'object', op, object, name, values }).then(v => this.channel.reply(id, v.failed ? E_FAIL : S_OK, w => v.failed ? w.str(v.text) : putValue(w, v.value)));
      }
      case M.EXIT_FULLSCREEN: this.run({ k: 'eval', code: 'document.fullscreenElement&&document.exitFullscreen()', json: false }); break;
      case M.USER_AGENT: this.agent = r.str(); c.setUserAgent(this.agent); this.setAgent(); break;
      case M.EDIT: { const what = r.str(); this.after(() => { if (['cut', 'copy', 'paste', 'selectAll', 'undo', 'redo', 'delete'].includes(what)) { c[what](); if (what === 'cut' || what === 'copy') setTimeout(() => this.copied(), 50); } }); break; }
      case M.DEVTOOLS: {   // CallDevToolsProtocolMethod
        const method = r.str(), params = r.str();
        return Promise.race([this.debug.sendCommand(method, params ? JSON.parse(params) : {}), new Promise((done, fail) => { this.crash = () => fail(new Error('the page crashed')); })]).then(v => this.channel.reply(id, S_OK, w => w.str(JSON.stringify(v))), e => this.channel.reply(id, E_FAIL, w => w.str(JSON.stringify({ message: e.message }))));
      }
      case M.PRINT_PDF: return c.printToPDF({ printBackground: true }).then(data => this.channel.reply(id, S_OK, w => w.bytes(data)));
      case M.DRAG: {   // something from outside: dragged over the page, dropped on it
        const type = ['dragEnter', 'dragOver', 'dragCancel', 'drop'][r.u32()], x = r.i32(), y = r.i32(), flags = r.u32(), mask = r.u32();
        const items = Array.from({ length: r.u32() }, () => ({ mimeType: r.str(), data: r.str() })), files = Array.from({ length: r.u32() }, () => r.str());
        if (type === 'dragEnter') this.outside = { items, files, dragOperationsMask: mask };
        if (this.outside) this.command('Input.dispatchDragEvent', { type, x: x, y: y, data: this.outside, modifiers: devModifiers(flags) });
        if (type === 'drop' || type === 'dragCancel') this.outside = null;
        break;
      }
      case M.MUTE: c.setAudioMuted(!!r.u32()); break;
      default: throw new Error(`unknown message ${type}`);
    }
  }

  /* keys stay in order behind a clipboard being set, so that Ctrl+V pastes the new one */
  after(f) {
    if (!this.clipboardSet) { f(); return; }
    const mine = this.clipboardSet = this.clipboardSet.catch(() => {}).then(() => { f(); if (this.clipboardSet === mine) this.clipboardSet = null; });
  }

  navigate(url, method, headers, body) {
    const m = /^(ms-appx(?:-web)?|ms-appdata):\/\/\//i.exec(url);
    if (m) { if (!/appdata/i.test(m[1])) this.emptyHost = true; url = `${m[1]}://${sessions.app.name || 'app'}/${url.slice(m[0].length)}`; }
    else if (/^ms-appx/i.test(url)) this.emptyHost = false;
    const other = !scheme(url);
    if (other) { this.external(url, false); return; }
    if (/^javascript:/i.test(url)) return this.run({ k: 'eval', code: decodeURIComponent(url.slice(11)), json: false });
    const options = {};
    if (headers) options.extraHeaders = headers.replace(/\r?\n/g, '\n');
    const referrer = /^referer:\s*(.*)$/im.exec(headers);
    if (referrer) options.httpReferrer = referrer[1].trim();
    if (body.length || /^post$/i.test(method)) {
      options.postData = [{ type: 'rawData', bytes: body }];
      if (!/^content-type:/im.test(headers)) options.extraHeaders = `${options.extraHeaders ? options.extraHeaders + '\n' : ''}Content-Type: application/x-www-form-urlencoded`;
    }
    this.going = true;      // until it starts, which may wait for the old page's "leave?"
    return this.contents.loadURL(url, options).catch(() => {});    // told by did-fail-load
  }

  /* ---- input ---- */

  mouse(r) {
    const kind = r.u32(), button = ['left', 'middle', 'right', 'back', 'forward'][r.u32()] || 'left', x = r.i32(), y = r.i32(), flags = r.u32(), clickCount = r.u32();
    const dx = r.i32(), dy = r.i32(), pen = r.u32(), force = r.f64(), tiltX = r.i32(), tiltY = r.i32();
    const c = this.contents;
    if (pen) {
      const buttons = flags >> 8;
      this.command('Input.dispatchMouseEvent', {
        type: ['mouseMoved', 'mousePressed', 'mouseReleased'][kind] || 'mouseMoved', x: x / this.scale, y: y / this.scale, button: kind === 0 && !buttons ? 'none' : button, buttons,
        clickCount, pointerType: 'pen', force, tiltX, tiltY, modifiers: devModifiers(flags),
      });
      return;
    }
    if (this.drag && kind !== 3) {      // what the page lets be dragged moves over it
      const send = type => this.command('Input.dispatchDragEvent', { type, x: x, y: y, data: this.drag, modifiers: devModifiers(flags) });
      if (!this.dragOver) { this.dragOver = true; send('dragEnter'); }
      send('dragOver');
      if (kind !== 2) return;
      send('drop');
      this.drag = null;
    }
    const modifiers = inputModifiers(flags);
    if (kind === 3) { c.sendInputEvent({ type: 'mouseWheel', x, y, deltaX: dx, deltaY: dy, wheelTicksX: dx / 120, wheelTicksY: dy / 120, canScroll: true, hasPreciseScrollingDeltas: false, modifiers }); return; }
    const type = ['mouseMove', 'mouseDown', 'mouseUp', '', 'mouseLeave'][kind];
    const event = { type, x, y, modifiers, movementX: dx, movementY: dy };
    if (kind === 1 || kind === 2) { event.button = button; event.clickCount = clickCount || 1; }
    c.sendInputEvent(event);
  }

  touches(r) {
    const type = ['touchStart', 'touchMove', 'touchEnd', 'touchCancel'][r.u32()], modifiers = r.u32(), count = r.u32(), points = [];
    for (let i = 0; i < count; i++) points.push({ id: r.u32(), x: r.f64(), y: r.f64(), radiusX: r.f64() || 1, radiusY: r.f64() || 1, force: r.f64() || 1 });
    this.touching = count > 0;
    this.touch_(type, points, modifiers);
  }

  /* the protocol's points are in the page's pixels, however much larger it is shown now (uwpweb-preload.js tells) */
  touch_(type, points, modifiers) {
    const by = this.pinched || 1;
    this.command('Input.dispatchTouchEvent', { type, modifiers: devModifiers(modifiers || 0), touchPoints: points.map(p => ({ ...p, x: p.x / by, y: p.y / by })) });
  }

  /* control and the wheel over a phone's page: two fingers (Chromium's own Input.synthesizePinchGesture may end it) */
  async pinch(x, y, factor) {
    if (this.pinching || this.touching) return;
    this.pinching = true;
    const at = d => [{ id: 1001, x: x - d, y, force: 1 }, { id: 1002, x: x + d, y, force: 1 }];
    const from = 100 + 24 * Math.sign(factor - 1), steps = [from, ...[1, 2, 3, 4, 5, 6].map(i => from * (1 + (factor - 1) * i / 6))];
    this.touch_('touchStart', at(100));      // (it is a pinch once they have moved a little)
    for (const d of steps) { await new Promise(done => setTimeout(done, 16)); if (this.win) this.touch_('touchMove', at(d)); }
    if (this.win) this.touch_('touchEnd', []);
    this.pinching = false;
  }

  key(r) {
    const kind = r.u32(), vk = r.u32(), scan = r.u32(), flags = r.u32(), repeat = !!r.u32(), text = r.str(), extended = !!(scan & 0x100);
    const modifiers = devModifiers(flags);
    if (kind === 2) { this.command('Input.dispatchKeyEvent', { type: 'char', text, unmodifiedText: text, key: text, windowsVirtualKeyCode: text.charCodeAt(0), modifiers }); return; }
    const [key, code, location] = keyNames(vk, scan, text, extended);
    this.command('Input.dispatchKeyEvent', {
      type: kind ? 'keyUp' : 'rawKeyDown', windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk, key, code, location, autoRepeat: repeat, modifiers,
      isKeypad: location === 3, unmodifiedText: text, isSystemKey: !!(flags & 2) && !(flags & 1), commands: kind ? undefined : editing(vk, flags),
    });
  }

  /* ---- cookies ---- */

  putCookies(w, list) {
    w.u32(list.length);
    for (const c of list) w.str(c.name).str(c.value).str(c.domain).str(c.path).f64(c.session ? -1 : c.expirationDate).u32((c.secure ? 1 : 0) | (c.httpOnly ? 2 : 0) | ({ lax: 4, strict: 8, no_restriction: 0 }[c.sameSite] || 0));
  }

  async cookies(r, id) {
    const op = r.u32(), url = r.str(), jar = this.session.cookies;
    if (op === 0) {
      const list = await jar.get(url ? { url } : {});
      this.channel.reply(id, S_OK, w => {
        this.putCookies(w, list);
      });
      return;
    }
    const name = r.str(), value = r.str(), domain = r.str(), cookiePath = r.str(), expires = r.f64(), flags = r.u32();
    if (op === 1) {
      const host = domain.replace(/^\./, ''), details = { url: url || `http${flags & 1 ? 's' : ''}://${host}${cookiePath || '/'}`, name, value, path: cookiePath || '/', secure: !!(flags & 1), httpOnly: !!(flags & 2), sameSite: flags & 8 ? 'strict' : flags & 4 ? 'lax' : flags & 1 ? 'no_restriction' : 'unspecified' };
      if (domain.startsWith('.')) details.domain = domain;
      if (expires >= 0) details.expirationDate = expires;
      await jar.set(details).catch(e => this.channel.log(1, `cookie ${name}: ${e.message}`));
    } else {
      for (const c of await jar.get(op === 2 ? { ...(name ? { name } : {}), ...(url ? { url } : {}), ...(domain ? { domain: domain.replace(/^\./, '') } : {}) } : {}))
        await jar.remove(`http${c.secure ? 's' : ''}://${c.domain.replace(/^\./, '')}${c.path}`, c.name).catch(() => {});
    }
    this.channel.reply(id, S_OK);
  }
}

const OP = { get: 1, set: 2, call: 3, release: 4, root: 5 };
/* answered inside the app, by the fake Xbox Live and Minecraft services its own requests get (winhttp) */
const LOCAL_HOSTS = ['xboxlive.com', '*.xboxlive.com', '*.minecraft-services.net', '*.minecraft.playfabapi.com', '20ca2.playfabapi.com', '*.realms.minecraft.net'];

/* schemes a web view shows itself; others (mailto:, ms-windows-store:, steam: ...) are the system's */
function scheme(url) {
  if (/^chrome-extension:\/\/mhjfbmdgcfjbbpaeojofohoefgiehjai\//.test(url)) return true;     // Chromium's PDF viewer
  const m = /^([a-z][a-z0-9+.-]*):/i.exec(url || '');
  return !m || ['http', 'https', 'ms-appx-web', 'ms-appx', 'ms-appdata', 'ms-local-stream', 'about', 'javascript', 'data', 'file', 'blob', 'res', 'uwpweb-string', 'chrome-error'].includes(m[1].toLowerCase());
}

/* a failed load's status, as urlmon's HRESULTs, which uwpweb's clients know (-120 and -121 are lan.js's refusals) */
function netError(code) {
  const map = { '-3': 0x80004004, '-105': 0x800c0005, '-137': 0x800c0005, '-102': 0x800c0005, '-106': 0x800c0005, '-109': 0x800c0005, '-120': 0x800c0005, '-121': 0x800c0005, '-7': 0x800c000b, '-118': 0x800c000b, '-6': 0x800c0006, '-300': 0x800c0002, '-301': 0x800c000d, '-302': 0x800c000d, '-310': 0x800c0014 };
  if (code <= -200 && code > -300) return 0x800c0019;      // certificates
  return map[String(code)] || 0x800c0008;
}

/* flags: 1 control, 2 alt, 4 shift, 8 windows, 16 caps lock, 32 num lock; buttons held from bit 8: left, right, middle */
function inputModifiers(f) {
  const list = [];
  if (f & 1) list.push('control');
  if (f & 2) list.push('alt');
  if (f & 4) list.push('shift');
  if (f & 8) list.push('meta');
  if (f & 16) list.push('capsLock');
  if (f & 32) list.push('numLock');
  if (f & 0x100) list.push('leftButtonDown');
  if (f & 0x200) list.push('rightButtonDown');
  if (f & 0x400) list.push('middleButtonDown');
  return list;
}
const devModifiers = f => (f & 2 ? 1 : 0) | (f & 1 ? 2 : 0) | (f & 8 ? 4 : 0) | (f & 4 ? 8 : 0);

/* what Windows' editing keys do, which Chromium leaves to the browser */
function editing(vk, f) {
  const control = (f & 3) === 1, shift = !!(f & 4), plain = !(f & 11);
  const c = control ? { 65: 'selectAll', 67: 'copy', 86: shift ? 'pasteAndMatchStyle' : 'paste', 88: 'cut', 89: 'redo', 90: shift ? 'redo' : 'undo', 45: 'copy' }[vk]
    : plain && shift ? { 45: 'paste', 46: 'cut' }[vk] : null;
  return c ? [c] : undefined;
}

/* KeyboardEvent.key, .code and .location of a virtual key and its scan code */
const named = {
  8: ['Backspace', 'Backspace'], 9: ['Tab', 'Tab'], 12: ['Clear', 'Numpad5'], 13: ['Enter', 'Enter'], 16: ['Shift', 'ShiftLeft'], 17: ['Control', 'ControlLeft'], 18: ['Alt', 'AltLeft'],
  19: ['Pause', 'Pause'], 20: ['CapsLock', 'CapsLock'], 27: ['Escape', 'Escape'], 32: [' ', 'Space'], 33: ['PageUp', 'PageUp'], 34: ['PageDown', 'PageDown'], 35: ['End', 'End'],
  36: ['Home', 'Home'], 37: ['ArrowLeft', 'ArrowLeft'], 38: ['ArrowUp', 'ArrowUp'], 39: ['ArrowRight', 'ArrowRight'], 40: ['ArrowDown', 'ArrowDown'], 44: ['PrintScreen', 'PrintScreen'],
  45: ['Insert', 'Insert'], 46: ['Delete', 'Delete'], 91: ['Meta', 'MetaLeft'], 92: ['Meta', 'MetaRight'], 93: ['ContextMenu', 'ContextMenu'], 144: ['NumLock', 'NumLock'],
  145: ['ScrollLock', 'ScrollLock'], 166: ['BrowserBack', 'BrowserBack'], 167: ['BrowserForward', 'BrowserForward'], 173: ['AudioVolumeMute', 'AudioVolumeMute'],
  174: ['AudioVolumeDown', 'AudioVolumeDown'], 175: ['AudioVolumeUp', 'AudioVolumeUp'], 176: ['MediaTrackNext', 'MediaTrackNext'], 177: ['MediaTrackPrevious', 'MediaTrackPrevious'],
  178: ['MediaStop', 'MediaStop'], 179: ['MediaPlayPause', 'MediaPlayPause'],
};
/* a key's place on the keyboard is its scan code's, whatever the layout */
const scans = {};
[[0x02, 'Digit1 Digit2 Digit3 Digit4 Digit5 Digit6 Digit7 Digit8 Digit9 Digit0 Minus Equal'], [0x10, 'KeyQ KeyW KeyE KeyR KeyT KeyY KeyU KeyI KeyO KeyP BracketLeft BracketRight'],
  [0x1e, 'KeyA KeyS KeyD KeyF KeyG KeyH KeyJ KeyK KeyL Semicolon Quote Backquote'], [0x2b, 'Backslash KeyZ KeyX KeyC KeyV KeyB KeyN KeyM Comma Period Slash'], [0x56, 'IntlBackslash']]
  .forEach(([first, names]) => names.split(' ').forEach((n, i) => { scans[first + i] = n; }));
const pad = { 0x37: 'NumpadMultiply', 0x47: 'Numpad7', 0x48: 'Numpad8', 0x49: 'Numpad9', 0x4a: 'NumpadSubtract', 0x4b: 'Numpad4', 0x4c: 'Numpad5', 0x4d: 'Numpad6', 0x4e: 'NumpadAdd', 0x4f: 'Numpad1', 0x50: 'Numpad2', 0x51: 'Numpad3', 0x52: 'Numpad0', 0x53: 'NumpadDecimal' };

function keyNames(vk, scan, text, extended) {
  const s = scan & 0xff;
  if (vk === 16) return s === 0x36 ? ['Shift', 'ShiftRight', 2] : ['Shift', 'ShiftLeft', 1];
  if (vk === 17) return extended ? ['Control', 'ControlRight', 2] : ['Control', 'ControlLeft', 1];
  if (vk === 18) return extended ? ['Alt', 'AltRight', 2] : ['Alt', 'AltLeft', 1];
  if (vk === 13 && extended) return ['Enter', 'NumpadEnter', 3];
  if (vk === 111) return ['/', 'NumpadDivide', 3];
  if (!extended && pad[s]) return [named[vk] ? named[vk][0] : text || pad[s].slice(6), pad[s], 3];
  if (named[vk]) return [...named[vk], vk === 91 ? 1 : vk === 92 ? 2 : 0];
  if (vk >= 112 && vk <= 135) return [`F${vk - 111}`, `F${vk - 111}`, 0];
  return [text || (vk >= 65 && vk <= 90 ? String.fromCharCode(vk + 32) : vk >= 48 && vk <= 57 ? String.fromCharCode(vk) : 'Unidentified'),
    scans[s] || (vk >= 65 && vk <= 90 ? `Key${String.fromCharCode(vk)}` : vk >= 48 && vk <= 57 ? `Digit${String.fromCharCode(vk)}` : ''), 0];
}

module.exports = { Page, M, E, netError };
