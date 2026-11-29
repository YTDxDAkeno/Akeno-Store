// Akeno Gaming Hub - HTML5 runtime: the browser environment a game script sees, in JavaScript
// on top of the native `__ak` object (web_page.cpp). Included as a C++ raw string.
// SPDX-License-Identifier: GPL-3.0-or-later
R"__AKJS__(
(function () {
'use strict';
const ak = globalThis.__ak;
const g = globalThis;
g.window = g; g.self = g; g.top = g; g.parent = g; g.frames = g;

// ---- events -----------------------------------------------------------------------------------
class Event {
  constructor(type, init) {
    init = init || {};
    this.type = type; this.bubbles = !!init.bubbles; this.cancelable = !!init.cancelable;
    this.defaultPrevented = false; this.target = null; this.currentTarget = null;
    this.timeStamp = ak.now(); this._stop = false;
  }
  preventDefault() { this.defaultPrevented = true; }
  stopPropagation() { this._stop = true; }
  stopImmediatePropagation() { this._stop = true; this._stopNow = true; }
}
class EventTarget {
  addEventListener(type, fn, opts) {
    if (!fn) return;
    const l = (this._listeners ||= {});
    (l[type] ||= []);
    if (!l[type].some(e => e.fn === fn)) l[type].push({ fn, once: !!(opts && opts.once) });
  }
  removeEventListener(type, fn) {
    const l = this._listeners && this._listeners[type];
    if (l) { const i = l.findIndex(e => e.fn === fn); if (i >= 0) l.splice(i, 1); }
  }
  dispatchEvent(ev) {
    if (!ev.target) ev.target = this;
    ev.currentTarget = this;
    const l = this._listeners && this._listeners[ev.type];
    if (l) for (const e of l.slice()) {
      if (e.once) this.removeEventListener(ev.type, e.fn);
      try { typeof e.fn === 'function' ? e.fn.call(this, ev) : e.fn.handleEvent(ev); } catch (x) { reportError(x); }
      if (ev._stopNow) break;
    }
    const h = this['on' + ev.type];
    if (typeof h === 'function') { try { h.call(this, ev); } catch (x) { reportError(x); } }
    if (ev.bubbles && !ev._stop && this.parentNode) this.parentNode.dispatchEvent(ev);
    else if (ev.bubbles && !ev._stop && this === g.document) g.dispatchEvent(ev);
    return !ev.defaultPrevented;
  }
}
function reportError(x) { ak.log(2, (x && x.stack) ? String(x) + '\n' + x.stack : String(x)); }
g.reportError = reportError;
Object.setPrototypeOf(g, EventTarget.prototype);
class KeyboardEvent extends Event { constructor(t, i) { super(t, i); Object.assign(this, { key: '', code: '', keyCode: 0, which: 0, repeat: false, shiftKey: false, ctrlKey: false, altKey: false, metaKey: false }, i || {}); this.which = this.keyCode; } }
class MouseEvent extends Event { constructor(t, i) { super(t, i); Object.assign(this, { clientX: 0, clientY: 0, pageX: 0, pageY: 0, offsetX: 0, offsetY: 0, screenX: 0, screenY: 0, button: 0, buttons: 0, movementX: 0, movementY: 0 }, i || {}); } }
class PointerEvent extends MouseEvent { constructor(t, i) { super(t, i); this.pointerId = 1; this.pointerType = 'mouse'; this.isPrimary = true; } }
class WheelEvent extends MouseEvent { constructor(t, i) { super(t, i); this.deltaY = (i && i.deltaY) || 0; this.deltaX = 0; this.deltaMode = 0; } }
class TouchEvent extends Event { constructor(t, i) { super(t, i); this.touches = []; this.changedTouches = []; } }
class GamepadEvent extends Event { constructor(t, i) { super(t, i); this.gamepad = i && i.gamepad; } }
class CustomEvent extends Event { constructor(t, i) { super(t, i); this.detail = i && i.detail; } }
Object.assign(g, { Event, EventTarget, KeyboardEvent, MouseEvent, PointerEvent, WheelEvent, TouchEvent, GamepadEvent, CustomEvent, UIEvent: Event, FocusEvent: Event, ProgressEvent: Event });

// ---- DOM (just enough of it: games touch the canvas, the body and a few elements) --------------
class CSSStyle { setProperty(k, v) { this[k] = v; } getPropertyValue(k) { return this[k] || ''; } removeProperty(k) { delete this[k]; } }
class ClassList { constructor() { this._s = new Set(); } add(...c) { c.forEach(x => this._s.add(x)); } remove(...c) { c.forEach(x => this._s.delete(x)); } contains(c) { return this._s.has(c); } toggle(c) { if (this._s.has(c)) { this._s.delete(c); return false; } this._s.add(c); return true; } }
class Node extends EventTarget {
  constructor() { super(); this.childNodes = []; this.parentNode = null; }
  get children() { return this.childNodes.filter(n => n instanceof Element); }
  get firstChild() { return this.childNodes[0] || null; }
  get lastChild() { return this.childNodes[this.childNodes.length - 1] || null; }
  get parentElement() { return this.parentNode instanceof Element ? this.parentNode : null; }
  get isConnected() { let n = this; while (n) { if (n === g.document) return true; n = n.parentNode; } return false; }
  appendChild(c) { if (c.parentNode) c.parentNode.removeChild(c); this.childNodes.push(c); c.parentNode = this; displayChanged(); return c; }
  append(...cs) { for (const c of cs) this.appendChild(typeof c === 'string' ? g.document.createTextNode(c) : c); }
  prepend(...cs) { for (const c of cs.reverse()) this.insertBefore(c, this.firstChild); }
  insertBefore(c, ref) { if (c.parentNode) c.parentNode.removeChild(c); const i = ref ? this.childNodes.indexOf(ref) : -1; if (i < 0) this.childNodes.push(c); else this.childNodes.splice(i, 0, c); c.parentNode = this; displayChanged(); return c; }
  removeChild(c) { const i = this.childNodes.indexOf(c); if (i >= 0) this.childNodes.splice(i, 1); c.parentNode = null; displayChanged(); return c; }
  remove() { if (this.parentNode) this.parentNode.removeChild(this); }
  replaceChild(n, o) { this.insertBefore(n, o); this.removeChild(o); return o; }
  contains(n) { while (n) { if (n === this) return true; n = n.parentNode; } return false; }
  get textContent() { return this._text || this.childNodes.map(c => c.textContent).join(''); }
  set textContent(v) { this.childNodes = []; this._text = String(v); }
  *_walk() { for (const c of this.childNodes) { yield c; yield* c._walk(); } }
}
class Text extends Node { constructor(t) { super(); this._text = t; this.nodeType = 3; } }
function matches(el, sel) {
  sel = sel.trim();
  if (sel.includes(',')) return sel.split(',').some(s => matches(el, s));
  const parts = sel.split(/\s+/); sel = parts[parts.length - 1];
  const m = /^([a-zA-Z0-9-]*|\*)((?:[#.][\w-]+|\[[^\]]+\])*)$/.exec(sel);
  if (!m) return false;
  if (m[1] && m[1] !== '*' && el.tagName !== m[1].toUpperCase()) return false;
  for (const t of (m[2].match(/[#.][\w-]+|\[[^\]]+\]/g) || [])) {
    if (t[0] === '#' && el.id !== t.slice(1)) return false;
    if (t[0] === '.' && !el.classList.contains(t.slice(1))) return false;
    if (t[0] === '[') { const [k, v] = t.slice(1, -1).split('='); const a = el.getAttribute(k); if (a == null || (v !== undefined && a !== v.replace(/["']/g, ''))) return false; }
  }
  return true;
}
class Element extends Node {
  constructor(tag) { super(); this.tagName = tag.toUpperCase(); this.nodeName = this.tagName; this.nodeType = 1; this.style = new CSSStyle(); this.classList = new ClassList(); this._attrs = {}; this.dataset = {}; }
  get id() { return this._attrs.id || ''; } set id(v) { this._attrs.id = String(v); }
  get className() { return [...this.classList._s].join(' '); } set className(v) { this.classList = new ClassList(); String(v).split(/\s+/).filter(Boolean).forEach(c => this.classList.add(c)); }
  setAttribute(k, v) { v = String(v); this._attrs[k] = v; if (k === 'class') this.className = v; else if (k === 'width' || k === 'height' || k === 'src') this[k] = v; else if (k === 'style') this.style.cssText = v; }
  getAttribute(k) { return k in this._attrs ? this._attrs[k] : null; }
  hasAttribute(k) { return k in this._attrs; }
  removeAttribute(k) { delete this._attrs[k]; }
  get innerHTML() { return this._html || ''; } set innerHTML(v) { this._html = String(v); this.childNodes = []; }
  get innerText() { return this.textContent; } set innerText(v) { this.textContent = v; }
  querySelector(s) { for (const n of this._walk()) if (n instanceof Element && matches(n, s)) return n; return null; }
  querySelectorAll(s) { const r = []; for (const n of this._walk()) if (n instanceof Element && matches(n, s)) r.push(n); return r; }
  getElementsByTagName(t) { return this.querySelectorAll(t); }
  getElementsByClassName(c) { return this.querySelectorAll('.' + c); }
  matches(s) { return matches(this, s); }
  closest(s) { let n = this; while (n instanceof Element) { if (matches(n, s)) return n; n = n.parentNode; } return null; }
  getBoundingClientRect() { const w = this.width || this.clientWidth, h = this.height || this.clientHeight; return { x: 0, y: 0, left: 0, top: 0, right: w, bottom: h, width: w, height: h }; }
  get clientWidth() { return this.width !== undefined ? +this.width : g.innerWidth; } get clientHeight() { return this.height !== undefined ? +this.height : g.innerHeight; }
  get offsetWidth() { return this.clientWidth; } get offsetHeight() { return this.clientHeight; }
  get offsetLeft() { return 0; } get offsetTop() { return 0; } get offsetParent() { return this.parentNode; }
  get scrollWidth() { return this.clientWidth; } get scrollHeight() { return this.clientHeight; }
  focus() { g.document.activeElement = this; } blur() {} click() { this.dispatchEvent(new MouseEvent('click', { bubbles: true })); }
  requestFullscreen() { return Promise.resolve(); } webkitRequestFullscreen() {} mozRequestFullScreen() {}
  requestPointerLock() {} releasePointerCapture() {} setPointerCapture() {} scrollIntoView() {}
  animate() { return { finished: Promise.resolve(), cancel() {} }; }
  attachShadow() { return this; }
  insertAdjacentHTML() {} insertAdjacentElement(p, e) { this.appendChild(e); return e; }
  cloneNode() { const e = g.document.createElement(this.tagName); Object.assign(e._attrs, this._attrs); return e; }
}
g.Node = Node; g.Element = Element; g.HTMLElement = Element; g.Text = Text;

// canvas
const contexts = new WeakMap();
// Surfaces of canvases and images the game dropped go back to Akeno.
const surfaceReg = new FinalizationRegistry((sid) => ak.freeSurface(sid));
class HTMLCanvasElement extends Element {
  constructor() { super('canvas'); this._w = 300; this._h = 150; this.__sid = ak.newSurface(300, 150); surfaceReg.register(this, this.__sid); }
  get width() { return this._w; } set width(v) { v = Math.max(0, v | 0); this._w = v; ak.resizeSurface(this.__sid, v, this._h); const c = contexts.get(this); if (c && c._reset) c._reset(); displayChanged(); }
  get height() { return this._h; } set height(v) { v = Math.max(0, v | 0); this._h = v; ak.resizeSurface(this.__sid, this._w, v); const c = contexts.get(this); if (c && c._reset) c._reset(); displayChanged(); }
  getContext(type) {
    if (type === '2d') {
      let c = contexts.get(this);
      if (!c) { c = ak.newContext2D(this.__sid); c.canvas = this; contexts.set(this, c); }
      return c;
    }
    if (type === 'webgl' || type === 'webgl2' || type === 'experimental-webgl') {
      if (!ak.webgl) { ak.log(1, 'WebGL ist in dieser Akeno-Version noch nicht verfügbar (getContext("' + type + '") → null)'); return null; }
      return ak.webgl(this, type);
    }
    return null;
  }
  toDataURL() { return 'data:,'; }
  toBlob(cb) { setTimeout(() => cb(new Blob([])), 0); }
  captureStream() { return {}; }
  transferControlToOffscreen() { return this; }
}
g.HTMLCanvasElement = HTMLCanvasElement;
g.OffscreenCanvas = class OffscreenCanvas extends HTMLCanvasElement { constructor(w, h) { super(); this.width = w; this.height = h; } };

// images
class HTMLImageElement extends Element {
  constructor(w, h) { super('img'); this._src = ''; this.complete = false; this.naturalWidth = 0; this.naturalHeight = 0; this.width = w || 0; this.height = h || 0; this.crossOrigin = null; this.decoding = 'auto'; }
  get src() { return this._src; }
  set src(v) {
    this._src = String(v); this.complete = false;
    const url = this._src;
    setTimeout(() => {
      const info = ak.loadImage(resolveUrl(url));
      if (!info) { this.complete = true; this.dispatchEvent(new Event('error')); return; }
      if (this.__sid !== undefined) { surfaceReg.unregister(this); ak.freeSurface(this.__sid); } this.__sid = info[0]; surfaceReg.register(this, info[0], this); this.naturalWidth = info[1]; this.naturalHeight = info[2];
      if (!this.width) this.width = info[1]; if (!this.height) this.height = info[2];
      this.complete = true;
      this.dispatchEvent(new Event('load'));
    }, 0);
  }
  decode() { return new Promise((ok, no) => { if (this.complete && this.__sid !== undefined) ok(); else { this.addEventListener('load', () => ok(), { once: true }); this.addEventListener('error', () => no(new Error('decode')), { once: true }); } }); }
}
g.HTMLImageElement = HTMLImageElement; g.Image = HTMLImageElement;
g.ImageBitmap = HTMLImageElement;
g.createImageBitmap = (src) => Promise.resolve(src);

class ImageData { constructor(a, b, c) { if (a instanceof Uint8ClampedArray) { this.data = a; this.width = b; this.height = c || (a.length / 4 / b); } else { this.width = a; this.height = b; this.data = new Uint8ClampedArray(a * b * 4); } } }
g.ImageData = ImageData;
g.CanvasRenderingContext2D = ak.Context2DProto;

// audio element
class HTMLMediaElement extends Element {
  constructor(tag, src) { super(tag); this._voice = -1; this._clip = -1; this.paused = true; this.loop = false; this._volume = 1; this.muted = false; this.autoplay = false; this.preload = 'auto'; this.readyState = 0; this.duration = NaN; this._time = 0; this.playbackRate = 1; if (src) this.src = src; }
  get src() { return this._src || ''; }
  set src(v) { this._src = String(v); this._clip = ak.audioLoad ? ak.audioLoad(resolveUrl(this._src)) : -1; this.readyState = this._clip >= 0 ? 4 : 0; this.duration = this._clip >= 0 ? ak.audioDuration(this._clip) : NaN; setTimeout(() => { this.dispatchEvent(new Event(this._clip >= 0 ? 'canplaythrough' : 'error')); if (this._clip >= 0) { this.dispatchEvent(new Event('loadeddata')); this.dispatchEvent(new Event('canplay')); } }, 0); }
  get volume() { return this._volume; } set volume(v) { this._volume = +v; if (this._voice >= 0) ak.audioVolume(this._voice, this.muted ? 0 : this._volume); }
  get currentTime() { return this._voice >= 0 ? ak.audioTime(this._voice) : this._time; } set currentTime(v) { this._time = +v; if (this._voice >= 0) { ak.audioStop(this._voice); this._voice = -1; if (!this.paused) this._start(); } }
  _start() { if (this._clip < 0) return; this._voice = ak.audioPlay(this._clip, this.loop, this.muted ? 0 : this._volume, this._time); media.add(this); }
  play() { if (!this.paused && this._voice >= 0) return Promise.resolve(); this.paused = false; this._start(); this.dispatchEvent(new Event('play')); this.dispatchEvent(new Event('playing')); return this._clip >= 0 ? Promise.resolve() : Promise.reject(new Error('NotSupportedError')); }
  pause() { if (this._voice >= 0) { this._time = ak.audioTime(this._voice); ak.audioStop(this._voice); this._voice = -1; } this.paused = true; this.dispatchEvent(new Event('pause')); }
  load() {} canPlayType(t) { return /ogg|wav|wave/.test(t) ? 'probably' : ''; }
}
const media = new Set();
function pollMedia() {
  for (const m of media) {
    if (m._voice >= 0 && !ak.audioPlaying(m._voice)) { m._voice = -1; m._time = 0; m.paused = true; media.delete(m); m.dispatchEvent(new Event('ended')); }
    else if (m._voice < 0) media.delete(m);
  }
}
class HTMLAudioElement extends HTMLMediaElement { constructor(src) { super('audio', src); } }
g.HTMLMediaElement = HTMLMediaElement; g.HTMLAudioElement = HTMLAudioElement; g.Audio = HTMLAudioElement;
g.HTMLVideoElement = class HTMLVideoElement extends HTMLMediaElement { constructor() { super('video'); this.videoWidth = 0; this.videoHeight = 0; } canPlayType() { return ''; } };

// Web Audio, the parts sound libraries (Howler, Phaser, Construct) use for one-shot and looped sounds.
class AudioParam { constructor(v) { this.value = v; this.defaultValue = v; } setValueAtTime(v) { this.value = v; return this; } linearRampToValueAtTime(v) { this.value = v; return this; } exponentialRampToValueAtTime(v) { this.value = v; return this; } setTargetAtTime(v) { this.value = v; return this; } cancelScheduledValues() { return this; } }
class AudioNode extends EventTarget { constructor(ctx) { super(); this.context = ctx; this._out = null; } connect(n) { this._out = n; return n; } disconnect() { this._out = null; } _gain() { let v = 1, n = this._out, k = 0; while (n && k++ < 16) { if (n.gain) v *= n.gain.value; n = n._out; } return v; } }
class GainNode extends AudioNode { constructor(c) { super(c); this.gain = new AudioParam(1); } }
class AudioBuffer { constructor(clip, dur) { this._clip = clip; this.duration = dur; this.sampleRate = 48000; this.numberOfChannels = 2; this.length = Math.round(dur * 48000); } getChannelData() { return new Float32Array(this.length); } }
class AudioBufferSourceNode extends AudioNode {
  constructor(c) { super(c); this.buffer = null; this.loop = false; this.playbackRate = new AudioParam(1); this.detune = new AudioParam(0); this._voice = -1; this.loopStart = 0; this.loopEnd = 0; }
  start(when, offset) { if (!this.buffer || this.buffer._clip < 0) return; this._voice = ak.audioPlay(this.buffer._clip, this.loop, this._gain(), offset || 0); sources.add(this); }
  stop() { if (this._voice >= 0) ak.audioStop(this._voice); this._voice = -1; }
}
const sources = new Set();
function pollSources() {
  for (const s of sources) {
    if (s._voice >= 0 && !ak.audioPlaying(s._voice)) { s._voice = -1; sources.delete(s); s.dispatchEvent(new Event('ended')); }
    else if (s._voice >= 0) ak.audioVolume(s._voice, s._gain());
    else sources.delete(s);
  }
}
class AudioContext extends EventTarget {
  constructor() { super(); this.state = 'running'; this.sampleRate = 48000; this.destination = new GainNode(this); this._t0 = ak.now(); this.listener = { setPosition() {}, setOrientation() {} }; }
  get currentTime() { return (ak.now() - this._t0) / 1000; }
  createGain() { return new GainNode(this); }
  createBufferSource() { return new AudioBufferSourceNode(this); }
  createBuffer(ch, len, rate) { return new AudioBuffer(-1, len / rate); }
  createDynamicsCompressor() { return new GainNode(this); } createBiquadFilter() { const n = new GainNode(this); n.frequency = new AudioParam(0); n.Q = new AudioParam(0); return n; }
  createPanner() { const n = new GainNode(this); n.setPosition = () => {}; return n; } createStereoPanner() { const n = new GainNode(this); n.pan = new AudioParam(0); return n; }
  createAnalyser() { const n = new GainNode(this); n.getByteFrequencyData = () => {}; n.frequencyBinCount = 0; return n; }
  createOscillator() { const n = new AudioBufferSourceNode(this); n.frequency = new AudioParam(440); return n; }
  createMediaElementSource(el) { return new GainNode(this); }
  decodeAudioData(data, ok, no) {
    return new Promise((resolve, reject) => {
      const clip = ak.audioDecode ? ak.audioDecode(data) : -1;
      if (clip < 0) { const e = new Error('EncodingError: Akeno kann dieses Tonformat nicht dekodieren'); if (no) no(e); reject(e); return; }
      const b = new AudioBuffer(clip, ak.audioDuration(clip)); if (ok) ok(b); resolve(b);
    });
  }
  resume() { this.state = 'running'; return Promise.resolve(); } suspend() { return Promise.resolve(); } close() { return Promise.resolve(); }
}
g.AudioContext = AudioContext; g.webkitAudioContext = AudioContext; g.AudioNode = AudioNode; g.GainNode = GainNode; g.AudioBuffer = AudioBuffer;

class Document extends Node {
  constructor() {
    super(); this.nodeType = 9; this.readyState = 'loading'; this.visibilityState = 'visible'; this.hidden = false;
    this.documentElement = new Element('html'); this.appendChild(this.documentElement);
    this.head = new Element('head'); this.body = new Element('body');
    this.documentElement.appendChild(this.head); this.documentElement.appendChild(this.body);
    this.activeElement = this.body; this.title = ''; this.cookie = ''; this.fullscreenElement = null; this.pointerLockElement = null;
    this.fonts = { ready: Promise.resolve(), load: () => Promise.resolve([]), add() {}, check: () => true };
  }
  createElement(tag) {
    tag = String(tag).toLowerCase();
    if (tag === 'canvas') return new HTMLCanvasElement();
    if (tag === 'img') return new HTMLImageElement();
    if (tag === 'audio') return new HTMLAudioElement();
    if (tag === 'video') return new g.HTMLVideoElement();
    if (tag === 'script') { const s = new Element('script'); Object.defineProperty(s, 'src', { set(v) { this._src = v; setTimeout(() => { const ok = ak.runScript(resolveUrl(v)); this.dispatchEvent(new Event(ok ? 'load' : 'error')); }, 0); }, get() { return this._src || ''; } }); return s; }
    return new Element(tag);
  }
  createElementNS(ns, tag) { return this.createElement(tag); }
  createTextNode(t) { return new Text(String(t)); }
  createDocumentFragment() { return new Element('fragment'); }
  createEvent() { const e = new Event(''); e.initEvent = (t) => { e.type = t; }; return e; }
  getElementById(id) { for (const n of this._walk()) if (n instanceof Element && n.id === id) return n; return null; }
  querySelector(s) { return Element.prototype.querySelector.call(this, s); }
  querySelectorAll(s) { return Element.prototype.querySelectorAll.call(this, s); }
  getElementsByTagName(t) { return this.querySelectorAll(t); }
  getElementsByClassName(c) { return this.querySelectorAll('.' + c); }
  hasFocus() { return true; }
  exitFullscreen() { return Promise.resolve(); } exitPointerLock() {}
}
g.Document = Document; g.HTMLDocument = Document;
const document = g.document = new Document();

// Which canvas the player sees: the largest connected one.
let displayDirty = true;
function displayChanged() { displayDirty = true; }
function pickDisplay() {
  if (!displayDirty) return; displayDirty = false;
  let best = null, area = -1;
  for (const n of document._walk()) if (n instanceof HTMLCanvasElement && n.style.display !== 'none') { const a = n._w * n._h; if (a > area) { area = a; best = n; } }
  ak.setDisplay(best ? best.__sid : -1);
}

// ---- URLs and the location (the page's origin is the game folder) ------------------------------
const origin = 'http://akeno.game';
let base = ak.baseDir; // folder of the entry page, relative to the game root, "" or "www/"
function resolveUrl(url) {
  url = String(url);
  if (url.startsWith('data:') || url.startsWith('blob:')) return url;
  if (url.startsWith(origin + '/')) return decodeURIComponent(url.slice(origin.length + 1).split(/[?#]/)[0]);
  if (/^[a-z][a-z0-9+.-]*:/i.test(url) || url.startsWith('//')) return '';
  url = url.split(/[?#]/)[0];
  const parts = (url.startsWith('/') ? url.slice(1) : base + url).split('/');
  const out = [];
  for (const p of parts) { if (p === '..') out.pop(); else if (p !== '.' && p !== '') out.push(p); }
  try { return decodeURIComponent(out.join('/')); } catch (e) { return out.join('/'); }
}
g.__akResolve = resolveUrl;
const location = { href: origin + '/' + ak.entry, protocol: 'http:', host: 'akeno.game', hostname: 'akeno.game', port: '', pathname: '/' + ak.entry, search: '', hash: '', origin,
  reload() { ak.reload(); }, assign() {}, replace() {}, toString() { return this.href; } };
Object.defineProperty(g, 'location', { get: () => location, set: () => {} });
document.location = location; document.URL = location.href; document.baseURI = origin + '/' + base; document.referrer = ''; document.domain = 'akeno.game';
g.history = { length: 1, state: null, pushState() {}, replaceState() {}, back() {}, forward() {}, go() {} };
g.URL = class URL {
  constructor(u, b) { u = String(u); if (!/^[a-z]+:/i.test(u)) u = (b ? String(b).replace(/[^/]*$/, '') : origin + '/' + base) + u; this.href = u; const m = /^([a-z]+:)\/\/([^/?#]*)([^?#]*)(\?[^#]*)?(#.*)?$/i.exec(u) || []; this.protocol = m[1] || ''; this.host = this.hostname = m[2] || ''; this.pathname = m[3] || ''; this.search = m[4] || ''; this.hash = m[5] || ''; this.origin = this.protocol + '//' + this.host; this.port = ''; this.searchParams = new URLSearchParams(this.search); }
  toString() { return this.href; }
  static createObjectURL(blob) { const id = 'blob:' + origin + '/' + (++blobCount); blobs.set(id, blob); return id; }
  static revokeObjectURL(id) { blobs.delete(id); }
};
const blobs = new Map(); let blobCount = 0;
g.__akBlobBytes = (u) => { const b = blobs.get(u); return b ? b._buf : null; };
g.URLSearchParams = class URLSearchParams { constructor(s) { this._p = []; String(s || '').replace(/^\?/, '').split('&').filter(Boolean).forEach(kv => { const [k, v] = kv.split('='); this._p.push([decodeURIComponent(k), decodeURIComponent(v || '')]); }); } get(k) { const e = this._p.find(p => p[0] === k); return e ? e[1] : null; } has(k) { return this._p.some(p => p[0] === k); } set(k, v) { this._p = this._p.filter(p => p[0] !== k); this._p.push([k, String(v)]); } append(k, v) { this._p.push([k, String(v)]); } getAll(k) { return this._p.filter(p => p[0] === k).map(p => p[1]); } toString() { return this._p.map(p => encodeURIComponent(p[0]) + '=' + encodeURIComponent(p[1])).join('&'); } forEach(f) { this._p.forEach(p => f(p[1], p[0])); } };

class Blob { constructor(parts, opts) { this.type = (opts && opts.type) || ''; let s = ''; this._buf = null; const bufs = []; for (const p of parts || []) { if (p instanceof ArrayBuffer) bufs.push(new Uint8Array(p)); else if (ArrayBuffer.isView(p)) bufs.push(new Uint8Array(p.buffer, p.byteOffset, p.byteLength)); else if (p instanceof Blob) bufs.push(new Uint8Array(p._buf)); else bufs.push(new Uint8Array(ak.utf8(String(p)))); } let n = 0; bufs.forEach(b => n += b.length); const out = new Uint8Array(n); n = 0; bufs.forEach(b => { out.set(b, n); n += b.length; }); this._buf = out.buffer; this.size = out.length; }
  arrayBuffer() { return Promise.resolve(this._buf.slice(0)); } text() { return Promise.resolve(ak.fromUtf8(this._buf)); } slice(a, b) { const x = new Blob([]); x._buf = this._buf.slice(a, b); x.size = x._buf.byteLength; return x; } }
g.Blob = Blob; g.File = class File extends Blob { constructor(p, n, o) { super(p, o); this.name = n; } };
g.FileReader = class FileReader extends EventTarget { readAsArrayBuffer(b) { setTimeout(() => { this.result = b._buf.slice(0); this.dispatchEvent(new Event('load')); this.dispatchEvent(new Event('loadend')); }, 0); } readAsText(b) { setTimeout(() => { this.result = ak.fromUtf8(b._buf); this.dispatchEvent(new Event('load')); this.dispatchEvent(new Event('loadend')); }, 0); } readAsDataURL(b) { setTimeout(() => { this.result = 'data:' + b.type + ';base64,' + ak.base64(b._buf); this.dispatchEvent(new Event('load')); this.dispatchEvent(new Event('loadend')); }, 0); } };
g.TextEncoder = class TextEncoder { get encoding() { return 'utf-8'; } encode(s) { return new Uint8Array(ak.utf8(String(s === undefined ? '' : s))); } };
g.TextDecoder = class TextDecoder { constructor(e) { this.encoding = e || 'utf-8'; } decode(b) { if (!b) return ''; if (ArrayBuffer.isView(b)) b = b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength); return ak.fromUtf8(b); } };
g.atob = (s) => ak.atob(String(s)); g.btoa = (s) => ak.btoa(String(s));

// ---- files: XHR and fetch read the game folder; other origins are refused (offline) ----------
function readUrl(url, binary) {
  if (url.startsWith('blob:')) { const b = blobs.get(url); if (!b) return null; return binary ? b._buf.slice(0) : ak.fromUtf8(b._buf); }
  if (url.startsWith('data:')) { const i = url.indexOf(','); const meta = url.slice(5, i); const body = url.slice(i + 1); const buf = meta.endsWith(';base64') ? ak.atobBuffer(body) : ak.utf8(decodeURIComponent(body)); return binary ? buf : ak.fromUtf8(buf); }
  if (!url) return null;
  return binary ? ak.readBinary(url) : ak.readText(url);
}
class XMLHttpRequest extends EventTarget {
  constructor() { super(); this.readyState = 0; this.status = 0; this.statusText = ''; this.response = null; this.responseText = ''; this.responseType = ''; this.timeout = 0; this.withCredentials = false; this.upload = new EventTarget(); this._headers = {}; }
  open(method, url) { this._method = String(method).toUpperCase(); this._url = String(url); this.readyState = 1; }
  setRequestHeader() {} overrideMimeType(t) { this._mime = t; } getResponseHeader(k) { return /content-type/i.test(k) ? (this._type || null) : null; } getAllResponseHeaders() { return this._type ? 'content-type: ' + this._type + '\r\n' : ''; } abort() { this._aborted = true; }
  send() {
    setTimeout(() => {
      if (this._aborted) return;
      const path = resolveUrl(this._url);
      const binary = this.responseType === 'arraybuffer' || this.responseType === 'blob';
      const data = this._method === 'GET' || this._method === 'HEAD' ? readUrl(path, binary) : null;
      this.readyState = 4;
      if (data === null) { if (!path) { ak.log(1, 'XHR nach außen blockiert (offline): ' + this._url); this.status = 0; this.dispatchEvent(new Event('readystatechange')); this.dispatchEvent(new Event('error')); this.dispatchEvent(new Event('loadend')); return; } this.status = 404; this.statusText = 'Not Found'; this.responseText = ''; this.response = binary ? null : ''; }
      else {
        this.status = 200; this.statusText = 'OK'; this._type = ak.mime(path);
        if (this.responseType === 'arraybuffer') this.response = data;
        else if (this.responseType === 'blob') this.response = new Blob([data], { type: this._type });
        else if (this.responseType === 'json') { try { this.response = JSON.parse(data); } catch (e) { this.response = null; } }
        else { this.responseText = data; this.response = data; }
      }
      this.dispatchEvent(new Event('readystatechange'));
      const p = new Event('progress'); p.loaded = p.total = data ? (data.byteLength || data.length) : 0; p.lengthComputable = true; this.dispatchEvent(p);
      this.dispatchEvent(new Event('load')); this.dispatchEvent(new Event('loadend'));
    }, 0);
  }
}
XMLHttpRequest.UNSENT = 0; XMLHttpRequest.OPENED = 1; XMLHttpRequest.DONE = 4;
g.XMLHttpRequest = XMLHttpRequest;
class Headers { constructor(h) { this._h = {}; if (h) for (const k in h) this._h[k.toLowerCase()] = h[k]; } get(k) { return this._h[k.toLowerCase()] || null; } has(k) { return k.toLowerCase() in this._h; } set(k, v) { this._h[k.toLowerCase()] = v; } forEach(f) { for (const k in this._h) f(this._h[k], k); } }
class Response {
  constructor(buf, status, url, type) { this._buf = buf; this.status = status; this.ok = status >= 200 && status < 300; this.url = url; this.statusText = this.ok ? 'OK' : 'Not Found'; this.headers = new Headers({ 'content-type': type || '' }); this.body = null; this.bodyUsed = false; }
  arrayBuffer() { return Promise.resolve(this._buf ? this._buf.slice(0) : new ArrayBuffer(0)); }
  text() { return Promise.resolve(this._buf ? ak.fromUtf8(this._buf) : ''); }
  json() { return this.text().then(JSON.parse); }
  blob() { return Promise.resolve(new Blob([this._buf || new ArrayBuffer(0)], { type: this.headers.get('content-type') })); }
  clone() { return new Response(this._buf, this.status, this.url, this.headers.get('content-type')); }
}
g.Headers = Headers; g.Response = Response; g.Request = class Request { constructor(u, o) { this.url = String(u); Object.assign(this, o || {}); } };
g.fetch = function (input, opts) {
  const url = typeof input === 'string' ? input : (input && input.url) || String(input);
  return new Promise((ok, no) => setTimeout(() => {
    const path = resolveUrl(url);
    if (!path) { ak.log(1, 'fetch nach außen blockiert (offline): ' + url); no(new TypeError('Failed to fetch')); return; }
    const buf = readUrl(path, true);
    ok(new Response(buf, buf === null ? 404 : 200, url, ak.mime(path)));
  }, 0));
};
g.WebAssembly && (function () {
  const W = g.WebAssembly;
  if (!W.instantiateStreaming) W.instantiateStreaming = (r, imp) => Promise.resolve(r).then(x => x.arrayBuffer()).then(b => W.instantiate(b, imp));
})();

// WebSocket: online games need the host they name; this stage of the runtime has no network.
g.WebSocket = class WebSocket extends EventTarget {
  constructor(url) { super(); this.url = String(url); this.readyState = 0; this.binaryType = 'blob'; this.protocol = ''; this.bufferedAmount = 0;
    ak.log(1, 'WebSocket noch nicht verfügbar: ' + this.url);
    setTimeout(() => { this.readyState = 3; this.dispatchEvent(new Event('error')); const c = new Event('close'); c.code = 1006; c.reason = ''; c.wasClean = false; this.dispatchEvent(c); }, 0); }
  send() {} close() { this.readyState = 3; }
};
g.WebSocket.CONNECTING = 0; g.WebSocket.OPEN = 1; g.WebSocket.CLOSING = 2; g.WebSocket.CLOSED = 3;

// ---- storage: <saves>/webdata/localStorage.json ---------------------------------------------------
let store = {};
try { store = JSON.parse(ak.storageLoad() || '{}') || {}; } catch (e) { store = {}; }
let storeDirty = false, storeSaved = 0;
function flushStore(force) { if (storeDirty && (force || ak.now() - storeSaved > 1000)) { ak.storageSave(JSON.stringify(store)); storeDirty = false; storeSaved = ak.now(); } }
const storageApi = {
  getItem(k) { k = String(k); return Object.prototype.hasOwnProperty.call(store, k) ? store[k] : null; },
  setItem(k, v) { store[String(k)] = String(v); storeDirty = true; },
  removeItem(k) { delete store[String(k)]; storeDirty = true; },
  clear() { store = {}; storeDirty = true; },
  key(i) { return Object.keys(store)[i] ?? null; },
  get length() { return Object.keys(store).length; },
};
g.localStorage = new Proxy(storageApi, {
  get(t, k) { if (k in t) return typeof t[k] === 'function' ? t[k].bind(t) : t[k]; return typeof k === 'string' ? t.getItem(k) ?? undefined : undefined; },
  set(t, k, v) { t.setItem(k, v); return true; },
  deleteProperty(t, k) { t.removeItem(k); return true; },
  has(t, k) { return k in t || Object.prototype.hasOwnProperty.call(store, k); },
  ownKeys() { return Object.keys(store); },
  getOwnPropertyDescriptor(t, k) { return Object.prototype.hasOwnProperty.call(store, k) ? { value: store[k], enumerable: true, configurable: true, writable: true } : undefined; },
});
const session = {};
g.sessionStorage = { getItem: k => session[k] ?? null, setItem: (k, v) => { session[k] = String(v); }, removeItem: k => { delete session[k]; }, clear: () => { for (const k in session) delete session[k]; }, key: i => Object.keys(session)[i] ?? null, get length() { return Object.keys(session).length; } };
g.__akFlushStorage = () => flushStore(true);

// ---- navigator, screen, gamepads -----------------------------------------------------------------
let gamepadUsed = false;
const pads = [null, null, null, null];
const navigator = g.navigator = {
  userAgent: 'Mozilla/5.0 (PlayStation 5) AkenoGamingHub/1 (HTML5 runtime; QuickJS)', appName: 'Netscape', appVersion: '5.0', platform: 'PlayStation 5', vendor: 'Akeno',
  language: 'de-DE', languages: ['de-DE', 'de', 'en'], onLine: false, cookieEnabled: false, hardwareConcurrency: 1, maxTouchPoints: 0, deviceMemory: 4,
  getGamepads() { gamepadUsed = true; return pads.slice(); },
  vibrate() { return false; }, sendBeacon() { return false; },
  mediaDevices: { getUserMedia: () => Promise.reject(new Error('NotAllowedError')) },
  permissions: { query: () => Promise.resolve({ state: 'denied' }) },
  serviceWorker: undefined, clipboard: { writeText: () => Promise.resolve(), readText: () => Promise.resolve('') },
  userActivation: { hasBeenActive: true, isActive: true },
};
g.screen = { width: ak.viewWidth, height: ak.viewHeight, availWidth: ak.viewWidth, availHeight: ak.viewHeight, colorDepth: 24, pixelDepth: 24, orientation: { type: 'landscape-primary', angle: 0, lock: () => Promise.resolve(), addEventListener() {} } };
g.innerWidth = ak.viewWidth; g.innerHeight = ak.viewHeight; g.outerWidth = ak.viewWidth; g.outerHeight = ak.viewHeight;
g.devicePixelRatio = 1; g.scrollX = g.scrollY = g.pageXOffset = g.pageYOffset = 0;
g.scrollTo = () => {}; g.scroll = () => {}; g.focus = () => {}; g.blur = () => {}; g.print = () => {};
g.getComputedStyle = (el) => el && el.style ? el.style : new CSSStyle();
g.matchMedia = (q) => ({ matches: /landscape|hover|pointer:\s*fine/.test(q), media: q, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {} });
g.alert = (m) => ak.log(0, 'alert: ' + m);
g.confirm = (m) => { ak.log(0, 'confirm: ' + m); return true; };
g.prompt = (m, d) => { ak.log(0, 'prompt: ' + m); return d === undefined ? '' : d; };
g.open = () => null;
g.close = () => ak.exit();
g.postMessage = (data) => setTimeout(() => { const e = new Event('message'); e.data = data; e.origin = origin; e.source = g; g.dispatchEvent(e); }, 0);
g.MessageChannel = class MessageChannel { constructor() { const a = new EventTarget(), b = new EventTarget(); a.postMessage = (d) => setTimeout(() => { const e = new Event('message'); e.data = d; b.dispatchEvent(e); }, 0); b.postMessage = (d) => setTimeout(() => { const e = new Event('message'); e.data = d; a.dispatchEvent(e); }, 0); a.start = b.start = () => {}; this.port1 = a; this.port2 = b; } };
g.ResizeObserver = class ResizeObserver { observe() {} unobserve() {} disconnect() {} };
g.MutationObserver = class MutationObserver { observe() {} disconnect() {} takeRecords() { return []; } };
g.IntersectionObserver = class IntersectionObserver { observe() {} unobserve() {} disconnect() {} };
g.Worker = undefined; // not available: libraries fall back to the main thread
g.indexedDB = undefined; // not yet: libraries (localforage) fall back to localStorage
g.performance = { now: () => ak.now(), timeOrigin: Date.now() - ak.now(), mark() {}, measure() {}, getEntriesByName: () => [], memory: undefined };
g.queueMicrotask = (f) => Promise.resolve().then(f);
g.structuredClone = (v) => JSON.parse(JSON.stringify(v));
g.console = { log: (...a) => ak.log(0, a.map(fmt).join(' ')), info: (...a) => ak.log(0, a.map(fmt).join(' ')), debug: (...a) => ak.log(0, a.map(fmt).join(' ')),
  warn: (...a) => ak.log(1, a.map(fmt).join(' ')), error: (...a) => ak.log(2, a.map(fmt).join(' ')), trace() {}, assert(c, ...a) { if (!c) ak.log(2, 'Assertion: ' + a.map(fmt).join(' ')); },
  group() {}, groupCollapsed() {}, groupEnd() {}, time() {}, timeEnd() {}, table: (t) => ak.log(0, fmt(t)), dir: (o) => ak.log(0, fmt(o)), count() {} };
function fmt(v) { if (typeof v === 'string') return v; if (v instanceof Error) return v.stack ? v + '\n' + v.stack : String(v); try { return JSON.stringify(v); } catch (e) { return String(v); } }

// ---- timers and frames -----------------------------------------------------------------------
let timerId = 0;
const timers = new Map();
g.setTimeout = (fn, ms, ...args) => { const id = ++timerId; timers.set(id, { fn, args, at: ak.now() + Math.max(0, +ms || 0), every: 0 }); return id; };
g.setInterval = (fn, ms, ...args) => { const id = ++timerId; const every = Math.max(1, +ms || 0); timers.set(id, { fn, args, at: ak.now() + every, every }); return id; };
g.clearTimeout = g.clearInterval = (id) => { timers.delete(id); };
g.setImmediate = (fn, ...a) => g.setTimeout(fn, 0, ...a);
let frameId = 0;
let frames = new Map();
g.requestAnimationFrame = (fn) => { const id = ++frameId; frames.set(id, fn); return id; };
g.cancelAnimationFrame = (id) => { frames.delete(id); };
g.webkitRequestAnimationFrame = g.requestAnimationFrame; g.mozRequestAnimationFrame = g.requestAnimationFrame;
g.requestIdleCallback = (fn) => g.setTimeout(() => fn({ didTimeout: false, timeRemaining: () => 8 }), 1);
g.cancelIdleCallback = g.clearTimeout;

function runTimers(now) {
  // at most one pass: timers added while running wait for the next frame
  const due = [];
  for (const [id, t] of timers) if (t.at <= now) due.push([id, t]);
  due.sort((a, b) => a[1].at - b[1].at || a[0] - b[0]);
  for (const [id, t] of due) {
    if (!timers.has(id)) continue;
    if (t.every) t.at = Math.max(t.at + t.every, now); else timers.delete(id);
    try { typeof t.fn === 'function' ? t.fn(...t.args) : (0, eval)(String(t.fn)); } catch (x) { reportError(x); }
  }
}
g.__akFrame = function (now) {
  runTimers(now);
  pollMedia(); pollSources();
  const list = frames; frames = new Map();
  for (const fn of list.values()) { try { fn(now); } catch (x) { reportError(x); } }
  pickDisplay();
  flushStore(false);
  return frames.size + timers.size;
};

// ---- input from Akeno ------------------------------------------------------------------------------
const keyCodes = { ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40, Enter: 13, Escape: 27, Space: 32, Tab: 9, Backspace: 8,
  ShiftLeft: 16, ShiftRight: 16, ControlLeft: 17, ControlRight: 17, AltLeft: 18, AltRight: 18, PageUp: 33, PageDown: 34, End: 35, Home: 36, Insert: 45, Delete: 46 };
function keyCodeFor(code) { if (code in keyCodes) return keyCodes[code]; let m = /^Key([A-Z])$/.exec(code); if (m) return m[1].charCodeAt(0); m = /^Digit(\d)$/.exec(code); if (m) return 48 + +m[1]; m = /^F(\d+)$/.exec(code); if (m) return 111 + +m[1]; return 0; }
function keyFor(code, shift) { const names = { Space: ' ', ShiftLeft: 'Shift', ShiftRight: 'Shift', ControlLeft: 'Control', ControlRight: 'Control', AltLeft: 'Alt', AltRight: 'Alt' }; if (code in names) return names[code]; let m = /^Key([A-Z])$/.exec(code); if (m) return shift ? m[1] : m[1].toLowerCase(); m = /^Digit(\d)$/.exec(code); if (m) return m[1]; return code; }
const held = new Set();
g.__akKey = function (down, code, fromPad) {
  if (fromPad && gamepadUsed) return; // the game reads the Gamepad API itself: no duplicate keys
  if (down && held.has(code) && fromPad) return;
  const repeat = down && held.has(code);
  if (down) held.add(code); else held.delete(code);
  const kc = keyCodeFor(code);
  const ev = new KeyboardEvent(down ? 'keydown' : 'keyup', { bubbles: true, cancelable: true, code, key: keyFor(code, held.has('ShiftLeft')), keyCode: kc, charCode: 0, repeat, shiftKey: held.has('ShiftLeft') || held.has('ShiftRight') });
  const target = document.activeElement && document.activeElement !== document.body ? document.activeElement : document;
  target.dispatchEvent(ev);
  if (down && ev.key.length === 1) target.dispatchEvent(new KeyboardEvent('keypress', { bubbles: true, code, key: ev.key, keyCode: ev.key.charCodeAt(0), charCode: ev.key.charCodeAt(0) }));
};
let mouseX = 0, mouseY = 0, mouseButtons = 0;
g.__akMouse = function (type, x, y, button) {
  const dx = x - mouseX, dy = y - mouseY; mouseX = x; mouseY = y;
  if (type === 'mousedown') mouseButtons |= (1 << button); if (type === 'mouseup') mouseButtons &= ~(1 << button);
  const init = { bubbles: true, cancelable: true, clientX: x, clientY: y, pageX: x, pageY: y, offsetX: x, offsetY: y, screenX: x, screenY: y, button, buttons: mouseButtons, movementX: dx, movementY: dy, deltaY: type === 'wheel' ? button : 0 };
  let target = document.body; for (const n of document._walk()) if (n instanceof HTMLCanvasElement && n.__sid === ak.display()) target = n;
  const ptype = { mousedown: 'pointerdown', mouseup: 'pointerup', mousemove: 'pointermove' }[type];
  if (ptype) target.dispatchEvent(new PointerEvent(ptype, init));
  target.dispatchEvent(type === 'wheel' ? new WheelEvent('wheel', init) : new MouseEvent(type, init));
  if (type === 'mouseup') target.dispatchEvent(new MouseEvent('click', init));
};
// buttons: 17 values (standard mapping), axes: 4
g.__akPad = function (index, connected, buttons, axes) {
  const was = pads[index];
  if (!connected) { if (was) { pads[index] = null; g.dispatchEvent(new GamepadEvent('gamepaddisconnected', { gamepad: was })); } return; }
  const pad = was || { id: 'DualSense Wireless Controller (STANDARD GAMEPAD Vendor: 054c Product: 0ce6)', index, connected: true, mapping: 'standard', buttons: [], axes: [0, 0, 0, 0], timestamp: 0, vibrationActuator: { playEffect: () => Promise.resolve('complete'), reset: () => Promise.resolve('complete') }, hapticActuators: [] };
  for (let i = 0; i < buttons.length; i++) { const v = buttons[i]; pad.buttons[i] = { pressed: v > 0.5, touched: v > 0.05, value: v }; }
  for (let i = 0; i < axes.length; i++) pad.axes[i] = axes[i];
  pad.timestamp = ak.now();
  if (!was) { pads[index] = pad; g.dispatchEvent(new GamepadEvent('gamepadconnected', { gamepad: pad })); }
};
g.__akLoaded = function () {
  document.readyState = 'interactive';
  document.dispatchEvent(new Event('DOMContentLoaded', { bubbles: true }));
  document.readyState = 'complete';
  document.dispatchEvent(new Event('readystatechange'));
  g.dispatchEvent(new Event('load'));
  if (document.body.onload && document.body.onload !== g.onload) { try { document.body.onload(new Event('load')); } catch (x) { reportError(x); } }
  g.dispatchEvent(new Event('focus'));
  displayChanged(); pickDisplay();
};
g.__akBeforeExit = function () { try { g.dispatchEvent(new Event('beforeunload')); g.dispatchEvent(new Event('pagehide')); g.dispatchEvent(new Event('unload')); } catch (x) {} flushStore(true); };
g.__akAddElement = function (tag, attrs, text) {
  const el = document.createElement(tag);
  for (const k in attrs) { if (k === 'src' && tag === 'script') continue; el.setAttribute(k, attrs[k]); }
  if (attrs.style) for (const decl of attrs.style.split(';')) { const [k, v] = decl.split(':'); if (k && v) el.style[k.trim().replace(/-([a-z])/g, (m, c) => c.toUpperCase())] = v.trim(); }
  if (text) el._text = text;
  (tag === 'script' || tag === 'style' || tag === 'link' || tag === 'meta' || tag === 'title' ? document.head : document.body).appendChild(el);
  return el;
};
})();
)__AKJS__"
