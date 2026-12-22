'use strict';
/* Windows Phone's pages were written for Internet Explorer 10: what of it Chromium doesn't have. translate() puts a style
 * sheet's -ms- words into today's; page() runs in every document of a phone's web view before its own scripts, with
 * pointer events by their old names, @-ms-viewport, the prefixed styles for scripts, attachEvent ... */

function translate(css) {
  if (!css.includes('-ms-')) return css;
  const align = v => ({ start: 'flex-start', end: 'flex-end', justify: 'space-between', distribute: 'space-around' }[v.trim()] || v);
  const same = /^(transform|perspective|backface|transition|animation|user-select|hyphens|word-break|word-wrap|text-overflow|overflow-|column|writing-mode|flex-(?:direction|grow|shrink|basis|flow)$|flex$|scroll-snap|grid-(?:row|column)-align$)/;
  const property = (name, value) => {
    name = name.toLowerCase();
    switch (name) {
      case 'flex-align': return ['align-items', align(value)];
      case 'flex-pack': return ['justify-content', align(value)];
      case 'flex-item-align': return ['align-self', align(value)];
      case 'flex-line-pack': return ['align-content', align(value)];
      case 'flex-order': return ['order', value];
      case 'flex-positive': return ['flex-grow', value];
      case 'flex-negative': return ['flex-shrink', value];
      case 'flex-preferred-size': return ['flex-basis', value];
      case 'flex-wrap': return ['flex-wrap', value.replace(/\bnone\b/, 'nowrap')];
      case 'grid-columns': return ['grid-template-columns', value.replace(/\(([^()]*)\)\[(\d+)\]/g, 'repeat($2,$1)')];
      case 'grid-rows': return ['grid-template-rows', value.replace(/\(([^()]*)\)\[(\d+)\]/g, 'repeat($2,$1)')];
      case 'grid-column-align': return ['justify-self', value];
      case 'grid-row-align': return ['align-self', value];
      case 'touch-action': return ['touch-action', value.replace(/\bdouble-tap-zoom\b/g, '').trim() || 'none'];
      case 'text-size-adjust': return ['-webkit-text-size-adjust', value];
      case 'overflow-style': return ['scrollbar-width', /none/.test(value) ? 'none' : /auto|scrollbar/.test(value) ? 'auto' : 'thin'];
      case 'interpolation-mode': return ['image-rendering', /nearest/.test(value) ? 'pixelated' : 'auto'];
      case 'scroll-chaining': return ['overscroll-behavior', /none/.test(value) ? 'contain' : 'auto'];
    }
    return same.test(name) ? [name, value] : null;
  };
  /* comments and strings stay as they are */
  return css.split(/(\/\*[\s\S]*?(?:\*\/|$)|"(?:[^"\\]|\\[\s\S])*"|'(?:[^'\\]|\\[\s\S])*')/).map((part, i) => i & 1 ? part : part
    .replace(/@-ms-viewport\s*\{([^{}]*)\}/gi, (all, body) => `:root{${body.replace(/([\w-]+)\s*:/g, '--ms-viewport-$1:')}}`)
    .replace(/@-ms-keyframes\b/gi, '@keyframes')
    .replace(/(^|[;{\s])-ms-([\w-]+)(\s*):([^;{}]*)/g, (all, before, name, space, value) => { const p = property(name, value); return p ? `${before}${p[0]}${space}:${p[1]}` : all; })
    .replace(/(:\s*)-ms-(inline-)?flexbox\b/gi, '$1$2flex').replace(/(:\s*)-ms-(inline-)?grid\b/gi, '$1$2grid')
    .replace(/-ms-((?:repeating-)?(?:linear|radial)-gradient\()/gi, '-webkit-$1')
    .replace(/([:,\s])-ms-(transform|perspective|user-select)\b(?!\s*:)/gi, '$1$2')).join('');
}

function page(translate, scale) {
  const w = window, d = document, listen = EventTarget.prototype.addEventListener;
  const value = (o, name, v) => { try { Object.defineProperty(o, name, { value: v, configurable: true, writable: true }); } catch (e) {} };
  const getter = (o, name, get, set) => { try { Object.defineProperty(o, name, { get, set, configurable: true, enumerable: true }); } catch (e) {} };
  getter(Document.prototype, 'documentMode', () => 10);

  /* ---- pointer events: MSPointerDown ... for pointerdown ..., and neither those nor touch events, which IE 10 had not ---- */
  const kinds = { touch: 2, pen: 3, mouse: 4 };
  class MSPointerEvent extends MouseEvent {
    getCurrentPoint() { return { pointerId: this.pointerId, position: { x: this.clientX, y: this.clientY }, rawPosition: { x: this.clientX, y: this.clientY }, isInContact: this.buttons !== 0, timestamp: this.timeStamp * 1000 }; }
    getIntermediatePoints() { return []; }
  }
  for (const [name, v] of [['MSPOINTER_TYPE_TOUCH', 2], ['MSPOINTER_TYPE_PEN', 3], ['MSPOINTER_TYPE_MOUSE', 4]]) { value(MSPointerEvent, name, v); value(MSPointerEvent.prototype, name, v); }
  value(w, 'MSPointerEvent', MSPointerEvent);
  value(Navigator.prototype, 'msPointerEnabled', true);
  value(Navigator.prototype, 'msMaxTouchPoints', 10);
  value(Navigator.prototype, 'msManipulationViewsEnabled', true);
  const names = { pointerdown: 'MSPointerDown', pointermove: 'MSPointerMove', pointerup: 'MSPointerUp', pointercancel: 'MSPointerCancel', pointerover: 'MSPointerOver',
    pointerout: 'MSPointerOut', gotpointercapture: 'MSGotPointerCapture', lostpointercapture: 'MSLostPointerCapture', pointerenter: '', pointerleave: '', pointerrawupdate: '' };
  const hold = e => e.stopImmediatePropagation();
  for (const type of Object.keys(names)) listen.call(w, type, e => {
    if (!e.isTrusted) return;
    e.stopImmediatePropagation();
    if (!names[type]) return;
    const m = new MSPointerEvent(names[type], { bubbles: true, cancelable: e.cancelable, view: w, detail: e.detail, screenX: e.screenX, screenY: e.screenY, clientX: e.clientX, clientY: e.clientY,
      ctrlKey: e.ctrlKey, altKey: e.altKey, shiftKey: e.shiftKey, metaKey: e.metaKey, button: Math.max(0, e.button), buttons: e.buttons, relatedTarget: e.relatedTarget });
    for (const name of ['pointerId', 'width', 'height', 'pressure', 'tiltX', 'tiltY', 'isPrimary']) value(m, name, e[name]);
    value(m, 'rotation', e.twist); value(m, 'pointerType', kinds[e.pointerType] || 4); value(m, 'hwTimestamp', Math.round(e.timeStamp * 1000)); value(m, 'currentPoint', m.getCurrentPoint());
    if (!e.target.dispatchEvent(m)) e.preventDefault();
    gestures(m);
  }, { capture: true, passive: false });
  for (const type of ['touchstart', 'touchmove', 'touchend', 'touchcancel']) {
    listen.call(w, type, hold, { capture: true, passive: true });
    for (const o of [w, Document.prototype, HTMLElement.prototype, SVGElement.prototype]) try { delete o['on' + type]; } catch (e) {}
  }
  for (const name of ['TouchEvent', 'Touch', 'TouchList', 'PointerEvent']) try { delete w[name]; } catch (e) {}
  for (const o of [Navigator.prototype]) for (const name of ['maxTouchPoints']) try { delete o[name]; } catch (e) {}
  for (const type of Object.keys(names)) for (const o of [w, Document.prototype, HTMLElement.prototype, SVGElement.prototype]) try { delete o['on' + type]; } catch (e) {}
  const capture = Element.prototype.setPointerCapture, release = Element.prototype.releasePointerCapture;
  value(Element.prototype, 'msSetPointerCapture', function (id) { try { capture.call(this, id); } catch (e) {} });
  value(Element.prototype, 'msReleasePointerCapture', function (id) { try { release.call(this, id); } catch (e) {} });

  /* ---- MSGesture: a tap, a hold, and moving, pinching and turning with one finger or two ---- */
  const active = new Set();
  class MSGesture {
    constructor() { this.target = null; this.points = new Map(); this.begun = false; }
    addPointer(id) { this.points.set(id, null); active.add(this); }
    stop() { if (this.begun) this.tell('MSGestureEnd', {}); this.begun = false; this.points.clear(); clearTimeout(this.timer); active.delete(this); }
    middle() { const l = [...this.points.values()].filter(Boolean); const x = l.reduce((a, p) => a + p.x, 0) / l.length, y = l.reduce((a, p) => a + p.y, 0) / l.length;
      return { x, y, n: l.length, size: l.length > 1 ? Math.hypot(l[1].x - l[0].x, l[1].y - l[0].y) : 0, angle: l.length > 1 ? Math.atan2(l[1].y - l[0].y, l[1].x - l[0].x) : 0 }; }
    tell(type, more, detail) {
      if (!this.target) return;
      const at = this.last || { x: 0, y: 0 }, box = this.target.getBoundingClientRect ? this.target.getBoundingClientRect() : { left: 0, top: 0 };
      const e = new UIEvent(type, { bubbles: true, cancelable: true, view: w, detail: detail || 0 });
      for (const [name, v] of Object.entries({ gestureObject: this, clientX: at.x, clientY: at.y, screenX: at.x, screenY: at.y, offsetX: at.x - box.left, offsetY: at.y - box.top,
        translationX: 0, translationY: 0, scale: 1, rotation: 0, expansion: 0, velocityX: 0, velocityY: 0, velocityExpansion: 0, velocityAngular: 0, hwTimestamp: Math.round(performance.now() * 1000), ...more })) value(e, name, v);
      this.target.dispatchEvent(e);
    }
    pointer(e) {
      if (!this.points.has(e.pointerId)) return;
      const point = { x: e.clientX, y: e.clientY };
      if (this.points.get(e.pointerId) === null) {
        this.points.set(e.pointerId, point);
        if (this.points.size === 1) { this.first = point; this.held = false; this.timer = setTimeout(() => { if (this.points.size === 1 && !this.begun) { this.held = true; this.tell('MSGestureHold', {}, 1); } }, 700); }
        this.last = this.middle();
        if (e.type === 'MSPointerDown') return;
      }
      if (e.type === 'MSPointerMove') {
        const before = this.last;
        this.points.set(e.pointerId, point);
        const now = this.middle(), time = performance.now();
        if (!this.begun) {
          if (now.n < 2 && Math.hypot(point.x - this.first.x, point.y - this.first.y) < 8) return;
          this.begun = true;
          clearTimeout(this.timer);
          if (this.held) this.tell('MSGestureHold', {}, 4);
          this.tell('MSGestureStart', {});
          this.time = time;
        }
        const span = Math.max(1, time - this.time), pinch = before.n === now.n && before.size > 0 && now.size > 0;
        let turn = pinch ? now.angle - before.angle : 0;
        if (turn > Math.PI) turn -= 2 * Math.PI; else if (turn < -Math.PI) turn += 2 * Math.PI;
        this.time = time;
        this.last = now;
        const moved = before.n === now.n ? { translationX: now.x - before.x, translationY: now.y - before.y } : { translationX: 0, translationY: 0 };
        this.tell('MSGestureChange', { ...moved, scale: pinch ? now.size / before.size : 1, expansion: pinch ? now.size - before.size : 0, rotation: turn,
          velocityX: moved.translationX / span, velocityY: moved.translationY / span, velocityExpansion: pinch ? (now.size - before.size) / span : 0, velocityAngular: turn / span });
      } else if (/Up$|Cancel$/.test(e.type)) {
        this.points.delete(e.pointerId);
        clearTimeout(this.timer);
        if (this.points.size) { this.last = this.middle(); return; }
        active.delete(this);
        if (this.begun) { this.begun = false; this.tell('MSGestureEnd', {}); }
        else if (/Up$/.test(e.type)) { if (this.held) this.tell('MSGestureHold', {}, 2); else this.tell('MSGestureTap', {}, 1); }
      }
    }
  }
  function gestures(e) { for (const g of [...active]) g.pointer(e); }
  value(w, 'MSGesture', MSGesture);

  /* ---- events by their old names, and onmspointerdown ... ---- */
  const also = { transitionend: ['MSTransitionEnd', 'msTransitionEnd'], animationstart: ['MSAnimationStart'], animationiteration: ['MSAnimationIteration'], animationend: ['MSAnimationEnd'], visibilitychange: ['msvisibilitychange'] };
  for (const [type, list] of Object.entries(also)) listen.call(w, type, e => {
    if (!e.isTrusted) return;
    for (const name of list) {
      const m = new Event(name, { bubbles: true });
      for (const p of ['propertyName', 'animationName', 'elapsedTime']) if (p in e) value(m, p, e[p]);
      e.target.dispatchEvent(m);
    }
  }, true);
  const handlers = [...Object.values(names).filter(Boolean), 'MSGestureStart', 'MSGestureChange', 'MSGestureEnd', 'MSGestureTap', 'MSGestureHold'], given = new WeakMap();
  const setHandler = (o, type, f) => {
    let mine = given.get(o);
    if (!mine) given.set(o, mine = new Map());
    if (!mine.has(type)) listen.call(o, type, function (e) { const g = mine.get(type); if (typeof g === 'function' && g.call(this, e) === false) e.preventDefault(); });
    mine.set(type, f);
  };
  for (const type of handlers) for (const o of [w, Document.prototype, HTMLElement.prototype, SVGElement.prototype])
    getter(o, 'on' + type.toLowerCase(), function () { const mine = given.get(this || w); return (mine && mine.get(type)) || null; }, function (f) { setHandler(this || w, type, f); });
  value(EventTarget.prototype, 'attachEvent', function (name, f) {
    const type = String(name).replace(/^on/i, '');
    let list = given.get(f);
    if (!list) given.set(f, list = []);
    const own = e => { value(e, 'srcElement', e.target); if (f.call(w, e) === false) e.preventDefault(); };
    list.push([this, type, own]);
    listen.call(this || w, type, own);
    return true;
  });
  value(EventTarget.prototype, 'detachEvent', function (name, f) {
    const type = String(name).replace(/^on/i, ''), list = given.get(f) || [], i = list.findIndex(([o, t]) => o === this && t === type);
    if (i >= 0) { (this || w).removeEventListener(type, list[i][2]); list.splice(i, 1); }
  });
  value(w, 'setImmediate', (f, ...args) => setTimeout(() => f(...args), 0));
  value(w, 'clearImmediate', id => clearTimeout(id));
  value(w, 'msRequestAnimationFrame', f => requestAnimationFrame(f));
  value(w, 'msCancelRequestAnimationFrame', id => cancelAnimationFrame(id));
  value(w, 'msWriteProfilerMark', () => {});
  value(w, 'msClearImmediate', id => clearTimeout(id));
  value(w, 'msSetImmediate', (f, ...args) => setTimeout(() => f(...args), 0));
  value(w, 'MSCSSMatrix', w.WebKitCSSMatrix);
  value(w, 'msIndexedDB', w.indexedDB);
  getter(Document.prototype, 'msHidden', function () { return this.hidden; });
  getter(Document.prototype, 'msVisibilityState', function () { return this.visibilityState; });
  value(Element.prototype, 'msMatchesSelector', Element.prototype.matches);
  getter(HTMLElement.prototype, 'currentStyle', function () { return getComputedStyle(this); });

  /* ---- styles from scripts ---- */
  const style = CSSStyleDeclaration.prototype, camel = s => s.replace(/-(\w)/g, (all, c) => c.toUpperCase());
  const one = (name, v) => { const m = /^\s*([\w-]+)\s*:([\s\S]*)$/.exec(translate(`-ms-${name}:${v}`)); return m && !m[1].startsWith('-ms-') ? [m[1], m[2].trim()] : null; };
  for (const name of ['transform', 'transform-origin', 'transform-style', 'perspective', 'perspective-origin', 'backface-visibility', 'transition', 'transition-property', 'transition-duration',
    'transition-timing-function', 'transition-delay', 'animation', 'animation-name', 'animation-duration', 'animation-timing-function', 'animation-delay', 'animation-iteration-count', 'animation-direction',
    'animation-fill-mode', 'animation-play-state', 'user-select', 'touch-action', 'flex', 'flex-direction', 'flex-wrap', 'flex-align', 'flex-pack', 'flex-item-align', 'flex-line-pack', 'flex-order',
    'text-size-adjust', 'overflow-style', 'interpolation-mode', 'hyphens', 'scroll-chaining'])
    getter(style, camel(`ms-${name}`), function () { const p = one(name, ''); return this.getPropertyValue(p[0]); }, function (v) { const p = one(name, v === null ? '' : v); this.setProperty(p[0], p[1]); });
  const set = style.setProperty, get = style.getPropertyValue, text = Object.getOwnPropertyDescriptor(style, 'cssText');
  value(style, 'setProperty', function (name, v, how) { const p = /^-ms-/i.test(name) && one(name.slice(4), v); return p ? set.call(this, p[0], p[1], how || '') : set.call(this, name, translate(String(v)), how || ''); });
  value(style, 'getPropertyValue', function (name) { const p = /^-ms-/i.test(name) && one(name.slice(4), ''); return get.call(this, p ? p[0] : name); });
  getter(style, 'cssText', text.get, function (v) { text.set.call(this, translate(String(v))); });
  const display = Object.getOwnPropertyDescriptor(style, 'display');
  if (display && display.set) getter(style, 'display', display.get, function (v) { display.set.call(this, translate(`display:${v}`).slice(8)); });
  for (const name of ['insertRule', 'addRule', 'replaceSync', 'replace']) {
    const real = CSSStyleSheet.prototype[name];
    if (real) value(CSSStyleSheet.prototype, name, function (...args) { const r = real.apply(this, args.map(a => typeof a === 'string' ? translate(a) : a)); fit(); return r; });
  }
  getter(HTMLStyleElement.prototype, 'styleSheet', function () { const e = this; return { get cssText() { return e.textContent; }, set cssText(v) { e.textContent = v; } }; });

  /* ---- how wide the page wants to be: @-ms-viewport (as translate() left it), else its viewport tag, else 1024 pixels.
   * The view is `scale` times as many pixels wide as the phone says it is, which Chromium isn't told ---- */
  let fitted = '', soon = 0;
  function apply(o) {
    const width = Math.round(o.width === 'device' ? screen.width / (o.initial > 0 ? Math.min(1, o.initial) : 1) : o.width), parts = [`width=${Math.max(1, width)}`];
    for (const [name, v] of [['initial-scale', o.initial], ['minimum-scale', o.least], ['maximum-scale', o.most]]) if (v > 0) parts.push(`${name}=${Math.round(v * scale * 1000) / 1000}`);
    if (o.fixed) parts.push('user-scalable=no');
    const content = parts.join(',');
    if (content === fitted) return;
    fitted = content;
    const meta = d.createElement('meta');
    meta.name = 'viewport'; meta.content = content; meta.ours = true;
    d.head.appendChild(meta);
    meta.remove();
  }
  const pixels = v => /^\s*[\d.]+/.test(v || '') && parseFloat(v) > 0 ? parseFloat(v) : 'device';
  function fitNow() {
    soon = 0;
    if (!d.head || w !== w.top) return;
    const css = getComputedStyle(d.documentElement), of = name => get.call(css, `--ms-viewport-${name}`).trim(), ratio = v => v.endsWith('%') ? parseFloat(v) / 100 : parseFloat(v);
    const width = of('width') || of('max-width') || of('min-width');
    if (width) { apply({ width: width.endsWith('%') ? 'device' : pixels(width), fixed: of('user-zoom') === 'fixed', initial: ratio(of('zoom')), least: ratio(of('min-zoom')), most: ratio(of('max-zoom')) }); return; }
    const tags = [...d.head.querySelectorAll('meta'), ...(d.body ? d.body.querySelectorAll('meta') : [])], named = name => tags.filter(m => m.name.toLowerCase() === name).pop();
    const own = named('viewport');
    if (own) {
      const o = {};
      for (const part of own.content.split(/[\s,;]+(?=[a-z])/i)) { const [k, v] = part.split('='); o[k.trim().toLowerCase()] = (v || '').trim().toLowerCase(); }
      if (o.width || o['initial-scale']) {
        apply({ width: o.width ? pixels(o.width) : 'device', initial: parseFloat(o['initial-scale']), least: parseFloat(o['minimum-scale']), most: parseFloat(o['maximum-scale']), fixed: /^(no|0|fixed)$/.test(o['user-scalable'] || '') });
        return;
      }
    }
    const old = named('mobileoptimized');
    if (old && parseFloat(old.content) > 0) apply({ width: parseFloat(old.content) });
    else if (named('handheldfriendly')) apply({ width: 'device' });
    else if (d.body) apply({ width: 1024 });
  }
  function fit() { if (!soon) { soon = 1; queueMicrotask(fitNow); } }

  /* ---- what comes into the document with the page and later ---- */
  const inline = e => { const t = e.textContent; if (t.includes('-ms-')) { const n = translate(t); if (n !== t) e.textContent = n; } };
  function came(e) {
    if (e.nodeType === 3) { if (e.parentNode && e.parentNode.nodeName === 'STYLE') inline(e.parentNode); return; }
    if (e.nodeType !== 1) return;
    for (const x of e.firstElementChild ? [e, ...e.querySelectorAll('*')] : [e]) {
      if (x.nodeName === 'STYLE') inline(x);
      for (const a of x.attributes) attribute(x, a.name);
    }
  }
  function attribute(e, name) {
    const v = e.getAttribute(name);
    if (v === null) return;
    if (name === 'style') { if (v.includes('-ms-')) { const n = translate(v); if (n !== v) e.setAttribute('style', n); } }
    else if (/^onms/i.test(name)) { const type = handlers.find(h => 'on' + h.toLowerCase() === name.toLowerCase()); if (type) try { setHandler(e, type, new Function('event', v)); } catch (x) {} }
  }
  new MutationObserver(list => {
    let styles = false;
    for (const m of list) {
      if (m.type === 'attributes') { attribute(m.target, m.attributeName); if (m.target.nodeName === 'META') styles = true; continue; }
      for (const n of m.addedNodes) { if (n.ours) continue; came(n); if (/^(STYLE|META|LINK|BODY|#text)$/.test(n.nodeName) || n.firstElementChild) styles = true; }
    }
    if (styles) fit();
  }).observe(d, { childList: true, subtree: true, attributes: true, attributeFilter: ['style', 'content', ...handlers.map(h => 'on' + h.toLowerCase())] });
  listen.call(d, 'load', e => { if (e.target.nodeName === 'LINK') fit(); }, true);
  listen.call(d, 'DOMContentLoaded', fit);
  listen.call(w, 'load', fit);
  listen.call(w, 'resize', () => { fit(); });
}

module.exports = { translate, script: scale => `(${page})(${translate},${scale})` };
