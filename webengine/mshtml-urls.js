'use strict';
/* Addresses of Windows' own kinds (res:, mk:, its:, those of the app) have no parts to Chromium, so that nothing in a page could
 * be relative to them: pages have them as wine-url://<kind>.<what holds the page, in hex>/<path> */
const KNOWN = /^(https?|ftp|file|about|data|javascript|jscript|vbscript|blob|mailto|tel|wine-url):/i;
const FOREIGN = /^\s*[a-z][\w+.-]+:/i;
const hexOf = text => Array.from(new TextEncoder().encode(text), b => b.toString(16).padStart(2, '0')).join('');
const ofHex = hex => new TextDecoder().decode(Uint8Array.from(hex.replace(/\./g, '').match(/../g) || [], b => parseInt(b, 16)));
function toEngine(url) {
  if (KNOWN.test(url)) return url;
  let m = /^(mk|ms-its|its):(@msitstore:)?(.*?::)\/?(.*)$/i.exec(url);
  if (m) m = [m[1] + ':' + (m[2] || '') + m[3], '/', m[4]];
  else if ((m = /^(res:\/\/.*?\.[a-z]{2,4})(\/)(.*)$/i.exec(url) || /^([a-z][\w+.-]*:(?:\/\/+[^/?#]*)?)(\/?)(.*)$/i.exec(url))) m = [m[1], m[2], m[3]];
  else return url;
  /* y: there was no slash after the first part (for kind:path, there is none after the colon) */
  return `wine-url://${m[1] ? 'x' : 'y'}.${hexOf(m[0]).replace(/.{60}/g, '$&.').replace(/\.$/, '')}/${m[2]}`;
}
const OURS = /wine-url:\/\/([xy])\.([0-9a-f.]+)(?:\/([^\s"'<>)]*))?/gi;
const fromEngine = text => text.replace(OURS, (all, slash, hex, rest) => {
  const first = ofHex(hex);
  return first + (slash === 'x' || rest && !/^[?#]/.test(rest) && !first.endsWith(':') ? '/' : '') + (rest || '');
});

/* such an address in an attribute or a style sheet that Chromium is to load from */
const attrUrl = v => v && FOREIGN.test(v) && !KNOWN.test(v.trim()) ? toEngine(v.trim()) : v;
const cssUrls = css => css && css.includes(':') ? css.replace(/(url\(\s*|@import\s+)(["']?)([a-z][\w+.-]+:[^"')\s]+)\2/gi, (all, before, q, url) => KNOWN.test(url) ? all : before + q + toEngine(url) + q) : css;

module.exports = { KNOWN, FOREIGN, toEngine, fromEngine, attrUrl, cssUrls };
