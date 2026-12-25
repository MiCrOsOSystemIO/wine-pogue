'use strict';
/* Runs in every document of a web view before its own scripts, in a world of its own; world() is what it puts into the
 * page's: chrome.webview, window.external.notify, host objects, dialogs. uwpweb.js is the other end. */
const { ipcRenderer, contextBridge, webFrame, webUtils } = require('electron');

/* asks the app and waits; meanwhile the app may use the page (uwpweb.js, 'uwpweb:sync') */
function sync(kind, args) {
  let r = ipcRenderer.sendSync('uwpweb:sync', kind, args);
  while (r && r.nested) r = ipcRenderer.sendSync('uwpweb:nested', r.nested.id, command(r.nested.cmd));
  return r ? r.value : null;
}
const tell = (kind, ...args) => ipcRenderer.send('uwpweb:tell', kind, args);
const ask = (kind, args) => ipcRenderer.invoke('uwpweb:ask', kind, args);

const start = sync('init', []);

/* in the page's world */
function world(bridge, start) {
  const { Object, Array, String, Promise, Map, Error, TypeError, Symbol, Reflect, Proxy, JSON, Date, Function, Number, eval: evaluate } = window;
  const define = (o, name, value) => { try { Object.defineProperty(o, name, { value, configurable: true, writable: true, enumerable: true }); } catch (e) {} };

  /* ---- values given to and gotten from host objects ---- */
  const V = { UNDEFINED: 0, NULL: 1, BOOL: 2, NUMBER: 3, STRING: 4, DATE: 5, HOST: 6, JS: 7, ARRAY: 8 };
  const objects = new Map(), ids = new WeakMap(), hostIds = new WeakMap();
  let lastObject = 0;
  const released = new FinalizationRegistry(id => bridge.tell('release', id));
  function wrap(v) {
    switch (typeof v) {
      case 'undefined': return [V.UNDEFINED];
      case 'boolean': return [V.BOOL, v];
      case 'number': return [V.NUMBER, v];
      case 'bigint': return [V.NUMBER, Number(v)];
      case 'string': return [V.STRING, v];
      case 'symbol': return [V.UNDEFINED];
    }
    if (v === null) return [V.NULL];
    if (hostIds.has(v)) return [V.HOST, hostIds.get(v)];
    if (v instanceof Date) return [V.DATE, v.getTime()];
    if (Array.isArray(v)) return [V.ARRAY, v.map(wrap)];
    if (!ids.has(v)) { ids.set(v, ++lastObject); objects.set(lastObject, v); }
    return [V.JS, ids.get(v)];
  }
  function unwrap(v, isSync) {
    switch (v ? v[0] : 0) {
      case V.NULL: return null;
      case V.BOOL: case V.NUMBER: case V.STRING: return v[1];
      case V.DATE: return new Date(v[1]);
      case V.HOST: { const p = isSync ? syncObject(v[1]) : asyncObject(v[1]); return p; }
      case V.JS: return objects.get(v[1]);
      case V.ARRAY: return v[1].map(x => unwrap(x, isSync));
    }
    return undefined;
  }
  const answer = (r, isSync) => { if (r && r.error) { const e = new Error(r.error); if (r.status) e.number = r.status; throw e; } return r ? unwrap(r.value, isSync) : undefined; };

  /* a host object whose members are used at once: chrome.webview.hostObjects.sync.name, and WebView's allowed objects */
  function syncObject(id) {
    const local = Object.create(null), handlers = new Map();
    const own = {
      setLocalProperty: (n, x) => { local[n] = x; }, getLocalProperty: n => local[n],
      getHostProperty: n => answer(bridge.sync('host', ['get', id, String(n), []]), true),
      setHostProperty: (n, x) => { answer(bridge.sync('host', ['set', id, String(n), [wrap(x)]]), true); },
      applyHostFunction: args => answer(bridge.sync('host', ['call', id, '', Array.from(args || []).map(wrap)]), true),
      sync: () => p, async: () => asyncObject(id),
      addEventListener: (type, f) => { const l = handlers.get(type) || []; l.push(f); handlers.set(type, l); answer(bridge.sync('host', ['call', id, 'addEventListener', [wrap(type), wrap(f)]]), true); },
    };
    const p = new Proxy(function () {}, {
      get(t, name) {
        if (typeof name === 'symbol') return name === Symbol.toPrimitive ? () => String(answer(bridge.sync('host', ['get', id, '', []]), true)) : undefined;
        if (name in local) return local[name];
        if (Object.prototype.hasOwnProperty.call(own, name) && name !== 'addEventListener') return own[name];
        const r = bridge.sync('host', ['get', id, name, []]);
        if (r && r.method) return function () { return answer(bridge.sync('host', ['call', id, name, Array.from(arguments, wrap)]), true); };
        return answer(r, true);
      },
      set(t, name, value) { if (typeof name === 'symbol') return true; if (name in local) local[name] = value; else own.setHostProperty(name, value); return true; },
      apply(t, self, args) { return own.applyHostFunction(args); },
      has() { return true; },
      getPrototypeOf() { return Object.prototype; },
    });
    hostIds.set(p, id);
    return p;
  }

  /* the same with promises: a member is a promise of its value that can also be called and have members of its own */
  function asyncObject(id) { return asyncProxy(() => Promise.resolve(id), null, id); }
  function asyncProxy(owner, name, id) {
    /* resolves to the value: for a member it is read, for an object it is the object */
    const value = () => name === null ? null : owner().then(o => bridge.ask('host', ['get', o, name, []])).then(r => r && r.method ? p : answer(r, false));
    const objectId = () => name === null ? owner() : owner().then(o => bridge.ask('host', ['get', o, name, []])).then(r => { if (r && r.error) throw new Error(r.error); return r.value && r.value[0] === V.HOST ? r.value[1] : Promise.reject(new TypeError(`${name} is not an object`)); });
    const own = {
      getHostProperty: n => objectId().then(o => bridge.ask('host', ['get', o, String(n), []])).then(r => answer(r, false)),
      setHostProperty: (n, x) => objectId().then(o => bridge.ask('host', ['set', o, String(n), [wrap(x)]])).then(r => answer(r, false)),
      applyHostFunction: args => objectId().then(o => bridge.ask('host', ['call', o, '', Array.from(args || []).map(wrap)])).then(r => answer(r, false)),
      setLocalProperty: (n, x) => { local[n] = x; }, getLocalProperty: n => local[n],
      sync: () => objectId().then(syncObject), async: () => p,
    };
    const local = Object.create(null);
    const p = new Proxy(function () {}, {
      get(t, n) {
        if (typeof n === 'symbol') return undefined;
        if (n === 'then' || n === 'catch' || n === 'finally') { if (name === null) return undefined; const v = value(); return v[n].bind(v); }
        if (n in local) return local[n];
        if (Object.prototype.hasOwnProperty.call(own, n)) return own[n];
        return asyncProxy(objectId, n);
      },
      set(t, n, x) { if (typeof n !== 'symbol') own.setHostProperty(n, x); return true; },
      apply(t, self, args) {
        const given = args.map(wrap);
        return owner().then(o => bridge.ask('host', ['call', o, name || '', given])).then(r => answer(r, false));
      },
      has() { return true; },
    });
    if (id !== undefined) hostIds.set(p, id);
    return p;
  }

  /* ---- chrome.webview ---- */
  const listeners = [];
  const names = new Map(start.hosts);
  const root = new Map();
  function rootId(name) {
    if (!root.has(name)) { const r = bridge.sync('host', ['root', 0, name, []]); if (!r || r.error) throw new Error(`no host object ${name}`); root.set(name, r.value[1]); }
    return root.get(name);
  }
  const options = { shouldSerializeDates: true, forceLocalProperties: [], log: () => {}, defaultSyncProxy: false, forceAsyncMethodMatches: [], ignoreMemberNotFoundError: false, shouldPassTypedArraysAsArrays: false };
  const hostSync = new Proxy({}, { get: (t, n) => typeof n === 'string' && names.has(n) ? syncObject(rootId(n)) : undefined, has: (t, n) => names.has(n), ownKeys: () => [...names.keys()] });
  const hostObjects = new Proxy({}, {
    get(t, n) {
      if (n === 'sync') return hostSync;
      if (n === 'options') return options;
      if (n === 'cleanupSome') return () => {};
      return typeof n === 'string' && names.has(n) ? asyncObject(rootId(n)) : undefined;
    },
    has: (t, n) => n === 'sync' || n === 'options' || names.has(n),
  });
  const target = new EventTarget(), buffers = new Map(), writable = new Set();
  const webview = {
    postMessage(m) {
      if (!arguments.length) throw new TypeError("Failed to execute 'postMessage': 1 argument required, but only 0 present.");
      const j = JSON.stringify(m);
      bridge.tell('message', j === undefined ? 'null' : j, typeof m === 'string' ? m : null);
    },
    /* files go with the message as their paths (ICoreWebView2File) */
    postMessageWithAdditionalObjects(m, objects) {
      if (arguments.length < 2) throw new TypeError(`Failed to execute 'postMessageWithAdditionalObjects': 2 arguments required, but only ${arguments.length} present.`);
      const list = Array.from(objects), j = JSON.stringify(m);
      if (list.some(o => !(o instanceof File))) throw new DOMException("Failed to execute 'postMessageWithAdditionalObjects': an object is of a type that can't be sent.", 'DataCloneError');
      bridge.post(j === undefined ? 'null' : j, typeof m === 'string' ? m : null, list);
    },
    addEventListener(type, f, o) { target.addEventListener(type, f, o); },
    removeEventListener(type, f, o) { target.removeEventListener(type, f, o); },
    dispatchEvent(e) { return target.dispatchEvent(e); },
    releaseBuffer(b) {      // what the page wrote goes back to the app's memory
      const id = buffers.get(b);
      if (id) { buffers.delete(b); if (writable.has(id)) bridge.tell('buffer', id, new Uint8Array(b)); }
    },
    hostObjects,
  };
  if (!start.phone) {
    if (!window.chrome) define(window, 'chrome', {});
    define(window.chrome, 'webview', webview);
  }
  const external = window.external || {};
  if (!window.external) define(window, 'external', external);
  define(external, 'notify', function (text) {
    if (typeof text !== 'string') throw new TypeError('window.external.notify: a string is wanted');
    bridge.tell('notify', text);
  });

  /* ---- what the app shows for a page ---- */
  /* "leave this page?": Chromium's own question can't wait for an answer here, so this listener, the first there is, gives the page's
   * handlers an event of their own, asks, and lets the real one stop the navigation only when the answer was to stay */
  let unloading = false;
  if (start.webview2) window.addEventListener('beforeunload', e => {
    if (unloading) return;
    e.stopImmediatePropagation();
    const own = document.createEvent('BeforeUnloadEvent');
    own.initEvent('beforeunload', false, true);
    unloading = true;
    try { window.dispatchEvent(own); } finally { unloading = false; }
    if ((own.defaultPrevented || own.returnValue) && navigator.userActivation.hasBeenActive && !(bridge.sync('dialog', [3, '', '']) || {}).ok) e.preventDefault();
  }, true);
  define(window, 'alert', function (text) { bridge.sync('dialog', [0, arguments.length ? String(text) : '', '']); });
  define(window, 'confirm', function (text) { const r = bridge.sync('dialog', [1, arguments.length ? String(text) : '', '']); return !!(r && r.ok); });
  define(window, 'prompt', function (text, value) { const r = bridge.sync('dialog', [2, arguments.length ? String(text) : '', value === undefined ? '' : String(value)]); return r && r.ok ? r.text : null; });
  define(window, 'print', function () { if (start.webview2) bridge.tell('print'); });
  if (start.top) define(window, 'close', function () { bridge.tell('close'); });
  /* the Windows clipboard is the app's: fetched before a script reads it, given on after one writes it */
  if (navigator.clipboard) for (const name of ['readText', 'read', 'writeText', 'write']) {
    const real = Clipboard.prototype[name];
    if (real) define(Clipboard.prototype, name, function () {
      if (name.startsWith('read')) return bridge.ask('clipboard', []).then(() => real.apply(this, arguments));
      return real.apply(this, arguments).then(v => { bridge.tell('copied'); return v; });
    });
  }
  /* a page that reads the controller itself plays with it: it is no longer turned into moves between links */
  const pads = Navigator.prototype.getGamepads;
  if (pads) define(Navigator.prototype, 'getGamepads', function () { if (!pads.told) { pads.told = true; bridge.tell('gamepad'); } return pads.call(this); });

  const text = v => v === undefined || v === null ? '' : String(v);
  const show = e => { try { return e && e.stack ? String(e.stack) : String(e); } catch (x) { return 'error'; } };
  function onWindow(name) { try { Object.defineProperty(window, name, { configurable: true, enumerable: true, get: () => syncObject(rootId(name)), set(v) { define(window, name, v); } }); } catch (e) {} }
  for (const [name, on] of names) if (on) onWindow(name);

  return {
    /* { value } or { failed, text }; { csp } when the page's policy keeps eval from running (nothing has run then) */
    eval(code, json) {
      try {
        const v = evaluate(code);
        if (!json) return { value: text(v) };
        const j = JSON.stringify(v);
        return { value: j === undefined ? 'null' : j };
      } catch (e) {
        if (e instanceof EvalError && /Content Security Policy|unsafe-eval/i.test(e.message)) return { csp: true };
        return { failed: true, text: show(e) };
      }
    },
    invoke(name, args) {
      try {
        if (name === 'eval') return { value: text(evaluate(args[0])) };
        const f = window[name];
        if (typeof f !== 'function') return { failed: true, text: `${name} is not a function` };
        return { value: text(f.apply(window, args)) };
      } catch (e) {
        if (name === 'eval' && e instanceof EvalError) return { csp: true };
        return { failed: true, text: show(e) };
      }
    },
    message(data, string) {
      const event = new MessageEvent('message', { data: string ? data : JSON.parse(data || 'null') });
      Object.defineProperty(event, 'source', { value: webview });
      target.dispatchEvent(event);
    },
    buffer(id, access, extra, data) {
      const event = new Event('sharedbufferreceived'), buffer = data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength);
      buffers.set(buffer, id);
      if (access) writable.add(id); else writable.delete(id);
      Object.defineProperty(event, 'getBuffer', { value: () => buffer });
      Object.defineProperty(event, 'additionalData', { value: extra ? JSON.parse(extra) : undefined });
      Object.defineProperty(event, 'source', { value: webview });
      target.dispatchEvent(event);
    },
    host(name, on) { names.set(name, on); root.delete(name); if (on) onWindow(name); },
    unhost(name) { if (names.get(name)) { try { delete window[name]; } catch (e) {} } names.delete(name); root.delete(name); },
    object(op, id, name, values) {
      const o = objects.get(id);
      try {
        if (op === 'release') { objects.delete(id); return { value: [0] }; }
        if (o === undefined) return { failed: true, text: 'released object' };
        if (op === 'get') return { value: wrap(name ? o[name] : o) };
        if (op === 'set') { o[name] = unwrap(values[0], true); return { value: [0] }; }
        const args = values.map(v => unwrap(v, true));
        return { value: wrap(name ? o[name](...args) : o(...args)) };
      } catch (e) { return { failed: true, text: show(e) }; }
    },
  };
}

/* a message with files: their paths are found out here, where the page can't make any up */
const post = (json, string, files) => tell('message', json, string, Array.from(files, f => webUtils.getPathForFile(f)));

const page = contextBridge.executeInMainWorld({ func: world, args: [{ sync, tell, ask, post }, start] });

/* the app's scripts for every new document, before the page's own */
for (const script of start.scripts) webFrame.executeJavaScript(script, false, () => {}).catch(() => {});

/* in the page's world whatever its policy says; the value comes back as a copy */
function evalPast(code, json) {
  let out = { failed: true, text: 'no result' };
  webFrame.executeJavaScript(code, false, (value, error) => {
    if (error) { out = { failed: true, text: String(error.message || error) }; return; }
    const j = json ? JSON.stringify(value) : undefined;
    out = { value: json ? (j === undefined ? 'null' : j) : value === undefined || value === null ? '' : String(value) };
  }).catch(() => {});
  return out;
}

function command(cmd) {
  let r;
  switch (cmd.k) {
    case 'eval': r = page.eval(cmd.code, cmd.json); return r.csp ? evalPast(cmd.code, cmd.json) : r;
    case 'invoke': r = page.invoke(cmd.name, cmd.args); return r.csp ? evalPast(cmd.args[0], false) : r;
    case 'message': page.message(cmd.text, cmd.string); return { value: null };
    case 'host': page.host(cmd.name, cmd.onWindow); return { value: null };
    case 'unhost': page.unhost(cmd.name); return { value: null };
    case 'object': return page.object(cmd.op, cmd.object, cmd.name, cmd.values);
    case 'buffer': page.buffer(cmd.id, cmd.access, cmd.extra, cmd.data); return { value: null };
    case 'edge': edge(cmd.last); return { value: null };
    case 'pad': return { value: steer(cmd.action) };
  }
  return { failed: true, text: `unknown command ${cmd.k}` };
}
ipcRenderer.on('uwpweb:command', (event, id, cmd) => {
  let result;
  try { result = command(cmd); } catch (e) { result = { failed: true, text: String(e && e.message) }; }
  ipcRenderer.send('uwpweb:done', id, result);
});

if (!start.top) document.addEventListener('DOMContentLoaded', () => tell('loaded'));
for (const type of ['copy', 'cut']) window.addEventListener(type, () => tell('copied'), true);
for (const type of ['pointerdown', 'keydown']) window.addEventListener(type, e => { if (e.isTrusted) tell('gesture'); }, true);

/* how much larger a phone's page is shown, by its viewport or two fingers */
if (start.phone && start.top) {
  let told = 0;
  const pinched = () => { const s = visualViewport.scale; if (s !== told) tell('pinched', told = s); };
  visualViewport.addEventListener('resize', pinched);
  for (const type of ['DOMContentLoaded', 'load']) window.addEventListener(type, pinched);
}

/* the first or last thing the Tab key stops at */
const stops = () => [...document.querySelectorAll('a[href],button,input:not([type=hidden]),select,textarea,summary,[tabindex],[contenteditable=true],iframe,video[controls],audio[controls]')].filter(e => !e.disabled && e.tabIndex >= 0 && (!e.checkVisibility || e.checkVisibility({ checkVisibilityCSS: true })));
function edge(last) { const list = stops(), e = list[last ? list.length - 1 : 0]; if (e) e.focus({ focusVisible: true }); }
/* Tab past them goes on in the app's window */
if (start.webview2 && start.top) window.addEventListener('keydown', e => {
  if (e.key !== 'Tab' || !e.isTrusted || e.ctrlKey || e.altKey || e.defaultPrevented) return;
  const list = stops(), at = document.activeElement;
  if (!list.length || at === list[e.shiftKey ? 0 : list.length - 1]) { e.preventDefault(); tell('tabout', e.shiftKey); }
});
/* the keys browsers act on themselves, when the page doesn't */
if (start.webview2) window.addEventListener('keydown', e => {
  if (!e.isTrusted) return;
  const ctrl = e.ctrlKey && !e.altKey && !e.metaKey, alt = e.altKey && !e.ctrlKey && !e.metaKey, plain = !e.ctrlKey && !e.altKey && !e.metaKey, k = e.key;
  const name = plain && k === 'F5' && !e.shiftKey || ctrl && !e.shiftKey && e.code === 'KeyR' || k === 'BrowserRefresh' ? 'reload' : k === 'F5' && (ctrl || plain) || ctrl && e.shiftKey && e.code === 'KeyR' ? 'refresh'
    : alt && k === 'ArrowLeft' || k === 'BrowserBack' ? 'back' : alt && k === 'ArrowRight' || k === 'BrowserForward' ? 'forward' : ctrl && e.code === 'KeyP' ? 'print' : ctrl && !e.shiftKey && e.code === 'KeyF' ? 'find' : plain && k === 'F3' || ctrl && e.code === 'KeyG' ? (e.shiftKey ? 'findback' : 'findnext')
    : plain && k === 'F12' || ctrl && e.shiftKey && (e.code === 'KeyI' || e.code === 'KeyJ' || e.code === 'KeyC') ? 'devtools' : ctrl && (k === '+' || k === '=') ? 'larger' : ctrl && k === '-' ? 'smaller' : ctrl && k === '0' ? 'normal' : null;
  if (name) setTimeout(() => { if (!e.defaultPrevented) tell('accelerator', name); }, 0);
}, true);

/* where text is typed, for the input method's window and the touch keyboard */
let caretTimer = 0;
function caret() {
  caretTimer = 0;
  const e = document.activeElement;
  const editable = e && (e.isContentEditable || e.tagName === 'TEXTAREA' || (e.tagName === 'INPUT' && !/^(button|checkbox|color|file|hidden|image|radio|range|reset|submit)$/.test(e.type)));
  if (e && /^I?FRAME$/.test(e.tagName)) return;     // that document tells
  if (!editable) { if (document.hasFocus()) tell('caret', 0, 0, 0, 0, ''); return; }
  let box = e.getBoundingClientRect();
  if (e.isContentEditable) { const s = getSelection(); if (s.rangeCount) { const b = s.getRangeAt(0).getBoundingClientRect(); if (b.height) box = b; } }
  let x = box.left, y = box.top;
  for (let w = window; w !== w.parent; w = w.parent) { try { const f = w.frameElement.getBoundingClientRect(); x += f.left; y += f.top; } catch (err) { break; } }
  tell('caret', x, y, box.width, box.height, e.isContentEditable || e.tagName === 'TEXTAREA' ? 'multiline' : e.type || 'text');
}
const later = () => { if (!caretTimer) caretTimer = setTimeout(caret, 30); };
document.addEventListener('focusin', later, true);
document.addEventListener('focusout', later, true);
document.addEventListener('selectionchange', later, true);

/* a controller: to the nearest thing that can be chosen in a direction, or A on it */
function steer(action) {
  const box = e => { const b = e.getBoundingClientRect(); return { l: b.left, t: b.top, r: b.right, b: b.bottom, x: (b.left + b.right) / 2, y: (b.top + b.bottom) / 2, w: b.width, h: b.height }; };
  const now = document.activeElement, active = now && now !== document.body && now !== document.documentElement ? now : null;
  if (action === 'press') {
    if (!active) return false;
    if (/^(INPUT|TEXTAREA|SELECT)$/.test(active.tagName) && !/^(button|checkbox|image|radio|reset|submit|file)$/.test(active.type)) { active.focus(); return false; }
    active.click();
    return true;
  }
  const all = [...document.querySelectorAll('a[href],button,input:not([type=hidden]),select,textarea,summary,[tabindex],[role=button],[role=link],[contenteditable=true],video[controls],iframe')]
    .filter(e => !e.disabled && e.tabIndex >= 0 && (!e.checkVisibility || e.checkVisibility({ checkOpacity: true, checkVisibilityCSS: true })));
  const seen = all.map(e => [e, box(e)]).filter(([, b]) => b.w > 1 && b.h > 1);
  let from = active ? box(active) : null;
  if (!from || from.b < 0 || from.t > innerHeight) from = { l: 0, r: innerWidth, t: 0, b: 0, x: innerWidth / 2, y: 0 };
  let best = null, least = Infinity;
  for (const [e, b] of seen) {
    if (e === active || e === document.body || active && e.contains(active)) continue;     // not what is around it
    const along = { up: from.t - b.b, down: b.t - from.b, left: from.l - b.r, right: b.l - from.r }[action];
    const ahead = { up: b.y < from.y, down: b.y > from.y, left: b.x < from.x, right: b.x > from.x }[action];
    if (!ahead || along < -Math.min(b.w, b.h) / 2) continue;
    const across = action === 'up' || action === 'down' ? Math.max(0, b.l - from.r, from.l - b.r) : Math.max(0, b.t - from.b, from.t - b.b);
    const middle = action === 'up' || action === 'down' ? Math.abs(b.x - from.x) : Math.abs(b.y - from.y);
    const cost = Math.max(0, along) + across * 3 + middle * 0.3;
    if (cost < least) { least = cost; best = e; }
  }
  const far = action === 'up' || action === 'down' ? innerHeight : innerWidth;
  if (best && least < far * 2) {
    best.focus({ focusVisible: true, preventScroll: true });
    best.scrollIntoView({ block: 'nearest', inline: 'nearest', behavior: 'smooth' });
    return true;
  }
  const step = { up: [0, -0.6], down: [0, 0.6], left: [-0.6, 0], right: [0.6, 0] }[action];
  scrollBy({ left: step[0] * innerWidth, top: step[1] * innerHeight, behavior: 'smooth' });
  return true;
}
