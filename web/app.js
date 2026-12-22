'use strict';

const $ = (id) => document.getElementById(id);
const escape = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const calm = matchMedia('(prefers-reduced-motion: reduce)');

const state = {
  data: null,        // last successful analysis
  view: 'mode',
  tool: 'move',
  layout: 'force',
  matrix: 'laplacian',
  mode: 1,
  source: 0,         // node where heat is released
  heatTime: 0,       // slider position, 0..1
  heatPlaying: false,
  vibrating: false,
  table: false,
  hover: null,
};

/* ---------- formatting ---------- */

function fmt(x, digits = 4) {
  if (x === null || x === undefined) return '–';
  if (x === 0) return '0';
  const size = Math.abs(x);
  if (size >= 1e6 || size < 1e-3) return x.toExponential(2).replace('e+', 'e').replace('-', '−').replace('e-', 'e−');
  return Number(x.toPrecision(digits)).toLocaleString('en-US', { maximumFractionDigits: 6 }).replace('-', '−');
}
function fmtLog(log) {
  if (log === null) return '–';
  if (log < 6) return fmt(10 ** log, 6);
  const power = Math.floor(log);
  return `${(10 ** (log - power)).toFixed(2)} × 10<sup>${power.toLocaleString('en-US')}</sup>`;
}
const plural = (n, word) => `${n.toLocaleString('en-US')} ${word}${n === 1 ? '' : 's'}`;

/* ---------- colour ---------- */

const palettes = {
  light: { negative: '#257de0', middle: '#efefef', positive: '#ec4647', ramp: ['#cce3fd', '#6aabf1', '#257de0', '#0e3d7e'], sides: ['#257de0', '#f47230'] },
  dark: { negative: '#338ced', middle: '#383838', positive: '#eb6263', ramp: ['#0e3d7e', '#1b64be', '#519ced', '#cce3fd'], sides: ['#338ced', '#e76624'] },
};
const theme = () => document.documentElement.dataset.theme;
const palette = () => palettes[theme()];
const rgb = (hex) => [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16));
function mix(a, b, t) {
  const x = rgb(a), y = rgb(b);
  return x.map((v, i) => Math.round(v + (y[i] - v) * t));
}
function diverging(t) {
  const p = palette();
  return mix(p.middle, t < 0 ? p.negative : p.positive, Math.min(1, Math.abs(t)));
}
function sequential(t) {
  const ramp = palette().ramp;
  const x = Math.min(0.9999, Math.max(0, t)) * (ramp.length - 1);
  return mix(ramp[Math.floor(x)], ramp[Math.floor(x) + 1], x % 1);
}
const css = (c) => `rgb(${c.join(',')})`;
const inkOn = (c) => (0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2] > 150 ? '#0b0b0b' : '#ffffff');
const token = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

/* ---------- analysis requests ---------- */

const history_ = [];
let committed = '';
let request = 0;
let timer = 0;

let replaced = false;  // the next analysis is a different graph, not an edit

function setText(text, { example = '', undoable = true, replace = false } = {}) {
  replaced ||= replace;
  if (undoable && committed !== text) remember(committed);
  $('text').value = text;
  committed = text;
  $('example').value = example;
  analyse();
}
function remember(text) {
  history_.push(text);
  if (history_.length > 200) history_.shift();
  $('undo').disabled = false;
}
function setStatus(message, error = false) {
  $('status').textContent = message;
  $('status').classList.toggle('error', error);
}

async function analyse() {
  clearTimeout(timer);
  const id = ++request;
  const slow = setTimeout(() => id === request && setStatus('Analysing…'), 250);
  try {
    const response = await fetch('/api/analyze', { method: 'POST', headers: { 'Content-Type': 'text/plain' }, body: $('text').value });
    const isJson = (response.headers.get('Content-Type') || '').includes('json');
    const data = isJson ? await response.json() : { error: await response.text() };
    if (id !== request) return;
    if (!response.ok) return setStatus(data.error, true);
    accept(data);
  } catch {
    if (id === request) setStatus('The inspector is not responding. Start graph-inspector again, then edit the graph to retry.', true);
  } finally {
    clearTimeout(slow);
  }
}

async function loadExample(id) {
  try {
    const response = await fetch(`/api/examples/${id}`);
    if (!response.ok) throw new Error();
    view.userMoved = false;
    state.mode = 1;
    state.source = 0;
    setText(await response.text(), { example: id, replace: true });
  } catch {
    setStatus('Could not load that example. Check that graph-inspector is still running.', true);
  }
}

function accept(data) {
  const old = new Map(nodes.map((n) => [n.label, n]));
  const sourceLabel = nodes[state.source]?.label;
  state.data = data;
  const n = data.nodes.length;
  state.mode = Math.min(Math.max(state.mode, 0), Math.max(0, n - 1));
  if (n > 1 && old.size < 2) state.mode = 1;
  state.source = Math.max(0, data.nodes.indexOf(sourceLabel));
  if (state.view === 'cut' && !data.cut && data.components < 2) state.view = 'mode';
  if (state.view === 'centrality' && !data.centrality.length) state.view = 'mode';

  const seed = spectralPositions();
  let kept = 0;
  nodes = data.nodes.map((label, i) => {
    const before = old.get(label);
    if (before) kept++;
    return before || { label, x: seed[i].x, y: seed[i].y, vx: 0, vy: 0, fresh: true };
  });
  // A mostly new graph starts from its spectral drawing, which is already untangled.
  const restart = replaced || kept < n / 2;
  replaced = false;
  if (restart) nodes.forEach((node, i) => Object.assign(node, { x: seed[i].x + (i % 7) * 0.7, y: seed[i].y + (i % 5) * 0.7, vx: 0, vy: 0 }));
  else {
    const place = new Map(placed.map((p) => [p.label, p]));
    nodes.forEach((node, i) => {
      if (!node.fresh) return;
      const at = place.get(node.label);
      const friend = data.edges.map(([u, v]) => (u === i ? v : v === i ? u : -1)).find((j) => j >= 0 && !nodes[j].fresh);
      if (at) Object.assign(node, { x: at.x, y: at.y });
      else if (friend !== undefined) Object.assign(node, { x: nodes[friend].x + 30, y: nodes[friend].y + 24 });
    });
  }
  placed = [];
  nodes.forEach((node) => delete node.fresh);
  if (restart) view.userMoved = false;
  heat = 1;
  if (state.layout === 'spectral') glideTo(seed);
  else if (calm.matches) settle();
  $('empty').hidden = n > 0;
  setStatus([`${plural(n, 'node')}, ${plural(data.edges.length, 'edge')}.`, ...data.warnings].join(' '));
  refresh();
}

/* ---------- layout ---------- */

let nodes = [];
let placed = [];      // where the user clicked to add nodes
let heat = 0;         // simulation temperature
let glide = null;     // animated move to fixed positions
let dragging = null;

function spectralPositions() {
  const { spectra, nodes: names, components } = state.data;
  const n = names.length;
  const { vectors } = spectra.laplacian;
  const first = Math.min(components, n - 1);
  const a = vectors[first] || [];
  const b = vectors[Math.min(first + 1, n - 1)] || [];
  const spread = 70 * Math.sqrt(n) + 60;
  const reach = (v) => Math.max(1e-9, ...v.map(Math.abs));
  const ra = reach(a), rb = reach(b);
  return names.map((_, i) => ({ x: ((a[i] || 0) / ra) * spread * 0.6, y: first + 1 < n ? ((b[i] || 0) / rb) * spread * 0.45 : 0 }));
}

function glideTo(target) {
  if (calm.matches) return nodes.forEach((n, i) => Object.assign(n, target[i]));
  glide = { from: nodes.map((n) => ({ x: n.x, y: n.y })), target, start: performance.now() };
}

function step() {
  const n = nodes.length;
  const ideal = 62;
  for (let i = 0; i < n; i++) {
    const a = nodes[i];
    for (let j = i + 1; j < n; j++) {
      const b = nodes[j];
      let dx = a.x - b.x, dy = a.y - b.y;
      if (dx === 0 && dy === 0) { dx = ((i * 7) % 11) - 5.5; dy = ((j * 5) % 13) - 6.5; }
      const d2 = Math.max(60, dx * dx + dy * dy);
      if (d2 > 640000) continue;
      const d = Math.sqrt(d2);
      const push = heat * (2600 / d2 + Math.max(0, 34 - d) * 0.5);  // the second term keeps nodes from overlapping
      a.vx += (dx / d) * push; a.vy += (dy / d) * push;
      b.vx -= (dx / d) * push; b.vy -= (dy / d) * push;
    }
    a.vx -= a.x * 0.012 * heat;
    a.vy -= a.y * 0.012 * heat;
  }
  const { edges } = state.data;
  const count = new Array(n).fill(0);
  for (const [u, v] of edges) { count[u]++; count[v]++; }
  for (const [u, v] of edges) {
    const a = nodes[u], b = nodes[v];
    const dx = b.x - a.x, dy = b.y - a.y;
    const d = Math.hypot(dx, dy) || 1;
    const pull = ((d - ideal) / d) * heat * 0.6 / Math.sqrt(Math.min(count[u], count[v]));
    const share = count[v] / (count[u] + count[v]);
    a.vx += dx * pull * share; a.vy += dy * pull * share;
    b.vx -= dx * pull * (1 - share); b.vy -= dy * pull * (1 - share);
  }
  for (const node of nodes) {
    if (dragging?.node === node) { node.vx = node.vy = 0; continue; }
    const speed = Math.hypot(node.vx, node.vy);
    const cap = speed > 40 ? 40 / speed : 1;
    node.x += node.vx * cap; node.y += node.vy * cap;
    node.vx *= 0.6; node.vy *= 0.6;
  }
  heat *= 0.985;
  if (heat < 0.01) heat = 0;
}
function settle() {
  for (let i = 0; i < 320 && heat > 0; i++) step();
}

/* ---------- what each node shows ---------- */

const system = () => state.data.spectra[state.matrix];

function heatTimeScale() {
  const { values } = state.data.spectra.laplacian;
  const slowest = values[state.data.components];
  return slowest > 0 ? 6 / slowest : 1;
}
const heatClock = () => heatTimeScale() * state.heatTime ** 3;

/** Heat on every node after releasing one unit at the source: sum of e^(-λt) v v[source]. */
function heatValues() {
  const { values, vectors } = state.data.spectra.laplacian;
  const t = heatClock();
  const out = new Float64Array(nodes.length);
  for (let k = 0; k < values.length; k++) {
    const c = Math.exp(-values[k] * t) * vectors[k][state.source];
    if (Math.abs(c) < 1e-9) continue;
    const v = vectors[k];
    for (let i = 0; i < out.length; i++) out[i] += c * v[i];
  }
  return out.map((x) => Math.max(0, x));
}

/** Current value, colour and size factor per node, for the active view. */
function appearance(now) {
  const { data } = state;
  if (state.view === 'cut') {
    const sides = palette().sides;
    const side = cutSides();
    return side.map((s) => ({ value: s, colour: rgb(sides[s]), size: 1 }));
  }
  if (state.view === 'centrality') {
    return data.centrality.map((c) => ({ value: c, colour: sequential(c), size: 0.65 + 0.75 * c }));
  }
  if (state.view === 'heat') {
    const values = heatValues();
    const top = Math.max(1e-12, ...values);
    return Array.from(values, (v) => ({ value: v, colour: sequential(v / top), size: 0.75 + 0.5 * (v / top) }));
  }
  const vector = system().vectors[state.mode] || [];
  const top = Math.max(1e-12, ...vector.map(Math.abs));
  const swing = state.vibrating ? Math.cos(now * vibrationSpeed()) : 1;
  return vector.map((v) => ({ value: v, colour: diverging((v / top) * swing), size: 0.7 + 0.6 * Math.abs((v / top) * swing) }));
}
function vibrationSpeed() {
  const { values } = system();
  const low = values[0], span = values[values.length - 1] - low || 1;
  return 0.0018 + 0.0065 * Math.sqrt(Math.max(0, (values[state.mode] - low) / span));
}
/** The sweep cut, or the first component against the rest when disconnected. */
const cutSides = () => state.data.cut?.side || state.data.component.map((c) => (c === 0 ? 0 : 1));

/* ---------- drawing ---------- */

const canvas = $('graph');
const pen = canvas.getContext('2d');
const view = { scale: 1, x: 0, y: 0, width: 0, height: 0, userMoved: false };
const toScreen = (p) => ({ x: p.x * view.scale + view.x, y: p.y * view.scale + view.y });
const toWorld = (p) => ({ x: (p.x - view.x) / view.scale, y: (p.y - view.y) / view.scale });

function fitted() {
  if (!nodes.length) return { scale: 1, x: view.width / 2, y: view.height / 2 };
  let left = Infinity, right = -Infinity, top = Infinity, bottom = -Infinity;
  for (const n of nodes) {
    left = Math.min(left, n.x); right = Math.max(right, n.x);
    top = Math.min(top, n.y); bottom = Math.max(bottom, n.y);
  }
  const narrow = view.width < 620;
  const pad = { x: 44, top: narrow ? 126 : 68, bottom: 96 };
  const w = Math.max(60, view.width - 2 * pad.x), h = Math.max(60, view.height - pad.top - pad.bottom);
  const scale = Math.min(1.8, w / Math.max(1, right - left), h / Math.max(1, bottom - top));
  return {
    scale,
    x: view.width / 2 - ((left + right) / 2) * scale,
    y: pad.top + h / 2 - ((top + bottom) / 2) * scale,
  };
}
const baseRadius = () => Math.max(4, Math.min(13, 15 - Math.log2(nodes.length + 1) * 1.05)) * Math.min(1.25, Math.max(0.5, view.scale ** 0.5));

function draw(now) {
  const { data } = state;
  const ratio = devicePixelRatio || 1;
  pen.setTransform(ratio, 0, 0, ratio, 0, 0);
  pen.clearRect(0, 0, view.width, view.height);
  if (!data) return;
  const look = appearance(now);
  const points = nodes.map(toScreen);
  const radius = baseRadius();
  const surface = token('--surface'), ink = token('--ink'), edgeColour = token('--edge');
  const side = state.view === 'cut' ? cutSides() : null;
  const heaviest = data.weighted ? Math.max(...data.edges.map((e) => e[2])) : 1;

  data.edges.forEach(([u, v, w], i) => {
    const crossing = side && side[u] !== side[v];
    const hovered = state.hover?.edge === i;
    pen.strokeStyle = crossing || hovered ? ink : edgeColour;
    const thickness = data.weighted ? 0.8 + 3.2 * Math.sqrt(w / heaviest) : 1.3;
    pen.lineWidth = hovered ? thickness + 2 : crossing ? Math.max(2, thickness) : thickness;
    pen.beginPath();
    pen.moveTo(points[u].x, points[u].y);
    pen.lineTo(points[v].x, points[v].y);
    pen.stroke();
  });
  if (dragging?.connect) {
    const from = toScreen(dragging.connect);
    pen.strokeStyle = ink;
    pen.lineWidth = 2;
    pen.beginPath();
    pen.moveTo(from.x, from.y);
    pen.lineTo(dragging.at.x, dragging.at.y);
    pen.stroke();
  }

  const labelled = nodes.length <= 90;
  pen.textAlign = 'center';
  pen.textBaseline = 'middle';
  look.forEach(({ colour, size }, i) => {
    const p = points[i];
    const r = Math.max(4, radius * size);
    pen.beginPath();
    pen.arc(p.x, p.y, r + 2, 0, 7);
    pen.fillStyle = surface;
    pen.fill();
    pen.beginPath();
    pen.arc(p.x, p.y, r, 0, 7);
    pen.fillStyle = css(colour);
    pen.fill();
    pen.lineWidth = 1;
    pen.strokeStyle = theme() === 'dark' ? 'rgba(255,255,255,.28)' : 'rgba(11,11,11,.25)';
    pen.stroke();
    if (state.hover?.node === i || (state.view === 'heat' && state.source === i)) {
      pen.beginPath();
      pen.arc(p.x, p.y, r + 3.5, 0, 7);
      pen.lineWidth = 2;
      pen.strokeStyle = ink;
      pen.stroke();
    }
    if (!labelled) return;
    const label = nodes[i].label;
    const font = Math.min(12, r * 1.05);
    if (label.length <= 2) {
      if (font < 7) return;
      pen.font = `600 ${font}px system-ui, "Segoe UI", sans-serif`;
      pen.fillStyle = inkOn(colour);
      pen.fillText(label, p.x, p.y + 0.5);
    } else if (nodes.length <= 45) {
      pen.font = '12px system-ui, "Segoe UI", sans-serif';
      pen.lineWidth = 3;
      pen.strokeStyle = surface;
      const short = label.length > 16 ? `${label.slice(0, 15)}…` : label;
      pen.strokeText(short, p.x, p.y + r + 10);
      pen.fillStyle = ink;
      pen.fillText(short, p.x, p.y + r + 10);
    }
  });
}

let last = 0;
function frame(now) {
  requestAnimationFrame(frame);
  const passed = now - last;
  const elapsed = Math.min(50, passed);
  last = now;
  if (!state.data) return;
  if (glide) {
    const t = Math.min(1, (now - glide.start) / 550);
    const ease = 1 - (1 - t) ** 3;
    nodes.forEach((n, i) => {
      n.x = glide.from[i].x + (glide.target[i].x - glide.from[i].x) * ease;
      n.y = glide.from[i].y + (glide.target[i].y - glide.from[i].y) * ease;
    });
    if (t === 1) glide = null;
  } else if (state.layout === 'force' && heat > 0) {
    step();
    if (nodes.length < 160) step();
  }
  if (state.heatPlaying) {
    state.heatTime = Math.min(1, state.heatTime + elapsed / 7000);
    if (state.heatTime === 1) state.heatPlaying = false;
    showHeat();
  }
  if (!view.userMoved && !dragging) {
    const goal = fitted();
    const rate = calm.matches || view.fresh ? 1 : 1 - Math.exp(-passed / 80);
    view.fresh = false;
    for (const key of ['scale', 'x', 'y']) view[key] += (goal[key] - view[key]) * rate;
  }
  draw(now);
}

/* ---------- editing ---------- */

const tokens = (line) => line.replace(/[#%].*/, '').split(/[\s,;]+/).filter(Boolean);
const joined = (text, line) => (text && !text.endsWith('\n') ? `${text}\n` : text) + `${line}\n`;

function addNode(at) {
  const used = new Set(state.data?.nodes);
  let id = nodes.length + 1;
  while (used.has(String(id))) id++;
  placed.push({ label: String(id), ...at });
  setText(joined($('text').value, id));
}
function addEdge(u, v) {
  if (state.data.edges.some(([a, b]) => (a === u && b === v) || (a === v && b === u))) return;
  setText(joined($('text').value, `${nodes[u].label} ${nodes[v].label}`));
}
function eraseEdge(index) {
  const [u, v] = state.data.edges[index];
  const pair = [nodes[u].label, nodes[v].label];
  rewrite((t) => t.length > 1 && pair.includes(t[0]) && pair.includes(t[1]) && t[0] !== t[1], null);
}
function eraseNode(index) {
  const label = nodes[index].label;
  rewrite((t) => t.slice(0, 2).includes(label), label);
}
/** Drops matching lines but keeps every other node, even one left without edges. */
function rewrite(matches, gone) {
  const kept = $('text').value.split('\n').filter((line) => !matches(tokens(line)));
  const present = new Set(kept.flatMap((line) => tokens(line).slice(0, 2)));
  let text = kept.join('\n');
  for (const { label } of nodes) if (label !== gone && !present.has(label)) text = joined(text, label);
  setText(text);
}

function hit(p) {
  const radius = baseRadius();
  let best = null, nearest = Math.max(14, radius + 5);
  nodes.forEach((n, i) => {
    const s = toScreen(n);
    const d = Math.hypot(s.x - p.x, s.y - p.y);
    if (d < nearest) { nearest = d; best = { node: i }; }
  });
  if (best || state.tool !== 'erase') return best;
  nearest = 8;
  state.data?.edges.forEach(([u, v], i) => {
    const a = toScreen(nodes[u]), b = toScreen(nodes[v]);
    const dx = b.x - a.x, dy = b.y - a.y;
    const t = Math.max(0, Math.min(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy || 1)));
    const d = Math.hypot(a.x + t * dx - p.x, a.y + t * dy - p.y);
    if (d < nearest) { nearest = d; best = { edge: i }; }
  });
  return best;
}
const pointer = (e) => {
  const box = canvas.getBoundingClientRect();
  return { x: e.clientX - box.left, y: e.clientY - box.top };
};

canvas.addEventListener('pointerdown', (e) => {
  if (e.button !== 0 || !state.data) return;
  canvas.setPointerCapture(e.pointerId);
  const p = pointer(e);
  const target = hit(p);
  dragging = { start: p, at: p, moved: false, target };
  if (state.tool === 'add' && target) dragging.connect = nodes[target.node];
  else if (state.tool === 'move' && target) dragging.node = nodes[target.node];
  else dragging.pan = { x: view.x, y: view.y };
});
canvas.addEventListener('pointermove', (e) => {
  const p = pointer(e);
  if (dragging) {
    dragging.at = p;
    if (Math.hypot(p.x - dragging.start.x, p.y - dragging.start.y) > 4) dragging.moved = true;
    if (dragging.moved && dragging.node) {
      Object.assign(dragging.node, toWorld(p));
      if (state.layout === 'force') heat = Math.max(heat, 0.35);
    } else if (dragging.moved && dragging.pan) {
      view.userMoved = true;
      view.x = dragging.pan.x + p.x - dragging.start.x;
      view.y = dragging.pan.y + p.y - dragging.start.y;
    }
  }
  state.hover = state.data ? hit(p) : null;
  showTooltip(p);
});
function release(e) {
  if (!dragging) return;
  const { moved, target, connect, start } = dragging;
  dragging = null;
  if (e.type === 'pointercancel') return;
  const end = hit(pointer(e));
  if (connect) {
    if (moved && end && end.node !== target.node) addEdge(target.node, end.node);
  } else if (!moved && state.tool === 'add') addNode(toWorld(start));
  else if (!moved && state.tool === 'erase' && target) {
    if (target.edge !== undefined) eraseEdge(target.edge);
    else eraseNode(target.node);
    state.hover = null;
    $('tooltip').hidden = true;
  } else if (!moved && target && state.view === 'heat') {
    state.source = target.node;
    state.heatTime = 0;
    state.heatPlaying = !calm.matches;
    refresh();
  }
}
canvas.addEventListener('pointerup', release);
canvas.addEventListener('pointercancel', release);
canvas.addEventListener('pointerleave', () => { state.hover = null; $('tooltip').hidden = true; });
canvas.addEventListener('wheel', (e) => {
  e.preventDefault();
  const p = pointer(e);
  const factor = Math.min(8, Math.max(0.1, view.scale * Math.exp(-e.deltaY * 0.0015))) / view.scale;
  view.x = p.x - (p.x - view.x) * factor;
  view.y = p.y - (p.y - view.y) * factor;
  view.scale *= factor;
  view.userMoved = true;
}, { passive: false });

function showTooltip(p) {
  const tip = $('tooltip');
  const i = state.hover?.node;
  tip.hidden = i === undefined || !!dragging?.moved;
  canvas.style.cursor = state.tool === 'add' ? 'crosshair' : state.hover ? 'pointer' : state.tool === 'move' ? 'grab' : 'default';
  if (tip.hidden) return;
  const { data } = state;
  const lines = [`Degree ${fmt(data.degree[i])}`];
  if (state.view === 'mode') lines.push(`Mode ${state.mode + 1}: ${fmt(system().vectors[state.mode][i], 3)}`);
  if (state.view === 'cut') lines.push(`Side ${cutSides()[i] ? 'B' : 'A'}`);
  if (state.view === 'centrality') lines.push(`Centrality ${fmt(data.centrality[i], 3)}`);
  if (state.view === 'heat') lines.push(`Heat ${fmt(heatValues()[i], 3)}`);
  tip.innerHTML = `<b>${escape(nodes[i].label)}</b>${lines.join('<br>')}`;
  tip.style.left = `${Math.max(4, Math.min(p.x + 14, view.width - tip.offsetWidth - 8))}px`;
  tip.style.top = `${Math.max(4, p.y + 16 + tip.offsetHeight > view.height ? p.y - tip.offsetHeight - 12 : p.y + 16)}px`;
}

/* ---------- caption ---------- */

function twins() {
  const { values } = system();
  const here = values[state.mode];
  const slack = 1e-7 * Math.max(1, Math.abs(values[values.length - 1]));
  return values.reduce((all, x, k) => (Math.abs(x - here) < slack ? [...all, k] : all), []);
}

function modeNote() {
  const { data, matrix, mode } = state;
  const n = nodes.length;
  const value = system().values[mode];
  const same = twins();
  if (matrix !== 'adjacency' && value === 0) {
    return data.components === 1
      ? 'The zero mode: no edge is stretched. It only shows that the graph is in one piece.'
      : `One of ${data.components} zero modes, one for each separate piece.`;
  }
  let note;
  if (matrix === 'adjacency') {
    note = mode === n - 1 ? 'The leading mode. Its entries rank nodes by eigenvector centrality.'
      : mode === 0 && data.bipartite ? 'The lowest mode mirrors the leading one with signs flipped between the two halves, because the graph is bipartite.'
      : 'Nodes with the same colour reinforce each other; opposite colours cancel out.';
  } else if (mode === data.components) {
    note = 'The slowest mode, called the Fiedler vector. Its two colours suggest where the graph splits most naturally.';
  } else if (mode === n - 1) {
    note = matrix === 'normalized' && data.bipartite ? 'The fastest mode reaches 2, so the graph is bipartite: colours alternate across every edge.'
      : 'The fastest mode: neighbours differ as much as they can.';
  } else note = mode < n / 2 ? 'A slow mode: colour changes gradually along edges.' : 'A fast mode: colour flips between neighbours.';
  if (same.length > 1) note += ` It shares its eigenvalue with ${plural(same.length - 1, 'other mode')}, so this is one of many equally valid patterns.`;
  return note;
}

function showCaption() {
  const { data } = state;
  $('heat').hidden = state.view !== 'heat' || !nodes.length;
  if (!nodes.length) { $('legend').innerHTML = ''; $('note').textContent = ''; return; }
  const ramp = (from, to, stops) => `<span>${from}<i class="ramp" style="background:linear-gradient(90deg,${stops})"></i>${to}</span>`;
  const p = palette();
  if (state.view === 'mode') {
    $('legend').innerHTML = ramp('Negative', 'Positive', [p.negative, p.middle, p.positive]);
    $('note').textContent = modeNote();
  } else if (state.view === 'cut') {
    const side = cutSides();
    const right = side.filter(Boolean).length;
    $('legend').innerHTML = [side.length - right, right].map((count, s) =>
      `<span><i class="dot" style="background:${p.sides[s]}"></i>Side ${'AB'[s]}: ${plural(count, 'node')}</span>`).join('');
    $('note').textContent = data.cut
      ? `Highlighted edges cross the cut. Removing ${data.cut.edges === 1 ? 'that one edge' : `those ${data.cut.edges} edges`} separates the two sides.`
      : 'The graph is already in separate pieces, so no edge needs cutting. Side A is the first piece.';
  } else if (state.view === 'centrality') {
    $('legend').innerHTML = ramp('Least central', 'Most central', p.ramp);
    $('note').textContent = 'A node is central when its neighbours are central too.';
  } else {
    $('legend').innerHTML = ramp('Cold', 'Hottest now', p.ramp);
    showHeat();
  }
}
function showHeat() {
  $('heat-time').value = Math.round(state.heatTime * 1000);
  $('heat-value').textContent = `t = ${fmt(heatClock(), 3)}`;
  $('heat-play').textContent = state.heatPlaying ? 'Pause' : 'Play';
  const values = heatValues();
  const pieceSize = state.data.component.filter((c) => c === state.data.component[state.source]).length;
  const share = Math.round(values[state.source] * 100);
  $('note').textContent = pieceSize > 1 && Math.max(...values) < 1.05 / pieceSize
    ? 'Heat has evened out across every node it can reach.'
    : `${share}% of the heat is still on ${nodes[state.source].label}. Click a node to release it there instead.`;
}

/* ---------- spectrum ---------- */

function niceTicks(low, high, count) {
  const raw = (high - low) / count;
  const power = 10 ** Math.floor(Math.log10(raw));
  const size = [1, 2, 5, 10].find((m) => m * power >= raw) * power;
  const ticks = [];
  for (let t = Math.ceil(low / size - 1e-9) * size; t <= high + size * 1e-6; t += size) ticks.push(Math.abs(t) < size * 1e-6 ? 0 : t);
  return ticks;
}

const plotArea = { left: 44, right: 8, top: 10, bottom: 22 };
let hoverMode = null;

function showSpectrum() {
  const plot = $('plot');
  const n = nodes.length;
  const width = plot.clientWidth, height = plot.clientHeight;
  $('mode-name').textContent = n ? `Mode ${state.mode + 1}: λ = ${fmt(system().values[state.mode])}` : '';
  $('previous').disabled = !n || state.mode === 0;
  $('next').disabled = !n || state.mode === n - 1;
  $('vibrate').disabled = !n;
  if (!n) { plot.innerHTML = ''; return; }
  plot.setAttribute('aria-valuemin', 1);
  plot.setAttribute('aria-valuemax', n);
  plot.setAttribute('aria-valuenow', state.mode + 1);
  plot.setAttribute('aria-valuetext', `Mode ${state.mode + 1} of ${n}, eigenvalue ${fmt(system().values[state.mode])}`);
  if (state.table || !width) return;

  const { values } = system();
  let low = Math.min(0, values[0]), high = Math.max(0, values[n - 1]);
  if (high - low < 1e-12) high = 1;
  const inner = { w: width - plotArea.left - plotArea.right, h: height - plotArea.top - plotArea.bottom };
  const y = (v) => plotArea.top + ((high - v) / (high - low)) * inner.h;
  const slot = inner.w / n;
  const bar = Math.min(24, Math.max(1, slot - (slot > 5 ? 2 : slot > 2.5 ? 1 : 0)));
  const same = new Set(twins());
  const parts = [];
  for (const t of niceTicks(low, high, 4)) {
    const at = y(t).toFixed(1);
    parts.push(`<line x1="${plotArea.left}" x2="${width - plotArea.right}" y1="${at}" y2="${at}" stroke="var(${t === 0 ? '--axis' : '--grid'})"/>`,
      `<text x="${plotArea.left - 8}" y="${at}" dy=".35em" text-anchor="end">${fmt(t, 3)}</text>`);
  }
  values.forEach((v, k) => {
    const x = plotArea.left + slot * (k + 0.5);
    const on = k === state.mode;
    const fill = on ? 'var(--accent)' : same.has(k) ? 'var(--twin)' : k === hoverMode ? 'var(--ink-2)' : 'var(--bar)';
    if (k === hoverMode || on) {
      const w = Math.max(slot, 3);
      parts.push(`<rect x="${x - w / 2}" y="${plotArea.top}" width="${w}" height="${inner.h}" fill="var(--wash)"/>`);
    }
    const w = on ? Math.max(3, bar) : bar;
    const from = y(0), size = Math.max(2, Math.abs(y(v) - from)), up = v >= 0 ? -1 : 1;
    const r = Math.min(4, w / 2, size);
    const left = x - w / 2, tip = from + up * size;
    parts.push(`<path fill="${fill}" d="M${left} ${from}V${tip - up * r}Q${left} ${tip} ${left + r} ${tip}H${left + w - r}Q${left + w} ${tip} ${left + w} ${tip - up * r}V${from}Z"/>`);
  });
  const every = [1, 2, 5, 10, 20, 50, 100].find((m) => m * slot >= 30) || 200;
  for (let k = 0; k < n; k += k === 0 && every > 1 ? every - 1 : every) {
    parts.push(`<text x="${plotArea.left + slot * (k + 0.5)}" y="${height - 6}" text-anchor="middle">${k + 1}</text>`);
  }
  plot.innerHTML = `<svg aria-hidden="true">${parts.join('')}</svg>`;
  if (hoverMode !== null && hoverMode < n) {
    const tip = document.createElement('div');
    tip.className = 'tooltip';
    tip.innerHTML = `<b>λ = ${fmt(values[hoverMode], 6)}</b>Mode ${hoverMode + 1} of ${n}`;
    plot.append(tip);
    const x = plotArea.left + slot * (hoverMode + 0.5);
    tip.style.left = `${x + 14 + tip.offsetWidth > width ? x - tip.offsetWidth - 12 : x + 12}px`;
    tip.style.top = '4px';
  }
}
function modeAt(e) {
  const box = $('plot').getBoundingClientRect();
  const x = (e.clientX - box.left - plotArea.left) / (box.width - plotArea.left - plotArea.right);
  return Math.max(0, Math.min(nodes.length - 1, Math.floor(x * nodes.length)));
}
function selectMode(k) {
  if (!nodes.length) return;
  state.mode = Math.max(0, Math.min(nodes.length - 1, k));
  state.view = 'mode';
  refresh();
}

function showTables() {
  $('plot').hidden = state.table;
  $('tables').hidden = !state.table;
  $('table-toggle').setAttribute('aria-pressed', state.table);
  if (!state.table || !state.data) return;
  const { values } = system();
  const look = appearance(0);
  const heading = { mode: `Mode ${state.mode + 1}`, cut: 'Side', centrality: 'Centrality', heat: 'Heat' }[state.view];
  const cell = (v) => (state.view === 'cut' ? 'AB'[v] : fmt(v, 5));
  const scroll = [...$('tables').children].map((d) => d.scrollTop);
  $('tables').innerHTML =
    `<div tabindex="0" aria-label="Eigenvalues"><table><tr><th>Mode</th><th>Eigenvalue</th><th>Gap to next</th></tr>${values.map((v, k) =>
      `<tr${k === state.mode ? ' class="current"' : ''}><td>${k + 1}</td><td>${fmt(v, 7)}</td><td>${k + 1 < values.length ? fmt(Math.max(0, values[k + 1] - v), 4) : '–'}</td></tr>`).join('')}</table></div>` +
    `<div tabindex="0" aria-label="Node values"><table><tr><th>Node</th><th>Degree</th><th>${heading}</th></tr>${nodes.map((n, i) =>
      `<tr><td>${escape(n.label)}</td><td>${fmt(state.data.degree[i])}</td><td>${cell(look[i].value)}</td></tr>`).join('')}</table></div>`;
  [...$('tables').children].forEach((d, i) => { d.scrollTop = scroll[i] || 0; });
}

/* ---------- findings ---------- */

function headline(d) {
  const n = d.nodes.length;
  if (n === 1) return ['A single node', 'Add an edge to give it a spectrum.'];
  if (d.components > 1) return [`${d.components} separate pieces`, 'Nothing can pass between them, so measures that need a connected graph are left blank.'];
  const small = Math.min(...[0, 1].map((s) => d.cut.side.filter((x) => x === s).length));
  const split = `The spectral cut removes ${d.cut.edges} of ${plural(d.edges.length, 'edge')} and separates ${small} nodes from ${n - small}.`.replace('separates 1 nodes', 'separates 1 node');
  if (d.cut.conductance < 0.12) return ['Connected, with a clear bottleneck', split];
  if (d.cut.conductance < 0.3) return ['Connected, with a visible divide', split];
  return ['Tightly connected throughout', split];
}

function boundsPlot(d) {
  const top = Math.max(1, d.cheegerUpper);
  const x = (v) => 6 + (v / top) * 268;
  const a = x(d.cheegerLower), b = x(d.cheegerUpper), c = x(d.cut.conductance);
  const anchor = (v) => (v < 40 ? 'start' : v > 240 ? 'end' : 'middle');
  return `<div class="bounds"><svg viewBox="0 0 280 62" role="img" aria-label="Conductance ${fmt(d.cut.conductance, 3)}; the best possible value is at least ${fmt(d.cheegerLower, 3)}">
    <line x1="6" x2="274" y1="32" y2="32" stroke="var(--axis)"/>
    <rect x="${a}" y="28" width="${Math.max(4, b - a)}" height="8" rx="4" fill="var(--twin)"/>
    <circle cx="${c}" cy="32" r="6" fill="var(--accent)" stroke="var(--surface)" stroke-width="2"/>
    <text x="${c}" y="16" text-anchor="${anchor(c)}">Cut found: ${fmt(d.cut.conductance, 3)}</text>
    <text x="6" y="56">0</text><text x="274" y="56" text-anchor="end">${fmt(top, 3)}</text></svg>
    <p>Lower means easier to split. The best possible cut must lie in the band, by Cheeger’s inequality: ${fmt(d.cheegerLower, 3)} to ${fmt(d.cheegerUpper, 3)}.</p></div>`;
}

function showFindings() {
  const d = state.data;
  const box = $('findings');
  if (!d.nodes.length) { box.innerHTML = '<h2>Nothing to inspect</h2><p class="lead">Findings appear once the graph has a node.</p>'; return; }
  const open = new Set([...box.querySelectorAll('details[open]')].map((e) => e.dataset.key));
  const top = box.scrollTop;
  const row = (name, value, text) => `<details data-key="${name}"${open.has(name) ? ' open' : ''}><summary>${name}<b>${value}</b></summary><p>${text}</p></details>`;
  const [title, lead] = headline(d);
  const connected = d.components === 1;
  const need = connected ? '' : ' Not defined here because the graph is not connected.';
  const parts = [`<h2>${title}</h2><p class="lead">${lead}</p>`];
  if (d.algebraicConnectivity !== null) {
    parts.push(`<div class="hero"><div class="value">${fmt(d.algebraicConnectivity)}</div><div class="label">Algebraic connectivity</div>
      <p>The second Laplacian eigenvalue. Zero means disconnected; higher means harder to pull apart.</p></div>`);
  }
  if (d.cut) parts.push('<h3>Conductance of the spectral cut</h3>', boundsPlot(d));
  parts.push('<h3>Shape</h3>',
    row('Pieces', d.components, 'The number of zero eigenvalues of the Laplacian equals the number of connected pieces.'),
    row('Suggested groups', d.suggestedClusters ?? '–', connected ? 'Where the smallest normalized eigenvalues show their widest gap. A rule of thumb, not a proof.' : 'One group for each separate piece.'),
    row('Bipartite', d.bipartite ? 'Yes' : 'No', d.bipartite ? 'Nodes split into two sets with every edge running between them, so the adjacency spectrum is symmetric around zero.' : 'There is a cycle of odd length, so nodes cannot be split into two sets with every edge between them.'),
    row('Diameter', d.diameter ?? '–', `The longest shortest path, counted in edges. It is always less than the number of distinct adjacency eigenvalues, here ${d.distinctAdjacency}.${need}`),
    row('Regular', d.regularDegree !== null ? `Degree ${fmt(d.regularDegree)}` : 'No', 'Whether every node has the same degree.'));
  if (d.ramanujan !== null) parts.push(row('Ramanujan', d.ramanujan ? 'Yes' : 'No', 'Whether every non-trivial adjacency eigenvalue is at most 2√(d−1), which is close to the best expansion a regular graph can have.'));
  parts.push('<h3>Flow</h3>',
    row('Mixing time scale', d.relaxationTime !== null ? `${fmt(d.relaxationTime, 3)} steps` : '–', `The relaxation time of a lazy random walk. Roughly how long a walker takes to forget where it started.${need}`),
    row('Kirchhoff index', fmt(d.kirchhoffIndex), `The total electrical resistance over all pairs, treating each edge as a conductor. Lower means more alternative routes.${need}`),
    row(d.weighted ? 'Spanning trees (weighted)' : 'Spanning trees', fmtLog(d.log10SpanningTrees), `Kirchhoff’s theorem: the product of the non-zero Laplacian eigenvalues divided by the number of nodes.${need}`),
    '<h3>Adjacency</h3>',
    row('Spectral radius', fmt(d.spectralRadius), `The largest adjacency eigenvalue. In simple epidemic models, spread takes off when infection rate over recovery rate exceeds about ${d.spectralRadius ? fmt(1 / d.spectralRadius, 3) : '∞'}.`),
    row('Spectral gap', fmt(d.adjacencyGap), 'The distance between the two largest adjacency eigenvalues.'),
    row('Triangles', d.triangles !== null ? d.triangles.toLocaleString('en-US') : '–', d.triangles !== null ? 'The sum of cubed adjacency eigenvalues, divided by six.' : 'Only counted for graphs without edge weights.'),
    row('Graph energy', fmt(d.energy), 'The sum of absolute adjacency eigenvalues, a measure that comes from chemistry.'),
    row('Estrada index', fmtLog(d.log10Estrada), 'Counts closed walks of every length, giving shorter ones more weight.'),
    '<h3>Accuracy</h3>',
    row('Largest error', fmt(d.residual), 'The worst mismatch between Av and λv over every eigenpair, relative to the size of the matrix.'));
  box.innerHTML = parts.join('');
  box.scrollTop = top;
}

/* ---------- controls ---------- */

function showSegments() {
  for (const id of ['view', 'tool', 'layout', 'matrix']) {
    for (const button of $(id).children) {
      const on = button.dataset.value === state[id];
      button.setAttribute('aria-checked', on);
      button.tabIndex = on ? 0 : -1;
    }
  }
  const d = state.data;
  const centrality = $('view').querySelector('[data-value="centrality"]');
  centrality.disabled = !d?.centrality.length;
  centrality.title = centrality.disabled ? 'Needs a connected graph' : '';
  $('view').querySelector('[data-value="cut"]').disabled = !d || (!d.cut && d.components < 2);
  $('vibrate').setAttribute('aria-pressed', state.vibrating);
}
function refresh() {
  if (!state.data) return showSegments();
  if (state.view !== 'mode') state.vibrating = false;
  if (state.view !== 'heat') state.heatPlaying = false;
  showSegments();
  showCaption();
  showSpectrum();
  showTables();
  showFindings();
}

const changes = {
  view(value) {
    state.view = value;
    if (value === 'heat') { state.heatTime = 0; state.heatPlaying = !calm.matches; }
  },
  tool(value) { state.tool = value; },
  layout(value) {
    state.layout = value;
    if (!state.data) return;
    view.userMoved = false;
    if (value === 'spectral') glideTo(spectralPositions());
    else {
      glide = null;
      nodes.forEach((n, i) => { n.x += (i % 7) * 0.7; n.y += (i % 5) * 0.7; });
      heat = 1;
      if (calm.matches) settle();
    }
  },
  matrix(value) {
    // Keep pointing at the structurally important end of the new spectrum.
    if (value === 'adjacency' && state.matrix !== 'adjacency') state.mode = Math.max(0, nodes.length - 1);
    else if (state.matrix === 'adjacency' && value !== 'adjacency') state.mode = Math.min(state.data?.components ?? 1, Math.max(0, nodes.length - 1));
    state.matrix = value;
    state.view = 'mode';
  },
};
for (const id of Object.keys(changes)) {
  $(id).addEventListener('click', (e) => {
    const button = e.target.closest('button');
    if (!button) return;
    changes[id](button.dataset.value);
    refresh();
  });
  $(id).addEventListener('keydown', (e) => {
    const move = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
    if (!move) return;
    e.preventDefault();
    const buttons = [...$(id).children].filter((b) => !b.disabled);
    const next = buttons[(buttons.indexOf(document.activeElement) + move + buttons.length) % buttons.length];
    next.focus();
    next.click();
  });
}

$('example').addEventListener('change', (e) => loadExample(e.target.value));
$('text').addEventListener('input', () => {
  $('example').value = '';
  clearTimeout(timer);
  timer = setTimeout(() => {
    if ($('text').value !== committed) remember(committed);
    committed = $('text').value;
    analyse();
  }, 350);
});
$('undo').addEventListener('click', () => {
  if (!history_.length) return;
  setText(history_.pop(), { undoable: false });
  $('undo').disabled = !history_.length;
});
async function readFile(file) {
  if (!file) return;
  if (file.size > 4 * 1024 * 1024) return setStatus('That file is larger than 4 MB.', true);
  view.userMoved = false;
  state.mode = 1;
  setText(await file.text(), { replace: true });
}
$('open').addEventListener('click', () => $('file').click());
$('file').addEventListener('change', (e) => { readFile(e.target.files[0]); e.target.value = ''; });
const editor = document.querySelector('.editor');
addEventListener('dragover', (e) => { e.preventDefault(); editor.classList.add('over'); });
addEventListener('dragleave', (e) => { if (!e.relatedTarget) editor.classList.remove('over'); });
addEventListener('drop', (e) => { e.preventDefault(); editor.classList.remove('over'); readFile(e.dataTransfer.files[0]); });

const plot = $('plot');
plot.addEventListener('click', (e) => selectMode(modeAt(e)));
plot.addEventListener('pointermove', (e) => {
  const k = nodes.length ? modeAt(e) : null;
  if (k !== hoverMode) { hoverMode = k; if (state.data) showSpectrum(); }
});
plot.addEventListener('pointerleave', () => { hoverMode = null; if (state.data) showSpectrum(); });
plot.addEventListener('keydown', (e) => {
  const to = { ArrowRight: state.mode + 1, ArrowUp: state.mode + 1, ArrowLeft: state.mode - 1, ArrowDown: state.mode - 1, Home: 0, End: nodes.length - 1 }[e.key];
  if (to === undefined) return;
  e.preventDefault();
  selectMode(to);
});
$('previous').addEventListener('click', () => selectMode(state.mode - 1));
$('next').addEventListener('click', () => selectMode(state.mode + 1));
$('vibrate').addEventListener('click', () => { state.view = 'mode'; state.vibrating = !state.vibrating; refresh(); });
$('table-toggle').addEventListener('click', () => { state.table = !state.table; showTables(); if (state.data) showSpectrum(); });
$('heat-play').addEventListener('click', () => {
  if (!state.heatPlaying && state.heatTime === 1) state.heatTime = 0;
  state.heatPlaying = !state.heatPlaying;
  showHeat();
});
$('heat-time').addEventListener('input', (e) => { state.heatPlaying = false; state.heatTime = e.target.value / 1000; showHeat(); });
$('fit').addEventListener('click', () => { view.userMoved = false; });
$('empty-add').addEventListener('click', () => { state.tool = 'add'; showSegments(); addNode({ x: 0, y: 0 }); });
$('empty-example').addEventListener('click', () => loadExample('karate'));

function download(name, blob) {
  const link = document.createElement('a');
  link.href = URL.createObjectURL(blob);
  link.download = name;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
}
$('save-image').addEventListener('click', () => {
  const copy = document.createElement('canvas');
  copy.width = canvas.width;
  copy.height = canvas.height;
  const ink = copy.getContext('2d');
  ink.fillStyle = token('--surface');
  ink.fillRect(0, 0, copy.width, copy.height);
  ink.drawImage(canvas, 0, 0);
  copy.toBlob((blob) => download('graph.png', blob));
});
$('save-json').addEventListener('click', () => state.data && download('graph-analysis.json', new Blob([JSON.stringify(state.data)], { type: 'application/json' })));

const systemDark = matchMedia('(prefers-color-scheme: dark)');
function setTheme(value) {
  document.documentElement.dataset.theme = value;
  refresh();
}
$('theme').addEventListener('click', () => {
  const next = theme() === 'dark' ? 'light' : 'dark';
  localStorage.setItem('theme', next);
  setTheme(next);
});
systemDark.addEventListener('change', () => { if (!localStorage.getItem('theme')) setTheme(systemDark.matches ? 'dark' : 'light'); });

new ResizeObserver(() => {
  const box = canvas.getBoundingClientRect();
  const ratio = devicePixelRatio || 1;
  view.fresh = !view.width;
  view.width = box.width;
  view.height = box.height;
  canvas.width = Math.round(box.width * ratio);
  canvas.height = Math.round(box.height * ratio);
}).observe(canvas);
new ResizeObserver(() => state.data && showSpectrum()).observe(plot);

setTheme(localStorage.getItem('theme') || (systemDark.matches ? 'dark' : 'light'));
showSegments();
requestAnimationFrame(frame);
$('example').value = 'karate';
loadExample('karate').then(() => { history_.length = 0; $('undo').disabled = true; });
