'use strict';
/* mshtml's page engine: the script of the page process. It has the app's pages in frames of its own and carries out what
 * mshtml calls (Gecko's DOM interfaces, mshtml-ops.js), and tells it what happens in the pages, waiting for its answers.
 * Scripts of pages don't run here but in the app, in Wine's jscript and vbscript.
 *
 * Every message is: type, id or flags, ... The app's process and this one take turns: while one waits for an answer it also
 * serves the other's calls. When the app starts to call it wakes us up and we stay with it, reading its calls, until it is
 * back in its message loop and says so (IDLE).
 *
 * This process is in Chromium's sandbox, without Node: it reaches the app through Electron's own process (mshtml-main.js),
 * which takes 100 times as long as a pipe, so once it can, through a file that mshtml-worker.js reads and writes (see there).
 * Messages are numbered, as each may take either way; big ones always take the first. */
if (location.href !== 'http://page.wine/') return;

const { ops, classes } = require('./mshtml-ops.js');
const { KNOWN, FOREIGN, toEngine, fromEngine, attrUrl, cssUrls } = require('./mshtml-urls.js');
const { ipcRenderer } = require('electron');

const CALL = 1, RESULT = 2, CALLBACK = 3, ANSWER = 4, RELEASE = 5, IDLE = 6, POSTS = 7, WAKE = 0x100;
const PAGE = { EVENT: 1, RECORDS: 2, PARSED: 3, LOADED: 4, FRAME_ADDED: 5, FRAME_GONE: 6, LOAD_FRAME: 7, NAVIGATE: 8, MEDIA: 9,
  CONTEXT_MENU: 10, DROP_LISTENERS: 11, LOG: 12, TOOLTIP: 13, PLUGIN: 14, PLUGIN_GONE: 15, PLUGIN_RECT: 16, CARET: 17 };
const REC_BIND = 0, REC_SCRIPT = 1, REC_PARSER_SCRIPT = 2, REC_ATTR = 3;
const NS_OK = 0, E_FAIL = 0x80004005, E_INVALIDARG = 0x80070057, E_NOTIMPL = 0x80004001;

const DEBUG = process.argv.includes('--engine-debug');
const debug = DEBUG ? (...a) => ipcRenderer.send('debug', a.map(x => typeof x === 'string' ? x.slice(0, 150) : String(x)).join(' ')) : () => {};

/* ---- bytes ---- */

const NONE = new Uint8Array(0), encoder = new TextEncoder();
const utf8 = text => encoder.encode(text);
function concat(list) {
  const all = new Uint8Array(list.reduce((n, b) => n + b.length, 0));
  let at = 0;
  for (const b of list) { all.set(b, at); at += b.length; }
  return all;
}
/* also of 16-bit units, which needn't be valid UTF-16 */
function charsOf(units) {
  if (units.length <= 4096) return String.fromCharCode.apply(null, units);
  let text = '';
  for (let i = 0; i < units.length; i += 4096) text += String.fromCharCode.apply(null, units.subarray(i, i + 4096));
  return text;
}

/* ---- the file that is shared with the app: see mshtml-worker.js ---- */

const SLOTS = 8, SLOT = 65536, HEAD = 24, SHARED = 4096;
const KICK = 0, SEEN = 1, RUNNING = 2, OUT = 3, DONE = 4, IN = 5, WAITING = 6, APP = 7, NAPPING = 8, EVENTS = 9, ELSEWHERE = 10;
/* Chromium's main thread may not sleep, for pages' sake, but ours has to wait for the app anyway, and when it does so without a
 * pause it gets its turn on a busy processor last. mshtml-main.js allows V8's own functions for this */
%SetAllowAtomicsWait(true);
let shared = null, memory = null, bytes = null, shared32 = null;   /* its numbers, and all of it */
let fast = false;               /* the app uses it as well */
let taken = 0, given = 0, theirs = 0, rung = 0;       /* records: that we took, that we made and that the app took; and the sleep it was rung from */

function kick() {
  Atomics.add(shared, KICK, 1);
  if (!Atomics.load(shared, RUNNING) || Atomics.load(shared, NAPPING)) Atomics.notify(shared, KICK);
}
/* the worker sleeps, and has seen all there was */
const asleep = () => !shared || !Atomics.load(shared, RUNNING) && Atomics.load(shared, SEEN) === Atomics.load(shared, KICK) && Atomics.load(shared, DONE) === given && Atomics.load(shared, IN) === taken;
/* once our records are in the file: the app may have gone to sleep before */
function ring() {
  if (!shared || rung === given || Atomics.load(shared, DONE) !== given) return;
  rung = given;
  if (Atomics.load(shared, APP)) ipcRenderer.send('ring');
}
/* nobody waits for an answer to what we sent */
function settle() {
  if (!shared || rung === given) return;
  for (const end = performance.now() + 2000; rung !== given && performance.now() < end;) {
    const events = Atomics.load(shared, EVENTS);
    ring();
    if (rung !== given) Atomics.wait(shared, EVENTS, events, 1000);
  }
}

/* The app waits for our first message until the file is open, as a page that works from its start on may leave us no time later */
function startWorker() {
  let worker, said = false;
  const hello = () => { if (!said) { said = true; new Out().u32(CALLBACK).u32(0).u32(0).u32(PAGE.LOG).u32(0).str('hello').send(); } };
  const failed = why => { log(1, 'no shared file:', why); hello(); };
  setTimeout(hello, 5000);
  try {
    memory = new SharedArrayBuffer(SHARED + 2 * SLOTS * SLOT);
    worker = new Worker('http://page.wine/worker.js');
  } catch (e) { failed(e.message); return; }
  worker.onerror = e => failed(e.message);
  worker.onmessage = e => {
    if (e.data === 'open') {
      shared = new Int32Array(memory, 0, 16);
      bytes = new Uint8Array(memory);
      shared32 = new Int32Array(memory);
      ipcRenderer.send('file', SHARED + 2 * SLOTS * SLOT);
      hello();
    } else if (e.data === 'message') turn(false);
    else failed(e.data);
  };
  worker.postMessage(memory);
}

/* ---- messages ---- */

let inBuf = new Uint8Array(SLOT), inView = new DataView(inBuf.buffer), inUnits = new Uint16Array(inBuf.buffer), inEnd = 0;
let lastIn = 0, lastOut = 0;    /* the messages' numbers */
let slow = [];                  /* those that came through Electron's process: [number, records the app took, bytes] */

/* the reading position in the message that is being taken apart; all of it is read before anything is carried out */
let rp = 0;
function room(size) {
  if (inBuf.length < size) { inBuf = new Uint8Array(size + 3 & ~3); inView = new DataView(inBuf.buffer); inUnits = new Uint16Array(inBuf.buffer); }
  rp = 0;
  inEnd = size;
}
function takeMessage() {
  if (slow.length && slow[0][0] === lastIn + 1) {
    const [number, ack, data] = slow.shift();
    lastIn = number;
    theirs = Math.max(theirs, ack);
    room(data.length);
    inBuf.set(data);
    return true;
  }
  if (!shared || Atomics.load(shared, IN) === taken) return false;
  const at = SHARED + (taken + 1) % SLOTS * SLOT, head = at >> 2;
  if (shared32[head + 1] !== lastIn + 1) return false;       /* the one before it comes the other way */
  const size = shared32[head + 2];
  lastIn++;
  theirs = Math.max(theirs, shared32[head + 3]);
  room(size);
  inBuf.set(bytes.subarray(at + HEAD, at + HEAD + size));
  taken++;
  fast = true;
  return true;
}
/* false when there is none and we needn't wait for one */
function nextMessage(wait) {
  if (takeMessage()) return true;
  if (shared) Atomics.store(shared, WAITING, wait ? 2 : 1);
  try {
    for (;;) {
      const events = shared && Atomics.load(shared, EVENTS), there = shared && Atomics.load(shared, IN);
      if (takeMessage()) return true;
      ring();
      /* the next one, or a later one, comes the other way */
      const missing = shared && (there !== taken || Atomics.load(shared, ELSEWHERE) - (slow.length ? slow[slow.length - 1][0] : lastIn) > 0);
      if (!missing && !asleep()) { Atomics.wait(shared, EVENTS, events, 1000); continue; }
      settle();
      const list = ipcRenderer.sendSync(wait ? 'wait' : 'take');
      if (list.length) slow.push(...list);
      if (shared) kick();       /* it may be in the file */
      while (!wait) {
        const now = shared && Atomics.load(shared, EVENTS);
        if (takeMessage()) return true;
        if (asleep()) return false;
        Atomics.wait(shared, EVENTS, now, 1000);
      }
    }
  } finally {
    if (shared) {
      Atomics.store(shared, WAITING, 0);
      if (here()) turnLater();          /* it came while the worker still saw us wait */
    }
  }
}
const ru32 = () => { const v = rp + 4 <= inEnd ? inView.getUint32(rp, true) : 0; rp += 4; return v; };
const rf64 = () => { const v = inView.getFloat64(rp, true); rp += 8; return v; };
function rstr() {
  const n = ru32();
  if (n === 0xffffffff) return null;
  const s = charsOf(inUnits.subarray(rp >> 1, (rp >> 1) + n));
  rp += (n * 2 + 3) & ~3;
  return s;
}
function rbytes() { const n = ru32(), b = inBuf.slice(rp, rp + n); rp += (n + 3) & ~3; return b; }

class Out {
  constructor() { this.make(1024); this.at = 0; }
  make(size) { this.buf = new Uint8Array(size); this.view = new DataView(this.buf.buffer); this.units = new Uint16Array(this.buf.buffer); }
  need(n) { if (this.at + n > this.buf.length) { const old = this.buf; this.make((this.at + n) * 2 + 7 & ~7); this.buf.set(old.subarray(0, this.at)); } }
  u32(v) { this.need(4); this.view.setUint32(this.at, v, true); this.at += 4; return this; }
  f64(v) { this.need(8); this.view.setFloat64(this.at, v, true); this.at += 8; return this; }
  str(s) {
    if (s === null || s === undefined) return this.u32(0xffffffff);
    s = String(s);
    const n = s.length;
    this.u32(n); this.need(n * 2 + 2);
    for (let i = 0, at = this.at >> 1; i < n; i++) this.units[at + i] = s.charCodeAt(i);
    this.at += (n * 2 + 3) & ~3;
    return this;
  }
  bytes(b) { this.u32(b.length); this.need(b.length + 4); this.buf.set(b, this.at); this.at += (b.length + 3) & ~3; return this; }
  obj(o) {
    if (o === null || o === undefined) return this.u32(0);
    const e = entryOf(o);
    e.sent++;
    return this.u32(e.handle).u32(e.cls);
  }
  send() {
    lastOut = lastOut + 1 | 0;
    if (!fast || this.at > SLOT - HEAD || given - theirs >= SLOTS - 1) { ipcRenderer.send('message', lastOut, taken, this.buf.slice(0, this.at)); return; }
    const k = given + 1, at = SHARED + (SLOTS + k % SLOTS) * SLOT, head = at >> 2, words = this.at >> 2;
    bytes.set(this.buf.subarray(0, this.at), at + HEAD);
    shared32[head] = k; shared32[head + 1] = lastOut; shared32[head + 2] = this.at; shared32[head + 3] = taken; shared32[head + 5] = 0;
    let sum = Math.imul(Math.imul(Math.imul(k, 31) + lastOut, 31) + this.at, 31) + taken | 0;
    for (let i = head + 6, end = i + words; i < end; i++) sum = Math.imul(sum, 31) + shared32[i] | 0;
    shared32[head + 4] = sum;
    given = k;
    Atomics.store(shared, OUT, k);
    kick();
  }
}

function log(level, ...text) { new Out().u32(CALLBACK).u32(1).u32(0).u32(PAGE.LOG).u32(level).str(text.join(' ')).send(); settle(); }

/* ---- objects ---- */

const entries = [null];         /* by handle: { obj, handle, cls, sent } */
const byObject = new Map();
const freeHandles = [];
const classIndex = {};
classes.forEach((name, i) => { classIndex[name] = i; });
const tagOf = Object.prototype.toString;
const NODE_CLASS = { 2: 'Attr', 3: 'Text', 4: 'CDATASection', 7: 'ProcessingInstruction', 8: 'Comment', 9: 'XMLDocument', 10: 'DocumentType', 11: 'DocumentFragment' };
const XHTML = 'http://www.w3.org/1999/xhtml', SVG = 'http://www.w3.org/2000/svg';

function classOf(o) {
  if (o instanceof Frame) return 'Frame';
  const tag = tagOf.call(o).slice(8, -1);
  if (typeof o.nodeType === 'number') {
    if (o.nodeType === 1) {
      if (o.namespaceURI === SVG) return 'SVGElement';
      if (o.namespaceURI !== XHTML) return 'Element';
      return tag in classIndex ? tag : 'HTMLElement';
    }
    if (o.nodeType === 9) return docInfo(o).xml ? 'XMLDocument' : 'HTMLDocument';
    return NODE_CLASS[o.nodeType] || 'Node';
  }
  if (tag in classIndex) return tag;
  if (tag.endsWith('Event')) {
    if ('relatedTarget' in o && 'buttons' in o) return 'MouseEvent';
    return 'detail' in o && 'view' in o ? 'UIEvent' : 'Event';
  }
  if (tag.startsWith('CSS') && tag.endsWith('Rule')) return 'CSSRule';
  if (tag.startsWith('CSSStyle')) return 'CSSStyleDeclaration';
  if (tag.endsWith('NodeList')) return 'NodeList';
  if (tag.endsWith('Collection')) return 'HTMLCollection';
  if (tag === 'FrameList') return 'WindowCollection';
  return 'Unknown';
}

function entryOf(o) {
  let e = byObject.get(o);
  if (e) return e;
  const handle = freeHandles.length ? freeHandles.pop() : entries.length;
  e = { obj: o, handle, cls: classIndex[classOf(o)], sent: 0 };
  entries[handle] = e;
  byObject.set(o, e);
  return e;
}

function release(handle, received) {
  const e = entries[handle];
  if (!e) return;
  e.sent -= received;
  if (e.sent > 0) return;
  entries[handle] = null;
  byObject.delete(e.obj);
  freeHandles.push(handle);
}

function objectOf(handle) {
  if (!handle) return null;
  const e = entries[handle];
  if (!e) throw new Error('no object ' + handle);
  return e.obj;
}

/* ---- calls ---- */

let serving = 0;                /* calls of the app that are being carried out */
let held = false, turning = false, lastCallback = 0;
const answers = new Map();

const readers = {
  S: () => rstr(), W: () => rstr(), b: () => ru32() !== 0, i: () => ru32() | 0, d: rf64, l: rf64, o: () => objectOf(ru32()), r: rbytes,
  v() {
    switch (ru32()) {
    case 1: return rf64();
    case 2: return rstr();
    case 3: return objectOf(ru32());
    }
    return undefined;
  },
};
const writers = {
  s: (w, v) => w.str(typeof v === 'string' && v.includes('wine-url:') ? fromEngine(v) : v), B: (w, v) => w.u32(v ? 1 : 0), N: (w, v) => w.u32(v), H: (w, v) => w.u32(v), F: (w, v) => w.f64(v), D: (w, v) => w.f64(v),
  L: (w, v) => w.f64(Number(v)), O: (w, v) => w.obj(v),
  R: (w, v) => w.bytes(v),
};

function statusOf(e) {
  if (e && typeof e.nsresult === 'number') return e.nsresult;
  if (tagOf.call(e) === '[object DOMException]') return e.code ? (0x80530000 | e.code) >>> 0 : 0x80530000;
  if (e && e.name === 'TypeError') return E_INVALIDARG;
  return E_FAIL;
}

const functions = new Array(ops.length);
const inCodes = /[SbidlvoWr]/;

/* a method of an interface as a function of the object and its arguments */
function functionOf(op) {
  const [iface, method, sig] = ops[op];
  for (const name of [iface + '.' + method, method]) if (overrides[name]) return overrides[name];
  if (sig === 'S' && iface.startsWith('nsIDOMHTML') && (/^Set(Src|Background|Poster)$/.test(method) || method === 'SetData' && iface === 'nsIDOMHTMLObjectElement' || method === 'SetHref' && iface === 'nsIDOMHTMLLinkElement')) {
    const fn = functionFor(iface, method, sig);
    return (o, v) => { fn(o, attrUrl(v)); if (method === 'SetSrc') pictureSet(o); };
  }
  if (sig === 's' && iface.startsWith('nsIDOMHTML') && /^Get(Src|Background|Poster|Data)$/.test(method)) {
    const fn = functionFor(iface, method, sig);
    return o => { const v = fn(o); return typeof v === 'string' && v.startsWith('wine-url:') ? fromEngine(v).replace(/^[a-z][\w+.-]*:/i, x => x.toLowerCase()) : v; };
  }
  if (iface === 'nsIDOMWindow') { const fn = functionFor(iface, method, sig); return (o, ...args) => fn(windowOf(o), ...args); }
  return functionFor(iface, method, sig);
}

function functionFor(iface, method, sig) {
  const name = method[0].toLowerCase() + method.slice(1);
  const ins = [...sig].filter(c => inCodes.test(c)).length;
  const prop = method[3] ? method[3].toLowerCase() + method.slice(4) : '';
  if (method.startsWith('Get') && !ins) return o => typeof o[name] === 'function' ? o[name]() : o[prop];
  if (method.startsWith('Set') && ins === 1) return (o, v) => { if (typeof o[name] === 'function') o[name](v); else o[prop] = v; };
  return (o, ...args) => o[name](...args);
}

function serveCall() {
  const id = ru32();
  let op = ru32();
  const handle = ru32();
  let sig, fn, name;
  if (op === 0xffffffff) { name = rstr(); sig = rstr(); fn = engine[name]; }
  else { sig = ops[op][2]; fn = functions[op] || (functions[op] = functionOf(op)); }
  const w = new Out().u32(RESULT).u32(id).u32(0);
  serving++;
  try {
    const self = objectOf(handle), args = [];
    let outs = '', ret;
    for (const c of sig) {
      if (readers[c]) args.push(readers[c]());
      else if (c !== 'x') outs += c;
    }
    if (DEBUG) debug(' '.repeat(serving - 1) + '>', name || ops[op].join('.'), ...args.map(a => a && typeof a === 'object' ? tagOf.call(a) : a));
    try { ret = fn(self, ...args); } finally { flushRecords(); }
    if (outs.length === 1) writers[outs](w, ret);
    else for (let i = 0; i < outs.length; i++) writers[outs[i]](w, ret[i]);
  } catch (e) {
    const status = statusOf(e);
    if (tagOf.call(e) !== '[object DOMException]' && typeof e.nsresult !== 'number') log(1, name || ops[op].join('.'), e && e.stack || e);
    w.at = 8;         /* where the status is */
    w.u32(status);
  }
  serving--;
  w.send();
}

/* calls the app doesn't wait for: all are read first, then carried out */
const posted = { listen: 1, observe: 1 };
function servePosts() {
  const calls = [];
  while (rp < inEnd) calls.push([ru32(), rstr(), rstr(), ru32(), ru32() !== 0]);
  for (const [handle, name, text, number, flag] of calls) {
    if (DEBUG) debug('>>', name, text, number, flag);
    try { if (posted[name] === 1) engine[name](objectOf(handle), text, number, flag); }
    catch (e) {
      log(1, name, e && e.stack || e);
      if (name === 'listen') notHeard(number);
    }
  }
}
/* the app counts how often we have a listener */
function notHeard(id) { new Out().u32(CALLBACK).u32(1).u32(0).u32(PAGE.DROP_LISTENERS).u32(1).u32(id).send(); }

function serveMessage(wait) {
  if (!nextMessage(wait)) return false;
  let type = ru32();
  if (type & WAKE) { held = true; type &= ~WAKE; }
  switch (type) {
  case CALL: serveCall(); break;
  case ANSWER: { const id = ru32(); answers.set(id, ru32()); break; }
  case RELEASE: while (rp < inEnd) release(ru32(), ru32()); break;
  case POSTS: servePosts(); break;
  case IDLE: held = false; if (DEBUG) debug('idle'); break;
  }
  return true;
}

/* An event's handler that waits for a dialog to close (nsbridge.c's detach_callbacks) let the page go on. Following a link
 * or sending a form waits until the handler has ended, which may still prevent it */
const ANSWER_LATER = 0x0ace0001, late = new Map(), stopped = new WeakSet();
let lastAnswered = 0, replaying = '';
function wentOn(e, id) {
  const target = e.composedPath()[0];
  if (!e.cancelable || e.defaultPrevented || !target || !target.closest) return;
  let act = null;
  if (e.type === 'submit') { const submitter = e.submitter; act = () => target.requestSubmit(submitter); }
  else if (e.type === 'click') {
    const button = target.closest('button,input[type=submit],input[type=image]'), link = target.closest('a[href],area[href]');
    if (button && button.form && /^(submit|image)$/.test(button.type)) act = () => button.click();
    else if (link) act = () => link.click();
  }
  if (!act) return;
  e.preventDefault();
  late.set(id, { e, act });
}

/* calls the app and waits; returns its status */
function callApp(kind, fill) {
  const id = ++lastCallback;
  if (DEBUG) debug(' '.repeat(serving) + '<', Object.keys(PAGE).find(k => PAGE[k] === kind));
  const w = new Out().u32(CALLBACK).u32(serving ? 1 : 0).u32(id).u32(kind);
  fill(w);
  w.send();
  while (!answers.has(id)) serveMessage(true);
  const status = answers.get(id);
  lastAnswered = id;
  answers.delete(id);
  settle();
  if (held && !serving) turnLater();    /* it began to call us just then */
  return status;
}

/* the app has something for us while we don't wait for it; there may be more in Electron's process when that says so */
const here = () => slow.length > 0 || shared !== null && Atomics.load(shared, IN) !== taken;
const laterOn = new MessageChannel();
laterOn.port1.onmessage = () => { turning = false; turn(false); };
function turnLater() { if (!turning) { turning = true; laterOn.port2.postMessage(0); } }
function turn(look) {
  if (look || held || here()) while (serveMessage(held) && (held || here()));
  settle();
  if (newPlugins.size) startPlugins();
  if (plugins.size) placePlugins();
}

/* ---- documents and frames ---- */

const docs = new WeakMap();     /* what we know of a document */
function docInfo(doc) {
  let info = docs.get(doc);
  if (!info) docs.set(doc, info = { xml: doc.contentType !== 'text/html', type: doc.contentType, frame: null, parser: null, observed: false, first: true, listeners: [], url: null });
  return info;
}

/* one place for documents: a view or a frame element; mshtml's outer window */
class Frame {
  constructor(element, parent) {
    liveFrames.add(this);
    this.element = element;
    this.parent = parent;
    this.win = element.contentWindow;
    this.busy = false;
    this.loaded = true;
    this.nativeLoaded = false;
    this.firing = false;
    this.gone = false;
    frames.set(this.win, this);
    /* the element's load event comes with our own of the page */
    element.addEventListener('load', e => { if (!this.firing) e.stopImmediatePropagation(); }, true);
  }
  get document() { return this.win ? this.win.document : null; }
}
const frames = new WeakMap();   /* by window */
const liveFrames = new Set();
const frameByElement = new WeakMap();

const frameOf = o => o instanceof Frame ? o : frames.get(o);
const windowOf = o => o instanceof Frame ? o.win : o;

const URL_ATTR = /^(src|background|data|poster|dynsrc)$/i;
/* and those in the text of a page */
function htmlUrls(html) {
  if (!html || !/[=(\s"'][a-z][\w+.-]+:/i.test(html)) return html;
  const attr = (all, before, quoted, d, s) => {
    const v = d !== undefined ? d : s !== undefined ? s : quoted, q = d !== undefined ? '"' : s !== undefined ? "'" : '';
    return FOREIGN.test(v) && !KNOWN.test(v.trim()) ? before + q + toEngine(v.trim().replace(/&amp;/g, '&')) + q : all;
  };
  return cssUrls(html.replace(/(\s(?:src|background|data|poster|dynsrc)\s*=\s*)("([^"]*)"|'([^']*)'|[^\s>"']+)/gi, attr)
    .replace(/<link\b[^>]*>/gi, link => link.replace(/(\shref\s*=\s*)("([^"]*)"|'([^']*)'|[^\s>"']+)/gi, attr)));
}

/* Before version 9, IE took an element it didn't know as an empty one, and left its end tag out */
const TAGS = new Set(('a abbr acronym address applet area article aside audio b base basefont bdi bdo bgsound big blockquote body br button canvas caption center ' +
  'cite code col colgroup command content data datalist dd del details dfn dialog dir div dl dt em embed fieldset figcaption figure font footer form frame ' +
  'frameset h1 h2 h3 h4 h5 h6 head header hgroup hr html i iframe image img input ins isindex kbd label legend li link listing main map mark marquee menu menuitem ' +
  'meta meter nav nobr noembed noframes noscript object ol optgroup option output p param picture plaintext pre progress q rb rp rt rtc ruby s samp script ' +
  'section select shadow small source span strike strong style sub summary sup svg math table tbody td template textarea tfoot th thead time title tr track tt u ul ' +
  'var video wbr xmp').split(' '));
const TOKENS = /<!--[^]*?(?:-->|$)|<(script|style|textarea|title|xmp|noframes|noembed|iframe|plaintext|svg|math)(?=[\s/>])[^]*?(?:<\/\1\s*>|$)|<(\/?)([a-z][^\s/>]*)(?:"[^"]*"|'[^']*'|[^>"'])*>/gi;
/* nor did it keep white space alone in a table's parts */
const TABLE_SPACE = /(<!--[^]*?-->|<(?:script|style|textarea|xmp|title)(?=[\s>])[^]*?<\/(?:script|style|textarea|xmp|title)\s*>)|(<(?:table|thead|tbody|tfoot|tr|td|th|colgroup|col)(?=[\s>])[^>]*>|<\/(?:thead|tbody|tfoot|tr|td|th|caption|colgroup)\s*>)\s+(?=<)|(>)\s+(?=<\/(?:table|thead|tbody|tfoot|tr|td|th)\s*>)/gi;
function oldTags(doc, html, mode) {
  if (!((mode || docInfo(doc).mode) < 9)) return html;
  html = html.replace(TABLE_SPACE, (all, raw, tag, end) => raw || tag || end);
  return html.replace(TOKENS, (all, raw, end, name) => {
    if (!name || TAGS.has(name.toLowerCase())) return all;
    return end ? '' : `${all.replace(/\/>$/, '>')}</${name}>`;
  });
}

const mo = new MutationObserver(records => { takeRecords(records); });
const EVENT_ATTRS = ('abort activate afterprint afterupdate animationend animationiteration animationstart beforeactivate beforecopy beforecut ' +
  'beforedeactivate beforeeditfocus beforepaste beforeprint beforeunload beforeupdate blur bounce cancel canplay canplaythrough cellchange change ' +
  'click close compositionend compositionstart compositionupdate contextmenu controlselect copy cuechange cut dataavailable datasetchanged ' +
  'datasetcomplete dblclick deactivate domcontentloaded drag dragend dragenter dragleave dragover dragstart drop durationchange emptied ended ' +
  'error errorupdate filterchange finish focus focusin focusout hashchange help input keydown keypress keyup layoutcomplete load loadeddata ' +
  'loadedmetadata loadend loadstart losecapture message mousedown mouseenter mouseleave mousemove mouseout mouseover mouseup mousewheel move ' +
  'moveend movestart mscontentzoom msmanipulationstatechanged offline online page pagehide pageshow paste pause play playing popstate progress ' +
  'propertychange ratechange readystatechange reset resize resizeend resizestart rowenter rowexit rowsdelete rowsinserted scroll seeked seeking ' +
  'select selectionchange selectstart show stalled start stop storage storagecommit submit suspend timeout timeupdate toggle transitionend ' +
  'unload volumechange waiting').split(' ').map(n => 'on' + n);
const observeOptions = { childList: true, subtree: true, attributes: true, attributeFilter: [...EVENT_ATTRS, 'src'] };

const started = new WeakSet();  /* scripts that ran, or never will */
const hasContent = script => script.hasAttribute('src') || script.textContent !== '';
const hasEvents = el => { const a = el.attributes; for (let i = 0; i < a.length; i++) { const n = a[i].name; if (n[0] === 'o' && n[1] === 'n') return true; } return false; };

let quiet = 0;                  /* changes that are ours */
function flushRecords() {
  if (quiet) return;
  for (let records = mo.takeRecords(); records.length; records = mo.takeRecords()) takeRecords(records);
}

function takeRecords(records) {
  let doc = null, list = [], after = [];
  const send = () => {
    if (list.length) {
      const entries = list, d = doc;
      list = [];
      callApp(PAGE.RECORDS, w => {
        w.obj(d).u32(entries.length);
        for (const e of entries) { w.u32(e[0]).obj(e[1]); if (e[0] === REC_ATTR) w.str(e[2]); }
      });
    }
    const todo = after;
    after = [];
    for (const fn of todo) fn();
  };
  /* only the parser's scripts are announced: mshtml starts the ones that a script adds */
  const script = (node, info) => {
    if (!started.has(node) && node.isConnected && info.parser && info.parser.writing) info.parser.open = node;
  };
  const visit = (node, info) => {
    switch (node.nodeType) {
    case 8: if (info.first || node.data.startsWith('[if')) list.push([REC_BIND, node]); break;
    case 10: if (info.first) list.push([REC_BIND, node]); break;     /* only there it decides the mode */
    case 1: {
      const name = node.namespaceURI === XHTML ? node.localName : '';
      const isFrame = name === 'iframe' || name === 'frame';
      if (isFrame) { send(); addFrame(node, info, after); }     /* its document takes the mode of ours, which may be known by now */
      if (info.first || isFrame || name === 'script' || name === 'meta' || hasEvents(node)) list.push([REC_BIND, node]);
      if (name === 'script') script(node, info);
      if (name === 'object' && isControl(node)) newPlugins.add(node);
      break;
    }
    default: if (info.first) list.push([REC_BIND, node]);
    }
    info.first = false;
  };
  for (const r of records) {
    const d = r.target.ownerDocument || r.target, info = docInfo(d);
    if (d !== doc) { send(); doc = d; }
    if (r.type === 'childList') {
      for (const node of r.removedNodes) if (!node.isConnected) removeFrames(node);
      if (!info.observed) continue;
      for (const node of r.addedNodes) {
        if (!node.isConnected) continue;
        visit(node, info);
        if (node.nodeType === 1 && node.firstChild) {
          const walker = d.createTreeWalker(node, 1 | 128 | 512);
          while (walker.nextNode()) visit(walker.currentNode, info);
        }
      }
    } else if (r.attributeName === 'src') {
      if (frameByElement.has(r.target)) { const f = frameByElement.get(r.target); after.push(() => loadFrame(f)); }
    } else if (info.observed) list.push([REC_ATTR, r.target, r.attributeName]);
    if (after.length) send();
  }
  send();
  if (newPlugins.size) startPlugins();
}

function addFrame(element, info, after) {
  if (frameByElement.has(element) && !frameByElement.get(element).gone || !element.contentWindow) return;
  const frame = new Frame(element, info.frame);
  frameByElement.set(element, frame);
  /* or Chromium replaces the document with that of its own navigation, which is under way */
  renewDocument(frame);
  frame.document.open();
  frame.document.close();
  prepareDocument(frame);
  callApp(PAGE.FRAME_ADDED, w => w.obj(frame).obj(info.frame));
  after.push(() => loadFrame(frame));
}

function loadFrame(frame) {
  if (frame.gone) return;
  const src = fromEngine((frame.element.getAttribute('src') || '').trim());
  if (!src && !docInfo(frame.document).parser) {
    /* its document is there already, and nobody is told of a navigation */
    frame.firing = true;
    frame.element.dispatchEvent(new frame.element.ownerDocument.defaultView.Event('load'));
    frame.firing = false;
    return;
  }
  frame.loaded = false;
  callApp(PAGE.LOAD_FRAME, w => w.obj(frame).str(src).str(fromEngine(frame.element.baseURI)));
}

function removeFrames(node) {
  if (node.nodeType !== 1) return;
  const list = [...node.getElementsByTagName('iframe'), ...node.getElementsByTagName('frame')];
  if (node.localName === 'iframe' || node.localName === 'frame') list.push(node);
  if (plugins.size) for (const e of [...plugins.keys()]) if (node.contains(e)) stopPlugin(e);
  for (const element of list) {
    const frame = frameByElement.get(element);
    if (!frame || frame.gone) continue;
    frame.gone = true;
    callApp(PAGE.FRAME_GONE, w => w.obj(frame));
  }
}

/* a new document in a frame: ours are the first listeners */
function prepareDocument(frame) {
  const win = frame.win, doc = win.document, info = docInfo(doc);
  info.frame = frame;
  info.images = new Set();      /* that were loaded, by address */
  info.detached = new Set();    /* images that load outside the page */
  win.addEventListener('DOMContentLoaded', () => {
    if (newPlugins.size) startPlugins(true);
    if (info.parser && !info.parser.told) { info.parser.told = true; callApp(PAGE.PARSED, w => w.obj(frame).obj(doc)); }
  }, true);
  win.addEventListener('load', e => {
    if (e.target !== doc && e.target !== win || frame.firing) return;
    e.stopImmediatePropagation();
    frame.nativeLoaded = true;
    checkLoaded(frame);
  }, true);
  for (const type of ['load', 'error'])
    doc.addEventListener(type, e => {
      const t = e.target;
      if (t.nodeType !== 1 || !e.isTrusted) return;
      if (/^i?frame$/i.test(t.localName)) return e.stopImmediatePropagation();  /* ours comes once the app loaded it */
      if (!/^(link|style|img|input)$/i.test(t.localName)) return;
      const url = t.localName === 'link' ? t.href : t.localName === 'style' ? t.textContent : t.src;
      settled.set(t, url);
      info.detached.delete(t);  /* it is in the page now */
      if (type === 'load' && /^i/.test(t.localName)) info.images.add(url);
      if (told.get(t) === url) { told.delete(t); e.stopImmediatePropagation(); }
      win.setTimeout(() => { if (frame.win === win && win.document === doc) resourceSettled(frame, t); });  /* after its other listeners */
    }, true);
  /* the sheet of controls and the like: scripts don't see it among the page's, which win over it */
  const sheet = new win.CSSStyleSheet();
  sheet.replaceSync(AGENT_CSS);
  doc.adoptedStyleSheets = [info.agentSheet = sheet];
  watchInput(frame, win, doc);
  /* Chromium leaves out an animation's end when nobody listens for it as the animation starts */
  for (const type of ['animationstart', 'animationiteration', 'animationend', 'animationcancel', 'transitionrun', 'transitionstart', 'transitionend', 'transitioncancel'])
    win.addEventListener(type, () => {}, true);
  win.addEventListener('pageshow', e => { if (!frame.firing) e.stopImmediatePropagation(); }, true);
  if (win.navigation) win.navigation.addEventListener('navigate', e => navigated(frame, e));
}

/* What a document still waits for. Chromium doesn't count what the first document of a frame loads, so that is done here */
const settled = new WeakMap();  /* elements whose load ended, by address */
const told = new WeakMap();     /* pictures whose load event we sent, by address */
const isPending = (e, url) => settled.get(e) !== url;
function pendingSheets(doc) {
  for (const l of doc.querySelectorAll('link[rel~=stylesheet i][href]')) {
    const type = l.getAttribute('type');
    if (!l.sheet && l.getAttribute('href') && !l.disabled && (!type || /^text\/css/i.test(type.trim())) && !/\balternate\b/i.test(l.rel) && URL.canParse(l.href) && isPending(l, l.href)) return true;
  }
  for (const e of doc.querySelectorAll('style')) {
    if (!e.sheet || !/@import/i.test(e.textContent) || !isPending(e, e.textContent)) continue;
    try { for (const r of e.sheet.cssRules) if (r.type === 3 && !r.styleSheet) return true; } catch (err) {}
  }
  return false;
}
const pendingImages = doc => { if (docInfo(doc).detached.size) return true; for (const i of doc.images) if (!i.complete && i.loading !== 'lazy' && isPending(i, i.src)) return true; return false; };
function resourceSettled(frame, t) {
  const parser = docInfo(frame.win.document).parser;
  if (parser && parser.waiting && !pendingSheets(frame.win.document)) { parser.waiting = false; parser.run(); }
  if (!frame.loaded) checkLoaded(frame);
}

function checkLoaded(frame) {
  const info = frame.document && docInfo(frame.document);
  if (frame.loaded || frame.busy || !frame.nativeLoaded || !info || !info.parser || !info.parser.told) return;
  if (pendingSheets(frame.document) || pendingImages(frame.document)) return;
  if (plugins.size) placePlugins();
  frame.loaded = true;
  const win = frame.win;
  for (const [target, type] of [[win, 'load'], [win, 'pageshow'], [frame.element, 'load']]) {
    if (target === frame.element && !frame.parent) break;
    if (frame.win !== win) return;
    frame.firing = true;
    const w = target === win ? win : frame.element.ownerDocument.defaultView;
    const event = type === 'pageshow' ? new w.PageTransitionEvent(type) : new w.Event(type);
    if (target === win) targets.set(event, win.document);
    target.dispatchEvent(event);
    frame.firing = false;
    if (type === 'load' && target === win) { placeCaret(win.document); callApp(PAGE.LOADED, w2 => w2.obj(frame)); }
  }
}
const targets = new WeakMap();  /* the target of events we sent */

function dropListeners(info) {
  if (!info.listeners.length) return;
  const ids = info.listeners.map(l => l.id);
  info.listeners = [];
  info.dead = true;
  callApp(PAGE.DROP_LISTENERS, w => { w.u32(ids.length); for (const id of ids) w.u32(id); });
}

/* takes the old document away (its unload events are sent) and makes an empty one */
function renewDocument(frame) {
  const element = frame.element, parent = element.parentNode, next = element.nextSibling;
  const old = frame.win && docs.get(frame.win.document);
  flushRecords();
  quiet++;
  try {
    element.remove();
    mo.takeRecords();
    parent.insertBefore(element, next);
    mo.takeRecords();
  } finally { quiet--; }
  if (old) dropListeners(old);
  frame.win = element.contentWindow;
  frames.set(frame.win, frame);
}

const isXml = type => /^(text\/xml|application\/xml|[^;]*\+xml)\s*(;|$)/i.test(type);

function charsetOf(name) { try { return new TextDecoder(name).encoding; } catch (e) { return null; } }

/* what the first bytes say of their encoding */
function sniffCharset(b) {
  if (b[0] === 0xef && b[1] === 0xbb && b[2] === 0xbf) return 'utf-8';
  if (b[0] === 0xff && b[1] === 0xfe) return 'utf-16le';
  if (b[0] === 0xfe && b[1] === 0xff) return 'utf-16be';
  return null;
}
/* UTF-16 without a mark: every other byte of what is in Latin letters is 0 */
function sniffUtf16(b) {
  const n = Math.min(b.length & ~1, 1024);
  let le = n >= 30, be = le;
  for (let i = 0; i < n && (le || be); i += 2) {
    if (!b[i] || b[i + 1]) le = false;
    if (b[i] || !b[i + 1]) be = false;
  }
  return le ? 'utf-16le' : be ? 'utf-16be' : null;
}
function metaCharset(b, xml) {
  const text = charsOf(b.subarray(0, 4096));
  const m = xml ? /^<\?xml[^>]*encoding\s*=\s*["']([^"']+)/i.exec(text) : /<meta[^>]*charset\s*=\s*["']?\s*([^\s"'/>;]+)/i.exec(text);
  const name = m && charsetOf(m[1]);
  return name && name.startsWith('utf-16') ? 'utf-8' : name;
}

/* feeds a document: text goes in up to the end of each script, whose turn it then is in the app */
class Parser {
  constructor(frame, doc) {
    this.frame = frame;
    this.doc = doc;
    this.text = '';             /* not yet written */
    this.inner = '';            /* written by a script, incomplete */
    this.ended = false;
    this.told = false;          /* the app knows that it is done */
    this.writing = false;
    this.open = null;           /* the script that is being read */
    this.running = false;
    this.waiting = false;       /* for style sheets */
    this.bytes = null;
    this.decoder = null;
    this.nesting = 0;
  }
  data(bytes) {
    if (!this.decoder) {
      this.bytes = this.bytes ? concat([this.bytes, bytes]) : bytes;
      if (this.bytes.length < 1024 && !this.ended && !this.charset) { return; }
      this.decode();
    } else this.text += this.decoder.decode(bytes, { stream: true });
    this.run();
  }
  decode() {
    const b = this.bytes || NONE, info = docInfo(this.doc);
    const charset = sniffCharset(b) || this.charset || sniffUtf16(b) || metaCharset(b, info.xml) || (info.xml ? 'utf-8' : 'windows-1252');
    info.charset = charset;
    this.decoder = new TextDecoder(charset);
    this.text += this.decoder.decode(b, { stream: true });
    this.bytes = null;
  }
  end() {
    if (!this.decoder && (this.bytes || !this.scripted)) this.decode();
    if (this.decoder) this.text += this.decoder.decode();
    this.ended = true;
    this.run();
  }
  /* the next piece of a text: to the end of a script, or all but a tag that isn't complete; null when there is none */
  piece(text, last) {
    const m = /<\/script[\s/>]/i.exec(text);
    if (m) {
      const end = text.indexOf('>', m.index);
      if (end >= 0) return text.slice(0, end + 1);
      if (!last) return m.index ? text.slice(0, m.index) : null;
    }
    if (last) return text || null;
    const hold = /<(?:[a-z/!][^>]*)?$/i.exec(text.slice(-4096));
    if (hold) text = text.slice(0, text.length - hold[0].length);
    return text || null;
  }
  put(text) {
    /* a comment before the document type meant quirks mode to IE: a type that means it to Chromium too */
    if (!this.begun && !docInfo(this.doc).xml) text = text.replace(/^(\s*(?:<!--[^]*?-->\s*)+<!doctype\s+html)\s*>/i, '$1 PUBLIC "-//W3C//DTD HTML 3.2//EN">');
    this.begun = true;
    this.writing = true;
    /* the rest of a script that came in parts is no HTML */
    if (!docInfo(this.doc).xml && !this.open) text = oldTags(this.doc, htmlUrls(text), docInfo(this.doc).mode || 5);
    try { this.doc.defaultView.Document.prototype.write.call(this.doc, text); } catch (e) { log(1, 'write', e.stack); }
    flushRecords(); 
    this.writing = false;
    const script = this.open;
    if (script && /<\/script[^>]*>$/i.test(text)) {
      this.open = null;
      if (!started.has(script)) {
        started.add(script);
        if (docInfo(this.doc).observed) callApp(PAGE.RECORDS, w => w.obj(this.doc).u32(1).u32(REC_PARSER_SCRIPT).obj(script));
        flushRecords();
      }
    }
  }
  run() {
    if (this.running || this.waiting) return;
    this.running = true;
    try {
      for (;;) {
        if (this.dead()) return;
        let text = this.piece(this.text, this.ended);
        if (text === null) break;
        /* the head says what mode the rest is read in */
        const body = this.inBody || docInfo(this.doc).xml ? -1 : text.search(/<body[\s>]/i);
        if (body >= 0) this.inBody = true;
        const type = !this.begun && body < 0 && /^\s*<!doctype[^>]*>/i.exec(text);
        if (body > 0) text = text.slice(0, body);
        else if (type) text = type[0];
        if (!this.open && /<\/script[^>]*>$/i.test(text)) {
          /* a script waits for the style sheets before it */
          const start = text.toLowerCase().lastIndexOf('<script');
          if (start > 0) text = text.slice(0, start);
          else if (pendingSheets(this.doc)) { this.waiting = true; break; }
        }
        this.text = this.text.slice(text.length);
        this.nesting++;
        this.put(text);
        this.nesting--;
        if (this.inner) { this.text = this.inner + this.text; this.inner = ''; }
      }
    } finally { this.running = false; }
    if (this.ended && !this.closed && !this.waiting) {
      this.closed = true;
      this.doc.close(); 
      flushRecords();
      startPlugins();
      if (!this.told) { this.told = true; if (!this.dead()) callApp(PAGE.PARSED, w => w.obj(this.frame).obj(this.doc)); }
      flushRecords();
      if (this.doc.readyState === 'complete') this.frame.nativeLoaded = true;
      checkLoaded(this.frame);
    }
  }
  dead() { return this.frame.gone || !this.frame.win || this.frame.win.document !== this.doc; }
  /* document.write of a script */
  write(text) {
    this.inner += text;
    for (;;) {
      const piece = this.piece(this.inner, false);
      if (piece === null) break;
      this.inner = this.inner.slice(piece.length);
      const open = this.open, writing = this.writing;
      this.put(piece);
      this.writing = writing;
      if (this.dead()) return;
      void open;
    }
  }
}

/* ---- ActiveX controls: the app puts their windows over their places ---- */

const plugins = new Map();      /* object elements whose control runs, and where it is */
const newPlugins = new Set();   /* those that may not be complete yet */
const isControl = e => /^\s*clsid:/i.test(e.getAttribute('classid') || '');
const rootOf = frame => { while (frame.parent) frame = frame.parent; return frame; };
/* Internet Explorer has no ring around a field with the focus, and a dotted one around what else has it */
const AGENT_CSS = ':where(input,textarea,select,[contenteditable],body,html,div):focus-visible{outline:none}:where(a,area,button,input[type=button],input[type=submit],input[type=reset],input[type=checkbox],input[type=radio]):focus-visible{outline:1px dotted}' +
  ':where(object[classid^="clsid:" i]){display:inline-block;overflow:hidden}' +
  ':where(object[classid^="clsid:" i]:not([width])){width:0}:where(object[classid^="clsid:" i]:not([height])){height:0}';

function startPlugins(all) {
  for (const e of [...newPlugins]) {
    const win = e.ownerDocument.defaultView, info = docInfo(e.ownerDocument);
    if (!e.isConnected || !win || !info.frame) { newPlugins.delete(e); continue; }
    if (!all && info.parser && !info.parser.closed) {
      /* the parser may still be inside it */
      let last = e.ownerDocument.documentElement;
      while (last && last !== e) last = last.lastChild;
      if (last) continue;
    }
    newPlugins.delete(e);
    if (plugins.has(e)) continue;
    plugins.set(e, '');
    if (callApp(PAGE.PLUGIN, w => w.u32(rootOf(info.frame).viewId).obj(e))) {
      /* what is inside it is shown instead */
      plugins.delete(e);
      e.animate({ width: ['auto', 'auto'], height: ['auto', 'auto'] }, { fill: 'both', duration: 0 });
    } else {
      e.animate({ contentVisibility: ['hidden', 'hidden'] }, { fill: 'both', duration: 0 });
      watchPlugins(e);
    }
  }
}

function stopPlugin(e) {
  if (!plugins.delete(e)) return;
  if (!plugins.size) { clearInterval(pluginTimer); pluginTimer = 0; pluginChanges.disconnect(); }
  callApp(PAGE.PLUGIN_GONE, w => w.obj(e));
}

/* looks where they are in the next frame, and in those after it for as long as one moves */
let looking = false, pluginTimer = 0;
function lookSoon() {
  if (looking || !plugins.size) return;
  looking = true;
  window.requestAnimationFrame(() => { looking = false; if (placePlugins()) lookSoon(); });
}
const pluginChanges = new MutationObserver(lookSoon);
const PLUGIN_MOVES = ['scroll', 'resize', 'load', 'toggle', 'transitionrun', 'animationstart'];
function watchPlugins(e) {
  for (let doc = e.ownerDocument; doc; ) {
    pluginChanges.observe(doc, { subtree: true, childList: true, attributes: true, characterData: true });
    const frame = docInfo(doc).frame;
    doc = frame && frame.parent ? frame.element.ownerDocument : null;
  }
  /* what moves without any of these: a changed style sheet, a picture's size */
  if (!pluginTimer) pluginTimer = setInterval(() => { if (placePlugins()) lookSoon(); }, 200);
  lookSoon();
}

/* a box of an element in its view, and what can be seen of it; null without one */
function placeOf(e) {
  let box = e.getClientRects()[0];
  if (!box) return null;
  let { left, top, right, bottom } = box, clip = { left, top, right, bottom }, shown = true;
  const cut = b => { clip.left = Math.max(clip.left, b.left); clip.top = Math.max(clip.top, b.top); clip.right = Math.min(clip.right, b.right); clip.bottom = Math.min(clip.bottom, b.bottom); };
  let frame = docInfo(e.ownerDocument).frame;
  if (e.ownerDocument.defaultView.getComputedStyle(e).visibility !== 'visible') shown = false;
  for (let at = e; frame; ) {
    const win = at.ownerDocument.defaultView, root = at.ownerDocument.documentElement;
    if (!win) return null;
    for (let p = at.parentElement; p && p !== root && p !== at.ownerDocument.body; p = p.parentElement)
      if (win.getComputedStyle(p).overflow !== 'visible') cut(p.getBoundingClientRect());
    cut({ left: 0, top: 0, right: root.clientWidth || win.innerWidth, bottom: win.innerHeight });
    if (!frame.parent) break;
    at = frame.element;
    const b = at.getClientRects()[0];
    if (!b) return null;
    const dx = b.left + at.clientLeft, dy = b.top + at.clientTop;
    left += dx; right += dx; top += dy; bottom += dy;
    clip = { left: clip.left + dx, right: clip.right + dx, top: clip.top + dy, bottom: clip.bottom + dy };
    frame = docInfo(at.ownerDocument).frame;
  }
  if (!frame) return null;
  const by = frame.zoom || 1, list = b => [b.left, b.top, b.right, b.bottom].map(v => Math.round(v * by));
  if (!shown || clip.right <= clip.left || clip.bottom <= clip.top) clip = { left: 0, top: 0, right: 0, bottom: 0 };
  return [list({ left, top, right, bottom }), list(clip)];
}

/* true when one of them moved */
function placePlugins() {
  let moved = false;
  for (const [e, was] of [...plugins]) {
    if (!e.isConnected || !e.ownerDocument.defaultView) { stopPlugin(e); continue; }
    const place = placeOf(e) || [[0, 0, 0, 0], [0, 0, 0, 0]], now = place.join();
    if (now === was || !was && !place[0].some(v => v) || !plugins.has(e)) continue;
    plugins.set(e, now);
    moved = true;
    callApp(PAGE.PLUGIN_RECT, w => { w.obj(e); for (const v of place.flat()) w.u32(v); });
  }
  return moved;
}

/* ---- the caret, menus, tooltips, the clipboard and controllers ---- */

const isTyped = e => e.isContentEditable || e.ownerDocument.designMode === 'on' || e.localName === 'textarea' ||
  e.localName === 'input' && !/^(button|checkbox|color|file|hidden|image|radio|range|reset|submit)$/.test(e.type);
let caretTimer = 0, lastCaret = '', tipTimer = 0, tip = null;

/* where text is typed, for the input method */
function tellCaret(root) {
  let e = null, win = root.win;
  while (win) {
    e = win.document.activeElement;
    const inner = e && frameByElement.get(e);
    if (!inner || !inner.win) break;
    win = inner.win;
  }
  let box = e && isTyped(e) ? e.getBoundingClientRect() : null;
  const kind = !box ? 0 : e.type === 'password' ? 2 : 1;
  if (box && (e.isContentEditable || e.ownerDocument.designMode === 'on')) {
    const s = win.getSelection(), b = s && s.rangeCount && s.getRangeAt(0).getBoundingClientRect();
    if (b && b.height) box = b;
  }
  let { left, top, right, bottom } = box || { left: 0, top: 0, right: 0, bottom: 0 };
  for (let f = frameOf(win); f && f.parent; f = f.parent) { const b = f.element.getBoundingClientRect(); left += b.left; right += b.left; top += b.top; bottom += b.top; }
  const now = [kind, ...[left, top, right, bottom].map(v => Math.round(v * root.zoom))];
  if (now.join() === lastCaret) return;
  lastCaret = now.join();
  callApp(PAGE.CARET, w => { w.u32(root.viewId); for (const v of now) w.u32(v); });
}

const point = (frame, e) => { let x = e.clientX, y = e.clientY; for (; frame.parent; frame = frame.parent) { const b = frame.element.getBoundingClientRect(); x += b.left + frame.element.clientLeft; y += b.top + frame.element.clientTop; } return [Math.round(x * frame.zoom), Math.round(y * frame.zoom), frame]; };

function watchInput(frame, win, doc) {
  const later = () => { if (!caretTimer) caretTimer = setTimeout(() => { caretTimer = 0; const root = rootOf(frame); if (root.win && !root.gone) tellCaret(root); }, 30); };
  for (const type of ['focusin', 'focusout', 'selectionchange']) doc.addEventListener(type, later, true);
  for (const type of PLUGIN_MOVES) win.addEventListener(type, lookSoon, { capture: true, passive: true });
  /* Electron leaves something of a list's first, wider picture beside it */
  win.addEventListener('mousedown', e => { if (e.target.closest && e.target.closest('select,input[list]')) for (const t of [100, 300]) setTimeout(() => ipcRenderer.send('redraw'), t); }, true);
  for (const type of ['copy', 'cut']) win.addEventListener(type, () => ipcRenderer.send('copied', rootOf(frame).viewId), true);
  const hide = () => { clearTimeout(tipTimer); if (tip) { const f = tip; tip = null; callApp(PAGE.TOOLTIP, w => w.obj(f).u32(0).u32(0).str(null)); } };
  win.addEventListener('mouseover', e => {
    const holder = e.target.closest && e.target.closest('[title]'), text = holder && holder.getAttribute('title');
    hide();
    if (!text || !e.isTrusted) return;
    const [x, y, root] = point(frame, e);
    tipTimer = setTimeout(() => { if (root.gone || !holder.isConnected) return; tip = root; callApp(PAGE.TOOLTIP, w => w.obj(root).u32(x).u32(y).str(text)); }, 500);
  }, true);
  for (const type of ['mousedown', 'keydown', 'mouseleave']) win.addEventListener(type, hide, true);
  win.addEventListener('contextmenu', e => {
    if (!e.isTrusted) return;
    const t = e.target.nodeType === 1 ? e.target : e.target.parentElement || doc.documentElement;
    e.preventDefault();         /* the app shows it */
    const flags = (t.closest('a[href],area[href]') ? 1 : 0) | (t.localName === 'img' ? 2 : 0);
    setTimeout(() => { if (frame.win === win && !frame.gone) callApp(PAGE.CONTEXT_MENU, w => w.obj(rootOf(frame)).obj(e).u32(flags || (isTyped(t) ? 16 : 4))); });
  });
}

/* a controller: to the nearest thing that can be chosen in a direction (0 up, 1 down, 2 left, 3 right), or 4, A on it */
const CHOICES = 'a[href],area[href],button,input:not([type=hidden]),select,textarea,summary,[tabindex],[onclick],[contenteditable=true]';
function steer(root, action) {
  const all = [];
  const visit = (frame, dx, dy) => {
    if (!frame.win || !frame.win.document) return;
    for (const e of frame.win.document.querySelectorAll(CHOICES)) {
      const b = e.getBoundingClientRect();
      if (e === e.ownerDocument.body || e.disabled || b.width < 2 || b.height < 2 || !e.checkVisibility({ checkOpacity: true, checkVisibilityCSS: true })) continue;
      all.push([e, { l: b.left + dx, t: b.top + dy, r: b.right + dx, b: b.bottom + dy, x: (b.left + b.right) / 2 + dx, y: (b.top + b.bottom) / 2 + dy, w: b.width, h: b.height }]);
    }
    for (const child of new FrameList(frame.win).list) { const b = child.element.getBoundingClientRect(); visit(child, dx + b.left, dy + b.top); }
  };
  visit(root, 0, 0);
  const now = all.find(([e]) => e === steered) || all.find(([e]) => e === e.ownerDocument.activeElement);
  if (action === 4) {
    if (!now) return;
    if (isTyped(now[0])) now[0].focus(); else now[0].click();
    return;
  }
  const { innerWidth: W, innerHeight: H } = root.win, vertical = action < 2;
  let from = now ? now[1] : null;
  if (now && all.some(([e]) => e !== now[0] && now[0].contains(e))) { const t = Math.max(0, from.t); from = { ...from, t, b: t, y: t }; }     /* what is in it comes next */
  if (!from || from.b < 0 || from.t > H) from = { l: 0, r: W, t: 0, b: 0, x: W / 2, y: 0 };
  let best = null, least = Infinity;
  for (const [e, b] of all) {
    if (now && e.contains(now[0])) continue;      /* nor what is around it */
    const along = [from.t - b.b, b.t - from.b, from.l - b.r, b.l - from.r][action];
    const ahead = [b.y < from.y, b.y > from.y, b.x < from.x, b.x > from.x][action];
    if (!ahead || along < -Math.min(b.w, b.h) / 2) continue;
    const across = vertical ? Math.max(0, b.l - from.r, from.l - b.r) : Math.max(0, b.t - from.b, from.t - b.b);
    const middle = vertical ? Math.abs(b.x - from.x) : Math.abs(b.y - from.y);
    const cost = Math.max(0, along) + across * 3 + middle * 0.3;
    if (cost < least) { least = cost; best = e; }
  }
  if (best && least < (vertical ? H : W) * 2) {
    steered = best;
    best.focus({ focusVisible: true, preventScroll: true });
    best.scrollIntoView({ block: 'nearest', inline: 'nearest' });
    return;
  }
  const [x, y] = [[0, -0.6], [0, 0.6], [-0.6, 0], [0.6, 0]][action];
  root.win.scrollBy({ left: x * W, top: y * H, behavior: 'smooth' });
}
let steered = null;

/* ---- what the app asks for by name ---- */

/* All views are frames of this one page, as Electron gives the pictures of windows that a page opens to that page, in
 * its size: those that are shown are one below the other, and mshtml-main.js takes the picture apart */
let views = 0, viewsWere = '';
const viewFrames = [];
function placeViews() {
  let bottom = 0, right = 0;
  const shown = viewFrames.filter(f => (f.visible || f.wanted) && f.width > 0 && f.height > 0).sort((a, b) => (a.top < 0 ? Infinity : a.top) - (b.top < 0 ? Infinity : b.top) || a.viewId - b.viewId);
  for (const f of viewFrames) if (!shown.includes(f)) { f.top = -1; f.element.style.left = '-20000px'; f.element.style.top = '0'; }
  for (const f of shown) {
    if (f.top < bottom) f.top = bottom;
    f.element.style.left = '0';
    f.element.style.top = f.top + 'px';
    bottom = f.top + f.height;
    right = Math.max(right, f.width);
  }
  const now = [Math.max(1, right), Math.max(1, bottom), shown.map(f => [f.viewId, f.top, f.width, f.height])], text = JSON.stringify(now);
  if (text !== viewsWere) { viewsWere = text; ipcRenderer.send('views', ...now); }
}
/* of a frame set the frame in use is printed */
function printed(frame) {
  const doc = frame.win.document;
  if (!doc.body || doc.body.localName !== 'frameset') return doc;
  const inner = [...doc.querySelectorAll('frame')].map(e => frameByElement.get(e)).filter(f => f && f.win && f.win.document.documentElement);
  const area = f => f.element.offsetWidth * f.element.offsetHeight;
  const best = inner.find(f => f.element === doc.activeElement) || inner.sort((a, b) => area(b) - area(a))[0];
  return best ? printed(best) : doc;
}

/* the document as it is now, for a window where no script runs */
function printMarkup(doc) {
  const root = doc.documentElement.cloneNode(true), all = doc.documentElement.querySelectorAll('*'), copies = [...root.querySelectorAll('*')];
  copies.forEach((c, i) => {
    const e = all[i];
    switch (e.localName) {
    case 'script': case 'noscript': case 'base': c.remove(); break;
    case 'input':
      if (/^(checkbox|radio)$/.test(e.type)) c.toggleAttribute('checked', e.checked);
      else if (e.type !== 'file') c.setAttribute('value', e.value);
      break;
    case 'textarea': c.textContent = e.value; break;
    case 'option': c.toggleAttribute('selected', e.selected); break;
    case 'style': try { if (e.sheet) c.textContent = [...e.sheet.cssRules].map(r => r.cssText).join('\n'); } catch (x) {} break;
    case 'link': if (e.sheet && e.sheet.disabled) c.remove(); break;
    case 'iframe': {
      const inner = frameByElement.get(e);
      c.removeAttribute('src');
      try { if (inner && inner.win.document.documentElement) c.setAttribute('srcdoc', printMarkup(inner.win.document)); } catch (x) {}
      break;
    }
    case 'canvas': try { const img = doc.createElement('img'); img.src = e.toDataURL(); img.style.cssText = `width:${e.offsetWidth}px;height:${e.offsetHeight}px`; c.replaceWith(img); } catch (x) {} break;
    }
  });
  const base = document.createElement('base'), head = root.querySelector('head') || root;
  base.href = doc.baseURI;
  head.prepend(base);
  return (doc.doctype ? new XMLSerializer().serializeToString(doc.doctype) : '') + root.outerHTML;
}

const MODES = { modified: new WeakMap() };

const engine = {
  createView(_, width, height) {
    const element = document.createElement('iframe');
    element.style.cssText = `position:absolute;left:-20000px;top:0;border:0;width:${width}px;height:${height}px`;
    document.body.appendChild(element);
    const frame = new Frame(element, null);
    Object.assign(frame, { viewId: ++views, zoom: 1, width, height, visible: false, top: -1 });
    viewFrames.push(frame);
    prepareDocument(frame);
    return [views, frame];
  },
  /* the frame whose document loads a picture, style sheet...: Chromium counts what the first documents of frames load
   * as the root's, so it's the newest one that refers to the address */
  requestFrame(_, url) {
    const f = engine.frameOfRequest(url);
    return [f && docInfo(f.document).charset || '', f];
  },
  frameOfRequest(url) {
    for (const f of liveFrames) if (f.gone || !f.element.isConnected) liveFrames.delete(f);
    const live = [...liveFrames].filter(f => f.win && f.win.document);
    if (live.length < 2) return live[0] || null;
    live.reverse();
    const refers = f => {
      const doc = f.win.document;
      for (const e of doc.querySelectorAll('[src],link[href],[background],[data],[srcset],[poster],image'))
        for (const v of [e.currentSrc, e.src, e.href, e.background, e.data, e.poster])
          if (v && (v === url || v.baseVal === url || typeof v === 'string' && v.replace(/#.*/, '') === url)) return true;
      for (const sheet of doc.styleSheets) {
        if (sheet.href === url) return true;
        try { for (const r of sheet.cssRules) if (r.cssText.includes(url) || r.href && r.styleSheet && r.styleSheet.href === url) return true; } catch (e) {}
      }
      return false;
    };
    return live.find(refers) || live.find(f => f.busy) || live[0];
  },
  closeView(frame) {
    frame.gone = true;
    if (frame.closed) return;
    frame.closed = true;
    for (const e of [...plugins.keys()]) if (rootOf(docInfo(e.ownerDocument).frame) === frame) stopPlugin(e);
    if (frame.win) dropListeners(docInfo(frame.win.document));
    viewFrames.splice(viewFrames.indexOf(frame), 1);
    frame.element.remove();
    placeViews();
  },
  resizeView(frame, width, height) {
    frame.width = width;
    frame.height = height;
    frame.element.style.width = width + 'px';
    frame.element.style.height = height + 'px';
    if (frame.visible) placeViews();
  },
  /* the app wants the picture of now, of a view that isn't shown as well */
  snapshot(frame) {
    frame.wanted = true;
    placeViews();
    requestAnimationFrame(() => requestAnimationFrame(() => ipcRenderer.send('snapshot', frame.viewId)));
  },
  handlerDone(_, id) {
    const { e, act } = late.get(id) || {};
    late.delete(id);
    if (!e || stopped.has(e)) return;
    replaying = e.type;
    try { act(); } finally { replaying = ''; }
  },
  snapshotTaken(frame) { frame.wanted = false; placeViews(); },
  printMarkup(frame) {
    const doc = printed(frame);
    return [printMarkup(doc), doc.title, fromEngine(doc.URL)];
  },
  showView(frame, visible) { frame.visible = visible; placeViews(); },
  focusView(frame) {
    let win = window;
    for (let e = document.activeElement; e; e = win.document.activeElement) {
      if (e === frame.element) return;          /* it has it, or something in it */
      const inner = frameByElement.get(e);
      if (!inner || !inner.win) break;
      win = inner.win;
    }
    if (frame.win) frame.win.focus();
  },
  setZoom(frame, factor) { frame.zoom = factor; frame.element.style.zoom = factor; },
  steer,
  /* the size a control wants, for one the page gives none */
  pluginSize(e, width, height) {
    if (!e.offsetWidth && !e.hasAttribute('width')) e.animate({ width: [width + 'px', width + 'px'] }, { fill: 'both', duration: 0 });
    if (!e.offsetHeight && !e.hasAttribute('height')) e.animate({ height: [height + 'px', height + 'px'] }, { fill: 'both', duration: 0 });
  },
  frameOf,
  setBusy(frame, busy) { frame.busy = busy; if (!busy) checkLoaded(frame); },
  beforeUnload(frame) {
    const win = frame.win;
    if (win && docInfo(win.document).listeners.some(l => l.type === 'beforeunload'))
      win.dispatchEvent(new win.Event('beforeunload', { cancelable: true }));
    if (win) for (const child of new FrameList(win).list) engine.beforeUnload(child);
    return 1;
  },
  startDocument(frame, url, type, charset) {
    if (frame.gone) throw { nsresult: E_FAIL };
    renewDocument(frame);
    frame.busy = true;
    frame.loaded = false;
    frame.nativeLoaded = false;
    const win = frame.win, doc = win.document;
    doc.open();
    try { win.history.replaceState(null, '', toEngine(url)); } catch (e) { log(0, 'address', url, e.message); }
    const info = { xml: isXml(type), type, frame, parser: null, observed: false, first: true, listeners: [], url };
    docs.set(doc, info);
    prepareDocument(frame);
    const parser = info.parser = new Parser(frame, doc);
    parser.charset = charset ? charsetOf(charset) : null;
    if (/^text\//.test(type) && !/html|xml/.test(type) || /javascript|json/.test(type)) parser.text = '<html><head></head><body><pre>\n', parser.plain = true;
    else if (/^image\//.test(type) && !info.xml) parser.image = true;
  },
  data(frame, bytes) {
    const parser = docInfo(frame.win.document).parser;
    if (parser && !parser.image) parser.data(bytes);
  },
  endData(frame, status) {
    const parser = docInfo(frame.win.document).parser;
    if (parser) parser.end();
  },
  observe(doc, text, number, on) {
    const info = docInfo(doc);
    info.observed = on;
    if (on) mo.observe(doc, observeOptions);
  },
  listen(o, type, id, capture) {
    const target = windowOf(o), doc = target.document || target.ownerDocument || target, info = docInfo(doc);
    if (info.listeners.some(l => l.target === target && l.type === type && l.id === id && l.capture === capture)) { notHeard(id); return; }
    const fn = e => { if (e.type !== replaying && callApp(PAGE.EVENT, w => w.u32(id).obj(e)) === ANSWER_LATER) wentOn(e, lastAnswered); };
    target.addEventListener(type, fn, capture);
    info.listeners.push({ target, type, id, capture, fn });
  },
  unlisten(o, type, id, capture) {
    const target = windowOf(o);
    if (!target) return false;
    const doc = target.document || target.ownerDocument || target, info = docInfo(doc);
    const i = info.listeners.findIndex(l => l.target === target && l.type === type && l.id === id && l.capture === capture);
    if (i < 0) return false;
    target.removeEventListener(type, info.listeners[i].fn, capture);
    info.listeners.splice(i, 1);
    return true;
  },
  mediaListen(list, id) {
    const old = media.get(list);
    if (old) list.removeEventListener('change', old.fn);
    media.delete(list);
    if (id) {
      const fn = () => callApp(PAGE.MEDIA, w => w.u32(id).obj(list));
      list.addEventListener('change', fn);
      media.set(list, { id, fn });
    }
    return old ? old.id : 0;
  },
  groups(_, handles) {
    const out = new Uint8Array(handles.length * 2), to = new DataView(out.buffer), from = new DataView(handles.buffer), ids = new Map();
    for (let i = 0; i < handles.length; i += 4) {
      const node = objectOf(from.getUint32(i, true)), root = node.nodeType === 2 && node.ownerElement ? node.ownerElement.getRootNode() : node.getRootNode();
      let g = ids.get(root);
      if (!g) {
        const win = root.nodeType === 9 ? root.defaultView : null, frame = win && frames.get(win);
        ids.set(root, g = { id: ids.size, live: frame && !frame.gone && frame.win.document === root ? 1 : 0 });
      }
      to.setUint32(i * 2, g.id, true);
      to.setUint32(i * 2 + 4, g.live, true);
    }
    return out;
  },
  serialize(node) {
    const text = n => n.data.replace(/[&<>\u00a0]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '\u00a0': '&nbsp;' })[c]);
    switch (node.nodeType) {
    case 1: return node.outerHTML;
    case 3: return text(node);
    case 8: return `<!--${node.data}-->`;
    case 10: return new XMLSerializer().serializeToString(node);
    }
    return [...node.childNodes].map(n => engine.serialize(n)).join('');
  },
  parseFromString(win, text, type) {
    const xml = type !== 'text/html';
    let doc = new win.DOMParser().parseFromString(text, type);
    /* where Chromium puts its message into the document, the callers look for a document of its own */
    if (xml && doc.querySelector('parsererror[style^="display: block"] > h3'))
      doc = new win.DOMParser().parseFromString('<parsererror xmlns="http://www.mozilla.org/newlayout/xml/parsererror.xml"/>', 'text/xml');
    docInfo(doc).xml = xml;
    return doc;
  },
  baseURI(frame) { return fromEngine(frame.document.baseURI); },
  documentURI(win) { return fromEngine(win.document.URL); },
  /* an event of an XMLHttpRequest, which are the app's */
  requestEvent(win, type, progress, computable, loaded, total) {
    if (!progress) return new win.Event(type);
    const e = new win.ProgressEvent(type, { lengthComputable: computable, loaded });
    Object.defineProperty(e, 'total', { value: total });
    return e;
  },
  decodeText(win, bytes, charset, mime, last) {
    const name = sniffCharset(bytes) || charsetOf(charset) || isXml(mime) && metaCharset(bytes, true) || 'utf-8';
    return new TextDecoder(name).decode(bytes, { stream: !last });
  },
  responseDocument(win, bytes, charset, mime) {
    if (!isXml(mime)) return null;
    const doc = new win.DOMParser().parseFromString(engine.decodeText(win, bytes, charset, mime, true).replace(/^(<\?xml[^>]*?)\s+encoding\s*=\s*["'][^"']*["']/i, '$1'), 'text/xml');
    const info = docInfo(doc);
    info.xml = true;
    info.type = mime.replace(/;.*/, '').trim().toLowerCase();
    return doc;
  },
  formData(form, submitter) {
    const data = formEntries(form, submitter);
    return [fromEngine(data.action), data.body && charsOf(data.body)];
  },
  command(frame, name, value) { runCommand(frame, name, value); },
  commandState(frame, name) { return commandState(frame, name); },
  getModified(frame) { return (MODES.modified.get(frame.document) || 0) !== 0; },
  resetModified(frame) { MODES.modified.set(frame.document, 0); },
  addModified(frame, n) { MODES.modified.set(frame.document, (MODES.modified.get(frame.document) || 0) + n); },
  insertAtSelection(frame, element, replace) {
    const sel = frame.document.getSelection();
    if (!sel.rangeCount) { frame.document.body.appendChild(element); return; }
    const range = sel.getRangeAt(0);
    if (replace) range.deleteContents(); else range.collapse(false);
    range.insertNode(element);
    range.setStartAfter(element);
    range.collapse(true);
    sel.removeAllRanges();
    sel.addRange(range);
  },
  linkAroundSelection(frame, anchor) {
    const sel = frame.document.getSelection();
    if (!sel.rangeCount || sel.isCollapsed) return;
    const range = sel.getRangeAt(0);
    anchor.appendChild(range.extractContents());
    range.insertNode(anchor);
    sel.selectAllChildren(anchor);
  },
};
const media = new WeakMap();

/* ---- links and forms ---- */

function formEntries(form, submitter) {
  const win = form.ownerDocument.defaultView, get = (name, prop) => submitter && submitter.hasAttribute('form' + name) ? submitter['form' + prop] : form[name];
  let data;
  try { data = new win.FormData(form, submitter && submitter.type === 'submit' || submitter && submitter.type === 'image' ? submitter : undefined); } catch (e) { data = new win.FormData(form); }
  const action = form.hasAttribute('action') || submitter && submitter.hasAttribute('formaction') ? get('action', 'Action') : form.ownerDocument.URL;
  const method = String(get('method', 'Method')).toLowerCase(), enctype = String(get('enctype', 'Enctype')).toLowerCase();
  const charset = docInfo(form.ownerDocument).charset || 'windows-1252';
  if (method !== 'post') {
    const query = [...data].map(([n, v]) => `${escapeForm(n, charset)}=${escapeForm(typeof v === 'string' ? v : v.name, charset)}`).join('&');
    return { action: String(action).replace(/[?#].*$/, '') + '?' + query, body: null };
  }
  if (enctype === 'multipart/form-data') {
    const boundary = '---------------------------' + Math.random().toString().slice(2, 16), parts = [];
    const quote = s => s.replace(/\r\n|\r|\n/g, ' ').replace(/"/g, '\\"');
    for (const [n, v] of data) {
      parts.push(utf8(`--${boundary}\r\nContent-Disposition: form-data; name="${quote(n)}"`));
      if (typeof v === 'string') parts.push(utf8('\r\n\r\n'), encodeText(v.replace(/\r\n|\r|\n/g, '\r\n'), charset));
      else parts.push(utf8(`; filename="${quote(v.name)}"\r\nContent-Type: ${v.type || 'application/octet-stream'}\r\n\r\n`), readFile(v));
      parts.push(utf8('\r\n'));
    }
    parts.push(utf8(`--${boundary}--\r\n`));
    const body = concat(parts);
    return { action, body: concat([utf8(`Content-Type: multipart/form-data; boundary=${boundary}\r\nContent-Length: ${body.length}\r\n\r\n`), body]) };
  }
  if (enctype === 'text/plain') {
    const body = encodeText([...data].map(([n, v]) => `${n}=${typeof v === 'string' ? v : v.name}\r\n`).join(''), charset);
    return { action, body: concat([utf8(`Content-Type: text/plain\r\nContent-Length: ${body.length}\r\n\r\n`), body]) };
  }
  const body = utf8([...data].map(([n, v]) => `${escapeForm(n, charset)}=${escapeForm(typeof v === 'string' ? v : v.name, charset)}`).join('&'));
  return { action, body: concat([utf8(`Content-Type: application/x-www-form-urlencoded\r\nContent-Length: ${body.length}\r\n\r\n`), body]) };
}

const encoders = new Map();
/* text in an old character set; what it doesn't have becomes &#n; */
function encodeText(text, charset) {
  if (charset === 'utf-8' || charset.startsWith('utf-16')) return utf8(text);
  let map = encoders.get(charset);
  if (!map) {
    encoders.set(charset, map = new Map());
    const d = new TextDecoder(charset);
    for (let i = 0; i < 256; i++) { const c = d.decode(Uint8Array.of(i)); if (c.length === 1 && c !== '\ufffd') map.set(c, [i]); }
    if (/^(shift_jis|euc-jp|euc-kr|gbk|gb18030|big5)$/.test(charset))
      for (let i = 0x81; i < 0xff; i++) for (let j = 0x40; j < 0xff; j++) { const c = d.decode(Uint8Array.of(i, j)); if (c.length === 1 && c !== '\ufffd' && !map.has(c)) map.set(c, [i, j]); }
  }
  const out = [];
  for (const c of text) { const b = map.get(c); if (b) out.push(...b); else out.push(...utf8(`&#${c.codePointAt(0)};`)); }
  return Uint8Array.from(out);
}
function escapeForm(text, charset) {
  let out = '';
  for (const b of encodeText(text.replace(/\r\n|\r|\n/g, '\r\n'), charset)) {
    const c = String.fromCharCode(b);
    out += /[A-Za-z0-9*\-._]/.test(c) ? c : b === 32 ? '+' : '%' + (b < 16 ? '0' : '') + b.toString(16).toUpperCase();
  }
  return out;
}
/* one that the user chose for a field: nothing here can read any other */
function readFile(file) {
  const url = URL.createObjectURL(file), request = new XMLHttpRequest();
  try {
    request.open('GET', url, false);
    request.overrideMimeType('text/plain; charset=x-user-defined');
    request.send();
    return Uint8Array.from(request.responseText, c => c.charCodeAt(0));
  } catch (e) { log(1, 'upload', e.message); return NONE; } finally { URL.revokeObjectURL(url); }
}

/* Chromium wants to go to another page: the app does that */
function navigated(frame, e) {
  if (e.destination.sameDocument || e.navigationType === 'traverse') return;
  e.preventDefault();
  let url = e.destination.url, body = null;
  const source = e.sourceElement, form = source && (source.localName === 'form' ? source : source.form);
  if (e.formData && form) { const data = formEntries(form, source === form ? null : source); url = data.action; body = data.body; }
  callApp(PAGE.NAVIGATE, w => w.obj(frame).str(fromEngine(url)).str(null).bytes(body || NONE));
}

/* ---- editing commands ---- */

const COMMANDS = {
  cmd_bold: 'bold', cmd_italic: 'italic', cmd_underline: 'underline', cmd_fontFace: 'fontName', cmd_fontSize: 'fontSize', cmd_fontColor: 'foreColor',
  cmd_backgroundColor: 'hiliteColor', cmd_align: 'align', cmd_indent: 'indent', cmd_outdent: 'outdent', cmd_ol: 'insertOrderedList', cmd_ul: 'insertUnorderedList',
  cmd_insertHR: 'insertHorizontalRule', cmd_delete: 'forwardDelete', cmd_deleteCharForward: 'forwardDelete', cmd_deleteCharBackward: 'delete',
  cmd_deleteWordForward: 'deleteWordForward', cmd_cut: 'cut', cmd_copy: 'copy', cmd_paste: 'paste', cmd_undo: 'undo', cmd_redo: 'redo', cmd_selectAll: 'selectAll',
  cmd_paragraphState: 'formatBlock', cmd_insertLinkNoUI: 'createLink', cmd_removeLinks: 'unlink',
};
const MOVES = {
  cmd_charPrevious: ['move', 'backward', 'character'], cmd_charNext: ['move', 'forward', 'character'], cmd_selectCharPrevious: ['extend', 'backward', 'character'],
  cmd_selectCharNext: ['extend', 'forward', 'character'], cmd_wordPrevious: ['move', 'backward', 'word'], cmd_wordNext: ['move', 'forward', 'word'],
  cmd_selectWordPrevious: ['extend', 'backward', 'word'], cmd_selectWordNext: ['extend', 'forward', 'word'], cmd_linePrevious: ['move', 'backward', 'line'],
  cmd_lineNext: ['move', 'forward', 'line'], cmd_selectLinePrevious: ['extend', 'backward', 'line'], cmd_selectLineNext: ['extend', 'forward', 'line'],
  cmd_beginLine: ['move', 'backward', 'lineboundary'], cmd_endLine: ['move', 'forward', 'lineboundary'], cmd_selectBeginLine: ['extend', 'backward', 'lineboundary'],
  cmd_selectEndLine: ['extend', 'forward', 'lineboundary'], cmd_moveTop: ['move', 'backward', 'documentboundary'], cmd_moveBottom: ['move', 'forward', 'documentboundary'],
  cmd_selectTop: ['extend', 'backward', 'documentboundary'], cmd_selectBottom: ['extend', 'forward', 'documentboundary'],
  cmd_movePageUp: ['move', 'backward', 'line', 20], cmd_movePageDown: ['move', 'forward', 'line', 20], cmd_selectPageUp: ['extend', 'backward', 'line', 20], cmd_selectPageDown: ['extend', 'forward', 'line', 20],
};
const ALIGN = { left: 'justifyLeft', center: 'justifyCenter', right: 'justifyRight', justify: 'justifyFull' };

/* an editor has its caret at the start until it is placed */
function placeCaret(doc) {
  const sel = doc.designMode === 'on' && doc.body && doc.getSelection();
  if (sel && !sel.rangeCount) sel.collapse(doc.body, 0);
}

function runCommand(frame, name, value) {
  const doc = frame.document, move = MOVES[name];
  placeCaret(doc);
  if (move) {
    const sel = doc.getSelection();
    for (let i = 0; i < (move[3] || 1); i++) sel.modify(move[0], move[1], move[2]);
    return;
  }
  let command = COMMANDS[name];
  if (!command) { log(1, 'command', name); throw { nsresult: E_NOTIMPL }; }
  if (command === 'align') command = ALIGN[value] || 'justifyLeft', value = null;
  if (command === 'deleteWordForward') { doc.getSelection().modify('extend', 'forward', 'word'); command = 'delete'; }
  const design = doc.designMode, clip = command === 'cut' || command === 'copy' || command === 'paste';
  if (design !== 'on' && !clip) doc.designMode = 'on';
  doc.execCommand(command, false, value === null ? undefined : value);
  if (design !== 'on' && !clip) doc.designMode = design;
}

function commandState(frame, name) {
  const doc = frame.document, command = COMMANDS[name];
  if (command === 'align') {
    const on = Object.keys(ALIGN).find(k => doc.queryCommandState(ALIGN[k]));
    return ['true', '', '', on || 'left'];
  }
  if (!command) return ['false', '', '', ''];
  const state = v => v ? 'true' : 'false';
  return [state(doc.queryCommandEnabled(command)), state(doc.queryCommandState(command)), state(doc.queryCommandIndeterm(command)), String(doc.queryCommandValue(command)).replace(/^"(.*)"$/, '$1')];
}

/* ---- what isn't the same in the DOM as mshtml expects it ---- */

const fragmentScripts = node => { for (const s of node.getElementsByTagName ? node.getElementsByTagName('script') : node.querySelectorAll('script')) started.add(s); };

/* what IE took in style sheets before version 9: addresses without quotes may have any character */
const oldCss = (doc, css) => {
  const mode = docInfo(doc).mode;
  if (!css || !(mode < 9) || !/url\(/i.test(css)) return css;
  return css.replace(/url\(\s*(?!["'\s])((?:[^)\\]|\\[^])*)\)/gi, (all, url) => /[\s"'(\\]/.test(url) ?
    `url("${url.trim().replace(/[\n"\\]/g, c => c === '\n' ? '\\a ' : '\\' + c).replace(/\(/g, '%28')}")` : all);
};
const styleDoc = style => { const rule = style.parentRule, sheet = rule && rule.parentStyleSheet; return sheet && sheet.ownerNode ? sheet.ownerNode.ownerDocument : styleDocs.get(style); };
const styleDocs = new WeakMap();
const selector = s => s.includes(':-moz-any(') ? s.replaceAll(':-moz-any(', ':is(') : s;

/* Chromium changes addresses of kinds it doesn't know (res://C:/... loses a colon) */
/* Chromium keeps the old colour for links it had worked out the style of already: say it in the sheet as well */
function linkColors(doc) {
  const sheet = docInfo(doc).agentSheet, probe = document.body.appendChild(document.createElement('font'));
  const colour = v => { probe.color = v; return getComputedStyle(probe).color; };
  let css = AGENT_CSS;
  for (const [state, v] of [[':link', doc.linkColor], [':visited', doc.vlinkColor], [':link:active', doc.alinkColor]]) if (v) css += `:where(a${state},area${state}){color:${colour(v)}}`;
  probe.remove();
  if (sheet) sheet.replaceSync(css);
}
/* Chromium takes what follows ftp: and ws: for a host even without the slashes */
const PATHLESS = /^\s*(?:ftp|wss?):(?!\/)([^?#]*)/i;
/* A field's value was set: the caret stays at its start until the field gets the focus or a selection, where Chromium has it
   at the end. */
const freshFields = new WeakSet();
const isFresh = o => freshFields.has(o) && o.ownerDocument.activeElement !== o;
function setValue(o, v) {
  const fresh = isFresh(o) || o.ownerDocument.activeElement !== o && !touchedFields.has(o);
  o.value = v === null ? '' : v;
  if (fresh) freshFields.add(o);
}
const touchedFields = new WeakSet();
function select(o, start, end) {
  freshFields.delete(o); touchedFields.add(o);
  o.setSelectionRange(Math.max(0, start), Math.max(0, end));
}
const selectionStart = o => isFresh(o) ? 0 : o.selectionStart;
const selectionEnd = o => isFresh(o) ? 0 : o.selectionEnd;

const hrefOf = o => { const v = (o.getAttribute('href') || '').trim(); return FOREIGN.test(v) && !KNOWN.test(v) ? v : o.href; };

const addedAttrs = new WeakMap();

/* a picture's address was set: in the modes before IE 9 one that was loaded before says so at once */
function pictureSet(o) {
  const info = docInfo(o.ownerDocument);
  if (info.images && o.localName === 'img' && o.src && !o.complete && !o.isConnected) {
    /* one that isn't in the page delays its load event all the same */
    const win = o.ownerDocument.defaultView;
    const end = () => { if (info.detached.delete(o) && info.frame) win.setTimeout(() => { if (info.frame.document === o.ownerDocument) resourceSettled(info.frame, o); }); };  /* once its own handlers have run */
    if (!info.detached.has(o)) for (const type of ['load', 'error']) o.addEventListener(type, end, { once: true });
    info.detached.add(o);
  }
  if (!(info.mode < 9) || !info.images || !(o.localName === 'img' || o.localName === 'input' && o.type === 'image') || !info.images.has(o.src)) return;
  told.set(o, o.src);
  o.dispatchEvent(new o.ownerDocument.defaultView.Event('load'));
}

const overrides = {
  /* windows */
  'nsIDOMWindow.GetDocument': o => windowOf(o) && windowOf(o).document,
  'nsIDOMWindow.GetInnerWindow': o => windowOf(o),
  'nsIDOMWindow.GetFrames': o => new FrameList(windowOf(o)),
  'nsIDOMWindow.GetComputedStyle': (o, e, pseudo) => windowOf(o).getComputedStyle(e, pseudo || null),
  'nsIDOMWindow.GetPageXOffset': o => Math.round(windowOf(o).pageXOffset),
  'nsIDOMWindow.GetPageYOffset': o => Math.round(windowOf(o).pageYOffset),
  'nsIDOMWindowCollection.GetLength': o => o.length,
  'nsIDOMWindowCollection.Item': (o, i) => o.item(i),
  'nsIDOMWindowCollection.NamedItem': (o, n) => o.namedItem(n),
  /* documents */
  'nsIDOMDocument.GetDefaultView': o => o.defaultView ? frames.get(o.defaultView) || null : null,
  'nsIDOMDocument.GetContentType': o => docInfo(o).type || o.contentType,
  'nsIDOMDocument.GetCharacterSet': o => docInfo(o).charset || o.characterSet,
  'nsIDOMDocument.HasFocus': o => o.hasFocus(),
  'nsIDOMDocument.ImportNode': (o, node, deep) => o.importNode(node, deep),
  'nsIDOMDocument.CreateDocumentFragment': o => o.createDocumentFragment(),
  'nsIDOMDocument.CreateRange': o => o.createRange(),
  'nsIDOMHTMLDocument.GetSelection': o => o.getSelection(),
  'nsIDOMHTMLDocument.GetDomain': o => { const info = docInfo(o); if (info.domain) return info.domain; try { return new URL(o.URL).hostname; } catch (e) { return ''; } },
  'nsIDOMHTMLDocument.SetDomain': (o, v) => {
    const now = overrides['nsIDOMHTMLDocument.GetDomain'](o).toLowerCase(), to = v.toLowerCase();
    if (now !== to && !(now.endsWith('.' + to) && to.includes('.'))) throw new DOMException('not a part of the domain', 'SecurityError');
    docInfo(o).domain = to;
  },
  'nsIDOMHTMLDocument.Close': o => closeDocument(o),
  'nsIDOMHTMLDocument.Open': o => { openDocument(o); return o; },
  'nsIDOMHTMLDocument.Write': (o, text) => writeDocument(o, text),
  'nsIDOMHTMLDocument.Writeln': (o, text) => writeDocument(o, text + '\n'),
  'nsIDOMHTMLDocument.SetIECompatMode': (o, mode) => { docInfo(o).mode = mode; },
  'nsIDOMEvent.PreventDefault': e => { stopped.add(e); e.preventDefault(); },
  'nsIDOMHTMLDocument.SetDesignMode': (o, v) => { o.designMode = v; placeCaret(o); },
  'nsIDOMDOMImplementation.CreateHTMLDocument': (o, title) => o.createHTMLDocument(title === null ? undefined : title),
  /* nodes */
  QuerySelector: (o, s) => o.querySelector(selector(s)),
  QuerySelectorAll: (o, s) => o.querySelectorAll(selector(s)),
  'nsIDOMElementCSSInlineStyle.GetStyle': o => { const style = o.style; styleDocs.set(style, o.ownerDocument); return style; },
  'nsIDOMCSSStyleDeclaration.SetCssText': (o, css) => { const d = styleDoc(o); css = cssUrls(css); o.cssText = d ? oldCss(d, css) : css; },
  'nsIDOMCSSStyleDeclaration.SetProperty': (o, name, value, priority) => { const d = styleDoc(o); value = cssUrls(value); o.setProperty(name, d ? oldCss(d, value) : value, priority || ''); },
  'nsIDOMCSSStyleDeclaration.RemoveProperty': (o, name) => { const old = o.getPropertyValue(name); return o.removeProperty(name) || old; },
  'nsIDOMNode.HasChildNodes': o => o.hasChildNodes(),
  'nsIDOMNode.CloneNode': (o, deep) => {
    const copy = o.cloneNode(deep), a = o.localName === 'script' ? [o] : o.querySelectorAll ? o.querySelectorAll('script') : [];
    if (a.length) { const b = copy.localName === 'script' ? [copy] : copy.querySelectorAll('script'); for (let i = 0; i < b.length; i++) if (started.has(a[i])) started.add(b[i]); }
    return copy;
  },
  'nsIDOMElement.SetAttribute': (o, name, value) => {
    if (o.localName === 'object' && /^classid$/i.test(name) && o.isConnected) newPlugins.add(o);
    if (URL_ATTR.test(name) || /^href$/i.test(name) && /^link$/i.test(o.localName)) value = attrUrl(value);
    else if (/^style$/i.test(name)) value = cssUrls(value);
    if (!o.hasAttribute(name)) {
      let added = addedAttrs.get(o);
      if (!added) addedAttrs.set(o, added = []);
      const n = o.ownerDocument.contentType === 'text/html' ? name.toLowerCase() : name, i = added.indexOf(n);
      if (i >= 0) added.splice(i, 1);
      added.push(n);
    }
    o.setAttribute(name, value === null ? '' : value);
    if (/^src$/i.test(name)) pictureSet(o);
  },
  /* Gecko's order: what the parser saw backwards, then what was added later */
  'nsIDOMMozNamedAttrMap.Item': (o, i) => {
    if (i >= o.length) return null;
    const added = addedAttrs.get(o[0].ownerElement) || [], list = [...o];
    const later = added.map(n => list.find(a => a.name === n)).filter(a => a);
    return [...list.filter(a => !later.includes(a)).reverse(), ...later][i];
  },
  'nsIDOMDocument.CreateEvent': (o, type) => {
    try { return o.createEvent(type); } catch (e) {
      const c = o.defaultView && o.defaultView[type];
      if (typeof c !== 'function' || !(c.prototype instanceof o.defaultView.Event)) throw e;
      return new c('');
    }
  },
  'nsIDOMHTMLDocument.SetLinkColor': (o, v) => { o.linkColor = v; linkColors(o); },
  'nsIDOMHTMLDocument.SetVlinkColor': (o, v) => { o.vlinkColor = v; linkColors(o); },
  'nsIDOMHTMLDocument.SetAlinkColor': (o, v) => { o.alinkColor = v; linkColors(o); },
  'nsIDOMHTMLFormElement.GetAction': o => o.hasAttribute('action') ? o.action : '',
  'nsIDOMHTMLAnchorElement.GetHref': o => hrefOf(o),
  'nsIDOMHTMLAnchorElement.GetHost': o => PATHLESS.test(o.getAttribute('href')) ? '' : o.host,
  'nsIDOMHTMLAnchorElement.GetPathname': o => { const m = PATHLESS.exec(o.getAttribute('href')); return m ? m[1] : o.pathname; },
  'nsIDOMHTMLAreaElement.GetHref': o => hrefOf(o),
  /* without a look at it first Chromium leaves style="" behind */
  'nsIDOMElement.RemoveAttribute': (o, name) => { o.getAttribute(name); o.removeAttribute(name); },
  'nsIDOMElement.SetAttributeNode': (o, a) => { const old = o.getAttributeNode(a.name); o.setAttributeNode(a); return old; },
  'nsIDOMElement.HasAttributes': o => o.hasAttributes(),
  'nsIDOMElement.MozMatchesSelector': (o, s) => o.matches(selector(s)),
  'nsIDOMElement.GetScrollLeft': o => Math.round(o.scrollLeft),
  'nsIDOMElement.GetScrollTop': o => Math.round(o.scrollTop),
  'nsIDOMHTMLElement.SetInnerHTML': (o, html) => { o.innerHTML = html === null ? '' : oldTags(o.ownerDocument, htmlUrls(html)); fragmentScripts(o); },
  'nsIDOMHTMLElement.GetIsContentEditable': o => o.isContentEditable,
  'nsIDOMHTMLElement.ScrollIntoView': (o, top) => o.scrollIntoView(top),
  'nsIDOMRange.CreateContextualFragment': (o, html) => o.createContextualFragment(oldTags(o.startContainer.ownerDocument || o.startContainer, htmlUrls(html))),
  'nsIDOMHTMLStyleElement.GetDOMStyleSheet': o => o.sheet,
  'nsIDOMHTMLSelectElement.Add': (o, option, before) => o.add(option, before === undefined ? null : before),
  'nsIDOMHTMLSelectElement.select_Remove': (o, i) => o.remove(i),
  'nsIDOMHTMLInputElement.SetValue': (o, v) => setValue(o, v),
  'nsIDOMHTMLInputElement.GetSelectionStart': o => selectionStart(o),
  'nsIDOMHTMLInputElement.GetSelectionEnd': o => selectionEnd(o),
  'nsIDOMHTMLInputElement.SetSelectionStart': (o, v) => { v = Math.max(0, v); select(o, v, Math.max(v, selectionEnd(o))); },
  'nsIDOMHTMLInputElement.SetSelectionEnd': (o, v) => { v = Math.max(0, v); select(o, Math.min(v, selectionStart(o)), v); },
  'nsIDOMHTMLInputElement.SetSelectionRange': (o, start, end) => select(o, start, end),
  'nsIDOMHTMLTextAreaElement.SetValue': (o, v) => setValue(o, v),
  'nsIDOMHTMLTextAreaElement.GetSelectionStart': o => selectionStart(o),
  'nsIDOMHTMLTextAreaElement.GetSelectionEnd': o => selectionEnd(o),
  'nsIDOMHTMLTextAreaElement.SetSelectionStart': (o, v) => { v = Math.max(0, v); select(o, v, Math.max(v, selectionEnd(o))); },
  'nsIDOMHTMLTextAreaElement.SetSelectionEnd': (o, v) => { v = Math.max(0, v); select(o, Math.min(v, selectionStart(o)), v); },
  'nsIDOMHTMLTextAreaElement.SetSelectionRange': (o, start, end) => select(o, start, end),
  'nsIDOMHTMLInputElement.GetComplete': o => o.type === 'image' && !!o.src && settled.get(o) === o.src,
  'nsIDOMHTMLElement.GetSpellcheck': o => { for (let e = o; e; e = e.parentElement) { const v = e.getAttribute('spellcheck'); if (v !== null) return !/^false$/i.test(v); } return false; },
  'nsIDOMHTMLButtonElement.GetType': o => o.type,
  'nsIDOMHTMLImageElement.GetComplete': o => o.complete,
  /* events */
  'nsIDOMEvent.GetTarget': o => { const t = targets.get(o) || o.target; return t && t.window === t ? frames.get(t) || t : t; },
  'nsIDOMEvent.GetCurrentTarget': o => { const t = o.currentTarget; return t && t.window === t ? frames.get(t) || t : t; },
  'nsIDOMUIEvent.GetView': o => o.view ? frames.get(o.view) || null : null,
  'nsIDOMUIEvent.InitUIEvent': (o, type, bubbles, cancelable, view, detail) => o.initUIEvent(type, bubbles, cancelable, view && windowOf(view), detail),
  'nsIDOMMouseEvent.InitMouseEvent': (o, type, bubbles, cancelable, view, ...rest) => o.initMouseEvent(type, bubbles, cancelable, view && windowOf(view), ...rest),
  'nsIDOMProgressEvent.InitProgressEvent': (o, type, bubbles, cancelable, computable, loaded, total) => {
    o.initEvent(type, bubbles, cancelable);
    Object.defineProperties(o, { lengthComputable: { value: computable, configurable: true }, loaded: { value: loaded, configurable: true }, total: { value: total, configurable: true } });
  },
};

class FrameList {
  constructor(win) { this.win = win; }
  get list() { return [...this.win.document.querySelectorAll('iframe,frame')].map(e => frameByElement.get(e)).filter(Boolean); }
  get length() { return this.list.length; }
  item(i) { return this.list[i] || null; }
  namedItem(name) { return this.list.find(f => f.win.name === name || f.element.name === name || f.element.id === name) || null; }
}
Object.defineProperty(FrameList.prototype, Symbol.toStringTag, { value: 'FrameList' });

function openDocument(doc) {
  const info = docInfo(doc), url = doc.URL;
  if (info.parser && info.parser.nesting) return;      /* a script of the page itself */
  const listeners = info.listeners;
  doc.open();
  void url;
  info.listeners = [];
  if (listeners.length) callApp(PAGE.DROP_LISTENERS, w => { w.u32(listeners.length); for (const l of listeners) w.u32(l.id); });
  if (info.frame) prepareDocument(info.frame);
  if (info.observed) mo.observe(doc, observeOptions);
  info.first = true;
  info.parser = new Parser(info.frame, doc);
  info.parser.scripted = true;
  info.charset = 'utf-8';
  if (info.frame) { info.frame.loaded = false; info.frame.nativeLoaded = false; }
}
function writeDocument(doc, text) {
  const info = docInfo(doc);
  if (!info.parser || info.parser.closed) openDocument(doc);
  info.parser.write(text);
}
function closeDocument(doc) {
  const parser = docInfo(doc).parser;
  if (!parser || !parser.scripted || parser.closed) return;
  parser.text = parser.inner;
  parser.inner = '';
  parser.ended = true;
  parser.run();
}

window.addEventListener('error', e => log(1, 'error', e.message, e.error && e.error.stack));
window.addEventListener('DOMContentLoaded', () => {
  document.documentElement.style.overflow = 'hidden';
  document.body.style.margin = '0';
  /* always asks, as Electron's process sends no other until then */
  ipcRenderer.on('wake', () => {
    const list = ipcRenderer.sendSync('take');
    if (list.length) slow.push(...list);
    if (shared) kick();
    turn(true);
  });
  startWorker();
});
