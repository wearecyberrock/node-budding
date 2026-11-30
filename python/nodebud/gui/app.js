(() => {
  'use strict';
  const $ = (s) => document.querySelector(s);
  const fmtN = (n) => Math.round(n).toLocaleString('en-US');
  const reduceMotion = matchMedia('(prefers-reduced-motion: reduce)').matches;
  const SPEEDS = { slow: 6, normal: 60, fast: 500, max: 3000, supermax: 40000 };
  const SUPER_PER_REQ = 20000;  // the server's per-call limit
  const isSuper = () => S.speedKey === 'supermax';
  const MAX_PER_REQ = 4000;
  const MAX_WIRES = 3000;
  const KIND_LABEL = { bud: 'Bud', keep: 'Kept', dormant: 'Dormant', delete: 'Deleted', save: 'Saved', mem: 'RAM', ltm: 'Long-term',
    sleep: 'Sleep', shortcut: 'Shortcut', merge: 'Merged', wake: 'Woke', grow: 'Grew', memnite: 'Memory nite', calm: 'Calm', setting: 'You' };

  const S = {
    info: null, validation: null, raceId: null, state: null, views: null, running: false, inflight: false,
    speedKey: 'normal', keep: 'keep', acc: 0, lastT: 0, sawDone: false, hist: [], stateAt: 0, dnaAt: 0,
    config: { task: 'lights', solo: 'both', mode: 'teacher', seed: 1, cap: 29, eden_cap: 29, std_cap: 29, eden_start: 6, fair: true, ideas: {}, dataset: null },
    ask: new Array(10).fill(0), batch: null,
  };

  const LOCAL = !!window.NB_LOCAL;  // the standalone page answers the API itself, with the engine in WebAssembly
  async function api(method, path, body) {
    if (LOCAL) return window.NB_LOCAL.api(method, path, body);
    const r = await fetch(path, { method, headers: { 'Content-Type': 'application/json' }, body: body === undefined ? undefined : JSON.stringify(body) });
    const ct = r.headers.get('content-type') || '';
    const data = ct.includes('json') ? await r.json() : await r.text();
    if (!r.ok) throw new Error((data && data.error) || `${r.status} ${r.statusText}`);
    return data;
  }
  function showError(e) { const el = $('#error'); el.textContent = e ? String(e.message || e) : ''; el.hidden = !e; }

  let C = {};
  function readColors() {
    const cs = getComputedStyle(document.documentElement);
    for (const k of ['panel', 'page', 'ink', 'ink-2', 'muted', 'line', 'grid', 'eden', 'std', 'ctrl', 'wire-pos', 'wire-neg', 'lamp-on', 'lamp-off', 'nite', 'memnite', 'btn-ink'])
      C[k] = cs.getPropertyValue('--' + k).trim();
  }

  // ---------- brain panels ----------
  function makePanel(side) {
    const root = document.querySelector(`.brain[data-side="${side}"]`);
    const canvas = root.querySelector('canvas');
    const p = { side, root, canvas, ctx: canvas.getContext('2d'), tip: root.querySelector('.tip'), pos: new Map(), view: null, W: 0, H: 0, cellsN: 0 };
    canvas.addEventListener('pointermove', (e) => hover(p, e));
    canvas.addEventListener('pointerleave', () => { p.tip.hidden = true; });
    return p;
  }
  const panels = { eden: makePanel('eden'), std: makePanel('std') };

  function sizeCanvas(p) {
    const r = p.canvas.getBoundingClientRect(), dpr = window.devicePixelRatio || 1;
    if (Math.round(r.width) === p.W && Math.round(r.height) === p.H) return;
    p.W = Math.round(r.width); p.H = Math.round(r.height);
    p.canvas.width = p.W * dpr; p.canvas.height = p.H * dpr;
    p.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }

  function strongest(wires) {
    if (wires.length <= MAX_WIRES) return wires;
    return wires.slice().sort((a, b) => Math.abs(b.w) - Math.abs(a.w)).slice(0, MAX_WIRES);
  }

  function edenView(v) {
    if (!v) return null;
    const byIdx = new Map();
    const nodes = v.nodes.map((n) => {
      const node = { ...n, kind: n.k };
      if (n.k === 'answer') node.ans = +n.id.slice(1);
      byIdx.set(n.i, node);
      return node;
    });
    const wires = strongest(v.wires.map(([a, b, w, flow, kind, age, sheath]) => ({ a, b, w, flow, kind, age, sheath: sheath || 0 })));
    for (const r of v.ram) { const n = byIdx.get(r.i); if (n) n.mem = r; }
    for (const l of v.ltm) { const n = byIdx.get(l.i); if (n) n.bank = l; }
    const matchedBank = v.matched ? v.matched.split('.')[0] : '';
    return { nodes, byIdx, wires, v, matched: v.matched, matchedBank };
  }

  function stdView(v, x, nOut) {
    if (!v) return null;
    const nIn = x.length, H = v.hidden, nodes = [], wires = [];
    for (let i = 0; i < nIn; i++) nodes.push({ i: 'I' + i, id: 'I' + i, kind: 'eye', a: x[i] });
    for (let j = 0; j < H; j++) nodes.push({ i: 'h' + j, id: 'h' + j, kind: 'thinking', a: v.h[j], d: 1, j });
    for (let k = 0; k < nOut; k++) nodes.push({ i: 'O' + k, id: 'O' + k, kind: 'answer', a: v.p[k], ans: k });
    for (let j = 0; j < H; j++) {
      for (let i = 0; i < nIn; i++) { const w = v.W1[j * nIn + i]; wires.push({ a: 'I' + i, b: 'h' + j, w, flow: w * x[i], kind: 0, age: 1e9 }); }
      for (let k = 0; k < nOut; k++) { const w = v.W2[k * H + j]; wires.push({ a: 'h' + j, b: 'O' + k, w, flow: w * v.h[j], kind: 0, age: 1e9 }); }
    }
    return { nodes, byIdx: new Map(nodes.map((n) => [n.i, n])), wires: strongest(wires), v };
  }

  function targets(p, view) {
    const { W, H } = p, T = new Map(), eden = p.side === 'eden';
    const top = eden ? 34 : 16, bot = H - (eden ? 72 : 16), mid = (top + bot) / 2;
    const eyes = view.nodes.filter((n) => n.kind === 'eye'), ans = view.nodes.filter((n) => n.kind === 'answer');
    eyes.forEach((n, i) => T.set(n.i, { x: 22, y: top + (i * (bot - top)) / Math.max(1, eyes.length - 1) }));
    ans.forEach((n, k) => T.set(n.i, { x: W - 24, y: top + (k * (bot - top)) / Math.max(1, ans.length - 1) }));
    const hid = view.nodes.filter((n) => n.kind === 'thinking');
    if (eden) hid.sort((a, b) => a.o - b.o);
    const maxD = hid.reduce((m, n) => Math.max(m, n.d || 1), 1);
    const gap = Math.min(eden ? 24 : 14, (bot - top) / Math.max(1, hid.length - 1));
    hid.forEach((n, i) => {
      const x = maxD === 1 ? W * 0.5 : W * (0.32 + (0.36 * ((n.d || 1) - 1)) / (maxD - 1));
      T.set(n.i, { x, y: mid + (i - (hid.length - 1) / 2) * gap });
    });
    const mem = view.nodes.filter((n) => n.kind === 'ram' || n.kind === 'long-term');
    const mgap = Math.min(30, (W * 0.55) / Math.max(1, mem.length - 1));
    mem.forEach((n, i) => T.set(n.i, { x: W * 0.5 + (i - (mem.length - 1) / 2) * mgap, y: H - 28 }));
    const obs = view.nodes.find((n) => n.kind === 'observer');
    if (obs) T.set(obs.i, { x: W * 0.5 - 14, y: 15 });
    const mye = view.nodes.find((n) => n.kind === 'myelin');
    if (mye) T.set(mye.i, { x: W * 0.5 + 14, y: 15 });
    return T;
  }

  function settle(p, view) {
    const T = targets(p, view), k = reduceMotion ? 1 : 0.2;
    for (const n of view.nodes) {
      const t = T.get(n.i);
      if (!t) continue;
      let cur = p.pos.get(n.i);
      if (!cur || cur.id !== n.id) {
        const parent = n.parent && view.nodes.find((m) => m.id === n.parent);
        const from = parent && p.pos.get(parent.i);
        cur = { x: from ? from.x : t.x, y: from ? from.y : t.y, id: n.id };
        p.pos.set(n.i, cur);
      }
      cur.x += (t.x - cur.x) * k; cur.y += (t.y - cur.y) * k;
    }
  }

  function star(ctx, x, y, r) {
    ctx.beginPath();
    for (let i = 0; i < 10; i++) {
      const a = -Math.PI / 2 + (i * Math.PI) / 5, rr = i % 2 ? r * 0.45 : r;
      ctx.lineTo(x + rr * Math.cos(a), y + rr * Math.sin(a));
    }
    ctx.closePath();
  }

  function drawWires(p, view, side) {
    const { ctx, pos } = p;
    // myelin sheaths: a soft halo under each wrapped wire
    ctx.setLineDash([]);
    for (const w of view.wires) {
      if (!(w.sheath > 0.15)) continue;
      const a = pos.get(w.a), b = pos.get(w.b);
      if (!a || !b) continue;
      ctx.globalAlpha = 0.12 + 0.35 * w.sheath; ctx.strokeStyle = C.eden; ctx.lineWidth = 2 + 4 * w.sheath;
      ctx.beginPath(); ctx.moveTo(a.x, a.y); ctx.lineTo(b.x, b.y); ctx.stroke();
    }
    let dash = null;
    for (const w of view.wires) {
      const a = pos.get(w.a), b = pos.get(w.b);
      if (!a || !b) continue;
      let alpha = Math.min(0.7, 0.03 + Math.abs(w.w) * 0.2);
      if (Math.abs(w.flow) > 0.05) alpha = Math.min(0.9, alpha * 1.8 + 0.05);
      const trial = w.kind === 3 || ((w.kind === 2 || w.kind === 5) && w.age < 300);
      const want = trial ? 'd' : 's';
      if (want !== dash) { ctx.setLineDash(trial ? [3, 3] : []); dash = want; }
      ctx.globalAlpha = alpha;
      ctx.strokeStyle = w.w >= 0 ? C['wire-pos'] : C['wire-neg'];
      ctx.lineWidth = w.kind === 4 ? 2.4 : 1;
      ctx.beginPath(); ctx.moveTo(a.x, a.y); ctx.lineTo(b.x, b.y); ctx.stroke();
    }
    ctx.setLineDash([]);
    // a memory that fired draws a line to the answer it pushes
    if (side === 'eden' && view.matched) {
      const memNode = view.nodes.find((n) => n.id === view.matched || n.id === view.matchedBank);
      const entry = memNode && (memNode.mem || (memNode.bank && memNode.bank.entries.find((e) => e.id === view.matched)));
      const target = entry && view.nodes.find((n) => n.kind === 'answer' && n.ans === entry.y);
      const a = memNode && pos.get(memNode.i), b = target && pos.get(target.i);
      if (a && b) { ctx.globalAlpha = 0.95; ctx.strokeStyle = C.eden; ctx.lineWidth = 2; ctx.beginPath(); ctx.moveTo(a.x, a.y); ctx.lineTo(b.x, b.y); ctx.stroke(); }
    }
  }

  function drawNode(p, n, view, t, side) {
    const { ctx } = p, q = p.pos.get(n.i), color = C[side];
    if (!q) return;
    ctx.globalAlpha = 1;
    if (n.kind === 'eye') {
      ctx.beginPath(); ctx.arc(q.x, q.y, 6.5, 0, Math.PI * 2);
      ctx.fillStyle = n.a > 0.5 ? C['lamp-on'] : C['lamp-off']; ctx.fill(); ctx.lineWidth = 1; ctx.strokeStyle = C.line; ctx.stroke();
    } else if (n.kind === 'thinking') {
      const r = side === 'eden' ? 5.5 : view.nodes.length > 200 ? 2 : 4.5;
      ctx.beginPath(); ctx.arc(q.x, q.y, r, 0, Math.PI * 2);
      ctx.fillStyle = C.panel; ctx.fill();
      ctx.globalAlpha = 0.15 + 0.85 * Math.min(1, Math.abs(n.a));
      ctx.fillStyle = n.a >= 0 ? color : C['wire-neg']; ctx.fill();
      ctx.globalAlpha = 1; ctx.lineWidth = 1; ctx.strokeStyle = C.line; ctx.stroke();
      if (n.path) { ctx.beginPath(); ctx.arc(q.x, q.y, r + 3, 0, Math.PI * 2); ctx.lineWidth = 2; ctx.strokeStyle = color; ctx.stroke(); }
      if (n.anchor) { ctx.globalAlpha = 0.35 + 0.65 * (n.alpha || 0); ctx.beginPath(); ctx.arc(q.x, q.y, r + 1.5, 0, Math.PI * 2); ctx.lineWidth = 2.2; ctx.strokeStyle = '#d4a017'; ctx.stroke(); ctx.globalAlpha = 1; }
      if (side === 'eden' && n.tier === 0) { ctx.globalAlpha = 0.7; ctx.beginPath(); ctx.arc(q.x, q.y, r + 1.2, 0, Math.PI * 2); ctx.lineWidth = 1.4; ctx.strokeStyle = '#00d2ff'; ctx.stroke(); ctx.globalAlpha = 1; }
      if (n.tour) { ctx.setLineDash([2, 3]); ctx.beginPath(); ctx.arc(q.x, q.y, r + 6, 0, Math.PI * 2); ctx.lineWidth = 1.2; ctx.strokeStyle = C['ink-2']; ctx.stroke(); ctx.setLineDash([]); }
      const age = view.v.lesson - (n.born || 0);
      if (side === 'eden' && n.parent && age < 60 && !reduceMotion) {
        ctx.globalAlpha = 1 - age / 60; ctx.beginPath(); ctx.arc(q.x, q.y, r + 4 + age * 0.3, 0, Math.PI * 2); ctx.lineWidth = 2; ctx.strokeStyle = color; ctx.stroke(); ctx.globalAlpha = 1;
      }
      if (side === 'eden' && view.nodes.length < 70) { ctx.fillStyle = C.muted; ctx.font = '9px "IBM Plex Mono", ui-monospace, monospace'; ctx.textAlign = 'left'; ctx.fillText(n.id, q.x + r + 3, q.y - r - 1); }
    } else if (n.kind === 'ram' || n.kind === 'long-term') {
      const s = 7, on = n.a > 0;
      ctx.beginPath();
      if (n.kind === 'ram') { ctx.moveTo(q.x, q.y - s); ctx.lineTo(q.x + s, q.y); ctx.lineTo(q.x, q.y + s); ctx.lineTo(q.x - s, q.y); ctx.closePath(); }
      else ctx.rect(q.x - s, q.y - s, s * 2, s * 2);
      ctx.fillStyle = on ? color : C.panel; ctx.fill(); ctx.lineWidth = 1.5; ctx.strokeStyle = color; ctx.stroke();
      if (n.bank) { const f = n.bank.entries.length / n.bank.cap; ctx.globalAlpha = 0.5; ctx.fillStyle = color; ctx.fillRect(q.x - s, q.y + s - 2 * s * f, 2 * s, 2 * s * f); ctx.globalAlpha = 1; }
    } else if (n.kind === 'myelin') {
      ctx.beginPath();
      for (let i = 0; i < 6; i++) { const a = Math.PI / 6 + (i * Math.PI) / 3; ctx.lineTo(q.x + 8 * Math.cos(a), q.y + 8 * Math.sin(a)); }
      ctx.closePath(); ctx.fillStyle = C.panel; ctx.fill();
      ctx.globalAlpha = 0.55; ctx.fillStyle = color; ctx.fill(); ctx.globalAlpha = 1;
      ctx.lineWidth = 1.5; ctx.strokeStyle = color; ctx.stroke();
    } else if (n.kind === 'observer') {
      star(ctx, q.x, q.y, 9);
      ctx.fillStyle = C.panel; ctx.fill();
      ctx.globalAlpha = 0.25 + 0.75 * Math.min(1, n.a || 0); ctx.fillStyle = color; ctx.fill(); ctx.globalAlpha = 1;
      ctx.lineWidth = 1.5; ctx.strokeStyle = color; ctx.stroke();
    } else if (n.kind === 'answer') {
      const r = 9;
      ctx.beginPath(); ctx.arc(q.x, q.y, r, 0, Math.PI * 2); ctx.fillStyle = C.panel; ctx.fill();
      ctx.globalAlpha = Math.min(1, n.a); ctx.fillStyle = color; ctx.fill(); ctx.globalAlpha = 1;
      const pred = view.pred;
      ctx.lineWidth = n.ans === pred ? 2.2 : 1; ctx.strokeStyle = n.ans === pred ? C.ink : C.line; ctx.stroke();
      ctx.fillStyle = n.a > 0.55 ? C['btn-ink'] : C.ink;
      ctx.font = '600 10px "IBM Plex Mono", ui-monospace, monospace'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
      ctx.fillText(String(n.ans), q.x, q.y + 0.5); ctx.textBaseline = 'alphabetic';
      if (S.state && S.state.ex && n.ans === S.state.ex.y) {
        ctx.fillStyle = C.ink; ctx.beginPath(); ctx.moveTo(q.x - r - 3, q.y); ctx.lineTo(q.x - r - 9, q.y - 4); ctx.lineTo(q.x - r - 9, q.y + 4); ctx.closePath(); ctx.fill();
      }
    }
  }

  function drawParticles(p, view, t) {
    const { ctx, pos } = p, v = view.v;
    ctx.globalAlpha = 0.9; ctx.fillStyle = C.nite;
    v.nites.forEach((idx, k) => {
      const q = pos.get(idx);
      if (!q) return;
      const a = k * 2.399 + (reduceMotion ? 0 : t * 0.0012 * (1 + (k % 3) * 0.4)), rr = 9 + (k % 4) * 2.2;
      ctx.beginPath(); ctx.arc(q.x + rr * Math.cos(a), q.y + rr * Math.sin(a), 1.9, 0, Math.PI * 2); ctx.fill();
    });
    const f = reduceMotion ? 1 : Math.min(1, (performance.now() - S.stateAt) / 350);
    ctx.fillStyle = C.memnite; ctx.strokeStyle = C.eden; ctx.lineWidth = 1.2;
    for (const m of v.memnites) {
      const at = pos.get(m.at), from = m.from >= 0 ? pos.get(m.from) : null;
      if (!at) continue;
      const x = from ? from.x + (at.x - from.x) * f : at.x, y = from ? from.y + (at.y - from.y) * f : at.y;
      ctx.beginPath(); ctx.moveTo(x, y - 5); ctx.lineTo(x + 4, y); ctx.lineTo(x, y + 5); ctx.lineTo(x - 4, y); ctx.closePath(); ctx.fill(); ctx.stroke();
    }
    ctx.globalAlpha = 1;
  }

  function draw(p, t) {
    const view = p.view;
    if (!view) return;
    sizeCanvas(p);
    if (!p.W) return;
    settle(p, view);
    const { ctx, W, H } = p;
    ctx.clearRect(0, 0, W, H);
    ctx.lineCap = 'round';
    if (p.side === 'eden') {
      ctx.globalAlpha = 1; ctx.strokeStyle = C.grid; ctx.lineWidth = 1;
      ctx.beginPath(); ctx.moveTo(46, H - 50); ctx.lineTo(W - 46, H - 50); ctx.stroke();
      ctx.fillStyle = C.muted; ctx.font = '10px "IBM Plex Mono", ui-monospace, monospace'; ctx.textAlign = 'left';
      ctx.fillText('MEMORY', 46, H - 38);
    }
    drawWires(p, view, p.side);
    for (const n of view.nodes) drawNode(p, n, view, t, p.side);
    if (p.side === 'eden') drawParticles(p, view, t);
  }

  function hover(p, e) {
    if (!p.view) return;
    const r = p.canvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
    let best = null, bd = 14 * 14;
    for (const n of p.view.nodes) {
      const q = p.pos.get(n.i);
      if (!q) continue;
      const d = (q.x - x) ** 2 + (q.y - y) ** 2;
      if (d < bd) { bd = d; best = n; }
    }
    if (!best) { p.tip.hidden = true; return; }
    p.tip.textContent = describe(p, best);
    p.tip.hidden = false;
    p.tip.style.left = Math.min(Math.max(8, x + 14), r.width - p.tip.offsetWidth - 8) + 'px';
    p.tip.style.top = Math.max(0, y - p.tip.offsetHeight - 10) + 'px';
  }

  function describe(p, n) {
    if (n.kind === 'eye') return `Eye ${n.id.slice(1)}: ${n.a > 0.5 ? 'lit' : 'dark'}`;
    if (n.kind === 'answer') return `Answer ${n.ans}: ${Math.round(n.a * 100)}% sure`;
    if (n.kind === 'observer') return 'Observer: watches reward and writes DNA instructions (see "Observer\'s instructions").';
    if (n.kind === 'myelin') return `Myelin neuron: ${fmtN(p.view.v.stats.sheath_wraps)} wraps, ${fmtN(p.view.v.stats.sheath_thins)} thinned after mistakes`;
    if (n.mem) return `${n.mem.id} (RAM) · pattern ${n.mem.key} → ${n.mem.y} · used ${n.mem.hits}× · forgets in ${n.mem.ttl} lessons`;
    if (n.bank) return `${n.id} (long-term) · ${n.bank.entries.length}/${n.bank.cap} entries`;
    if (p.side === 'std') return `Thinking neuron ${n.j + 1} of ${p.view.v.hidden} · fixed wiring · activity ${n.a.toFixed(2)}`;
    const tierLabel = n.tier === 1 ? 'QuantState Hybrid' : (n.tier === 0 ? 'Pure Plastic Flow' : 'Memory');
    return `${n.id} · gen ${n.g}${n.parent ? ` · ${n.variant === 'mitosis' ? 'mitosis child of' : 'bud of'} ${n.parent} (${n.variant})` : ''} · [${tierLabel}] · signal ${Math.round((n.signal || 0) * 100)}%${n.mitosis ? ` · mitosis gen ${n.mitosis}` : ''} · ${n.nites || 0} nodenites · act ${n.a.toFixed(2)}${n.anchor ? ` · anchor ans ${n.ay}, familiarity ${Math.round((n.alpha || 0) * 100)}%` : ' · 0% anchor lock'}`;
  }

  // ---------- state → page ----------

  function renderArena() {
    const arena = document.querySelector('.arena');
    if (!arena) return;
    const solo = S.config.solo || (S.state && S.state.config ? S.state.config.solo : 'both');
    arena.classList.toggle('solo-eden', solo === 'eden');
    arena.classList.toggle('solo-std', solo === 'std');
    if (panels.eden) sizeCanvas(panels.eden);
    if (panels.std) sizeCanvas(panels.std);
  }

  const isCounting = () => S.state && S.state.task.counting;
  const hold = () => (S.state ? S.state.config.hold * S.state.config.eval_every : 50);
  function reachText(side) {
    const sd = S.state && S.state.sides ? S.state.sides[side] : null;
    if (!sd) return '—';
    if (!isCounting()) return `${sd.per.filter((v) => v !== null && v >= S.state.config.pass).length} of ${sd.per.filter((v) => v !== null).length}`;
    return sd.reach >= (S.state.task.name === 'recite' ? 1 : 0) ? String(sd.reach) : 'not yet';
  }
  const NAME = { eden: 'Eden', std: 'The standard AI' };
  function progress(side) {
    const sd = S.state && S.state.sides ? S.state.sides[side] : null, n = NAME[side];
    if (!sd) return `${n} is off (solo mode).`;
    if (sd.streak > 0) return `${n} has full marks and has held them for ${sd.streak * S.state.config.eval_every} of ${hold()} lessons.`;
    if (sd.first) return `${n} first got full marks at lesson ${fmtN(sd.first.lesson)}, then slipped.`;
    return isCounting() ? `${n} can count to ${reachText(side)}.` : `${n} passes ${reachText(side)} answers.`;
  }
  function statusText() {
    const s = S.state;
    if (!s || !s.sides) return '';
    const e = s.sides.eden ? s.sides.eden.result : null;
    const d = s.sides.std ? s.sides.std.result : null;
    if (!s.lesson) return `Both brains start knowing nothing. To win, a brain needs full marks for ${hold()} lessons in a row.`;
    if (e && d) {
      if (e.lesson === d.lesson) return `Tie at lesson ${fmtN(e.lesson)}.`;
      const [w, l, wn, ln] = e.lesson < d.lesson ? [e, d, 'Eden', 'The standard AI'] : [d, e, 'The standard AI', 'Eden'];
      return `${wn} wins: full marks held by lesson ${fmtN(w.lesson)}. ${ln} by lesson ${fmtN(l.lesson)}, ${fmtN(l.lesson - w.lesson)} lessons later. Resume keeps training.`;
    }
    if (e || d) return `${e ? 'Eden' : 'The standard AI'} wins: full marks held by lesson ${fmtN((e || d).lesson)}. ${progress(e ? 'std' : 'eden')}`;
    if (!s.sides.std) return progress('eden');
    if (!s.sides.eden) return progress('std');
    return `${progress('eden')} ${progress('std')}`;
  }

  function renderLesson() {
    const s = S.state, ex = s.ex, lamps = $('#lamps');
    $('#lesson-no').textContent = `Lesson ${fmtN(s.lesson)}`;
    $('#race-no').textContent = `Race #${s.config.seed} · ${s.task.name} · ${s.config.mode === 'reward' ? 'only right or wrong' : 'told the answer'}`;
    const n = s.task.n_in;
    if (lamps.childElementCount !== n) { lamps.textContent = ''; for (let i = 0; i < n; i++) { const d = document.createElement('span'); d.className = 'lamp'; lamps.appendChild(d); } }
    [...lamps.children].forEach((d, i) => d.classList.toggle('on', !!(ex && ex.x[i] > 0.5)));
    $('#prompt-text').textContent = !ex ? 'Waiting for the first lesson'
      : s.task.name === 'lights' ? `How many lights are on? Right answer: ${ex.y}`
      : s.task.name === 'recite' ? `What comes after ${ex.y - 1}? Right answer: ${ex.y}` : `Inputs ${ex.key}. Right answer: ${ex.y}`;
    for (const side of ['eden', 'std']) {
      const el = $(side === 'eden' ? '#ans-eden' : '#ans-std');
      const sd = s.sides ? s.sides[side] : null;
      const who = side === 'eden' ? 'Eden' : 'Standard AI';
      el.textContent = '';
      if (!sd) { el.textContent = `${who}: off (solo mode)`; continue; }
      if (!ex) { el.textContent = `${who}: no answer yet`; continue; }
      el.append(sd.answer < 0 ? `${who} had no answer ` : `${who} said ${sd.answer} `);
      const m = document.createElement('span'); m.className = sd.correct ? 'ok' : 'no'; m.textContent = sd.correct ? '✓ right' : '✗ wrong';
      el.appendChild(m);
    }
    $('#status').textContent = statusText();
  }

  function renderMeter(side) {
    const s = S.state;
    if (!s) return;
    const sd = s.sides ? s.sides[side] : null;
    const box = $('#cells-' + side);
    if (!sd) {
      $('#reach-lbl-' + side).textContent = 'Status';
      $('#reach-' + side).textContent = 'off';
      $('#best-' + side).textContent = '';
      $('#foot-' + side).textContent = 'Paused in solo mode';
      $('#count-' + side).textContent = 'off';
      if (box) box.textContent = '';
      return;
    }
    const n = s.task.n_out;
    if (box.childElementCount !== n) {
      box.textContent = ''; box.style.setProperty('--n', n);
      for (let k = 0; k < n; k++) {
        const cell = document.createElement('div'); cell.className = 'cell';
        const tube = document.createElement('div'); tube.className = 'tube';
        const fill = document.createElement('div'); fill.className = 'fill';
        const lab = document.createElement('span'); lab.className = 'n'; lab.textContent = k;
        tube.appendChild(fill); cell.append(tube, lab); box.appendChild(cell);
      }
    }
    [...box.children].forEach((cell, k) => {
      let v = sd.per[k];
      if (s.task.name === 'recite' && k === 0) v = 1;
      cell.querySelector('.fill').style.height = (v === null ? 0 : v * 100) + '%';
      cell.classList.toggle('pass', v !== null && v >= (s.task.name === 'recite' ? 1 : s.config.pass));
    });
    $('#reach-lbl-' + side).textContent = isCounting() ? 'Can count to now' : 'Answers passing';
    const txt = reachText(side), el = $('#reach-' + side);
    el.textContent = txt; el.classList.toggle('small', txt === 'not yet');
    $('#best-' + side).textContent = sd.first ? `Full marks first at lesson ${fmtN(sd.first.lesson)}` : isCounting() && sd.best >= 0 ? `Best so far: ${sd.best}` : '';
    const kept = sd.stability === null || sd.stability === undefined ? '' : ` · kept full marks on ${Math.round(sd.stability * 100)}% of checks since`;
    $('#foot-' + side).textContent = `Right on ${sd.recent_right} of the last ${sd.recent_total} · test accuracy ${(sd.accuracy * 100).toFixed(1)}% · ${fmtN(sd.updates)} learning steps${sd.result ? ` · held full marks by lesson ${fmtN(sd.result.lesson)}` : ''}${kept}`;
    const chip = $('#count-' + side);
    const capVal = side === 'eden' ? (s.config.eden_cap || s.config.cap) : (s.config.std_cap || s.config.cap);
    chip.textContent = sd.result ? `✓ won the hold at ${fmtN(sd.result.lesson)}` : `${sd.neurons} / ${s.task.n_in + s.task.n_out + capVal} neurons`;
    chip.classList.toggle('win', !!sd.result);
  }

  function li(t, text, src) {
    const el = document.createElement('li');
    const a = document.createElement('span'); a.className = 't'; a.textContent = '#' + fmtN(t);
    const b = document.createElement('span'); b.className = 'x';
    if (src) { const s = document.createElement('span'); s.className = 'src'; s.textContent = src; b.appendChild(s); }
    b.append(text);
    el.append(a, b);
    return el;
  }

  function renderInner() {
    if (!S.views || !S.views.eden || !S.views.eden.v || !S.state || !S.state.sides || !S.state.sides.eden) return;
    const v = S.views.eden.v, s = S.state, sd = s.sides.eden;
    $('#base-v').textContent = v.base.toFixed(2); $('#base-bar').style.width = Math.min(100, v.base * 100) + '%';
    $('#nite-v').textContent = `${v.nites.length} (making ${v.nite_prod.toFixed(2)}/lesson)`; $('#nite-bar').style.width = Math.min(100, (v.nites.length / 40) * 100) + '%';
    const rew = sd.recent_total ? sd.recent_right / sd.recent_total : 0;
    $('#rew-v').textContent = `${Math.round(rew * 100)}%`; $('#rew-bar').style.width = rew * 100 + '%';
    const pills = $('#pills'); pills.textContent = '';
    const pill = (text, cls) => { const p = document.createElement('span'); p.className = 'chip ' + (cls || ''); p.textContent = text; pills.appendChild(p); };
    if (v.calm) pill('calm: rewiring paused', 'win');
    if (s.config.mode === 'reward' && v.reward_ema < 0.5 && s.config.ideas.observer) pill('holding off on rebuilding', 'warn');
    if (!v.calm && !(s.config.mode === 'reward' && v.reward_ema < 0.5)) pill('growing');
    // memory
    const ram = $('#ram'); ram.textContent = '';
    for (let i = 0; i < 6; i++) {
      const r = v.ram[i], d = document.createElement('div');
      d.className = 'slot' + (r ? '' : ' empty') + (r && r.id === v.matched ? ' hit' : '');
      if (r) {
        d.textContent = `${r.id} ${r.key} → ${r.y}`;
        const ttl = document.createElement('div'); ttl.className = 'ttl';
        const bar = document.createElement('i'); bar.style.width = Math.max(0, (r.ttl / 150) * 100) + '%';
        ttl.appendChild(bar); d.appendChild(ttl);
      } else d.textContent = 'empty';
      ram.appendChild(d);
    }
    const ltm = $('#ltm'); ltm.textContent = '';
    if (!v.ltm.length) { const p = document.createElement('p'); p.className = 'muted'; p.style.fontSize = '13px'; p.textContent = 'Empty. The observer moves RAM memories here when they come back.'; ltm.appendChild(p); }
    for (const bank of v.ltm) {
      const row = document.createElement('div');
      const lab = document.createElement('span'); lab.className = 'mono'; lab.style.fontSize = '11px'; lab.textContent = `${bank.id}: ${bank.entries.length}/${bank.cap}`;
      const cells = document.createElement('div'); cells.className = 'bank-cells';
      for (let i = 0; i < bank.cap; i++) {
        const e = bank.entries[i], c = document.createElement('span');
        if (e) { c.className = (e.absorbed ? 'absorbed' : 'full') + (e.id === v.matched ? ' hit' : ''); c.title = `${e.id} ${e.key} → ${e.y} (used ${e.hits}×${e.absorbed ? ', absorbed' : ''})`; }
        cells.appendChild(c);
      }
      row.append(lab, cells); ltm.appendChild(row);
    }
    $('#mem-chip').textContent = `${fmtN(v.stats.mem_recalls)} recalls`;
    const instr = $('#instr'); instr.textContent = '';
    if (!v.instructions.length) instr.appendChild(li(s.lesson, 'Nothing yet. The observer writes every 50 lessons.'));
    for (const x of v.instructions.slice().reverse()) instr.appendChild(li(x.t, `${x.line} → ${x.result}`, x.source));
    const log = $('#log'); log.textContent = '';
    if (!v.events.length) log.appendChild(li(s.lesson, 'Buds, memories, sleeps and shortcuts show up here.'));
    for (const e of v.events.slice().reverse().slice(0, 10)) log.appendChild(li(e.t, e.text, KIND_LABEL[e.type] || e.type));
    const st = v.stats, counts = [['Buds', st.buds], ['Buds kept', st.iso_kept + st.con_kept], ['Lost tournaments', st.buds_lost + st.parents_lost],
      ['Dormant genes', v.dormant.length], ['Genes woken', st.reexpressed], ['RAM writes', st.ram_written], ['Moved to long-term', st.ltm_stored],
      ['Absorbed in sleep', st.absorbed], ['Sleeps', st.sleeps], ['Shortcuts hardened', st.hardened], ['Myelin wraps', st.sheath_wraps], ['Mutation wires', st.mut_wires],
      ['Nodenite wires', st.nite_wires], ['Memory nites sent', st.memnites_sent], ['Observer buds / grows', `${st.observer_buds} / ${st.observer_grows}`],
      ['Merged duplicates', st.merged], ['Saved by memory tests', st.regression_saves]];
    const dl = $('#counts'); dl.textContent = '';
    for (const [label, val] of counts) {
      const d = document.createElement('div'), dt = document.createElement('dt'), dd = document.createElement('dd');
      dt.textContent = label; dd.className = 'num'; dd.textContent = typeof val === 'number' ? fmtN(val) : val;
      d.append(dt, dd); dl.appendChild(d);
    }
  }

  // ---------- reward chart ----------
  function pushHistory() {
    const s = S.state, last = S.hist[S.hist.length - 1];
    if (last && s.lesson <= last.lesson) { if (s.lesson < last.lesson) S.hist = []; else return; }
    const r = (k) => (s.sides && s.sides[k] && s.sides[k].recent_total ? s.sides[k].recent_right / s.sides[k].recent_total : 0);
    S.hist.push({ lesson: s.lesson, eden: r('eden'), std: r('std') });
    if (S.hist.length > 600) S.hist = S.hist.filter((_, i) => i % 2 === 0 || i === S.hist.length - 1);
  }

  function renderRewardChart() {
    const box = $('#reward-chart'), NS = 'http://www.w3.org/2000/svg', h = S.hist;
    const W = Math.max(300, box.clientWidth), H = 180, L = 34, R = W - 10, T = 8, B = H - 24;
    const svg = document.createElementNS(NS, 'svg');
    svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
    svg.setAttribute('role', 'img');
    svg.setAttribute('aria-label', 'Share of recent lessons each brain got right, over time');
    const el = (tag, attrs) => { const e = document.createElementNS(NS, tag); for (const k in attrs) e.setAttribute(k, attrs[k]); svg.appendChild(e); return e; };
    const maxL = h.length ? Math.max(10, h[h.length - 1].lesson) : 10;
    const X = (l) => L + (l / maxL) * (R - L), Y = (v) => B - v * (B - T);
    for (const v of [0, 0.5, 1]) {
      el('line', { x1: L, x2: R, y1: Y(v), y2: Y(v), stroke: C.grid, 'stroke-width': 1 });
      el('text', { x: L - 6, y: Y(v) + 4, 'text-anchor': 'end', fill: C.muted, 'font-size': 11, 'font-family': 'IBM Plex Mono, monospace' }).textContent = `${v * 100}%`;
    }
    el('text', { x: R, y: H - 4, 'text-anchor': 'end', fill: C.muted, 'font-size': 11, 'font-family': 'IBM Plex Mono, monospace' }).textContent = `lesson ${fmtN(maxL)}`;
    for (const k of ['std', 'eden']) {
      if (h.length < 2) continue;
      el('path', { d: h.map((p, i) => `${i ? 'L' : 'M'}${X(p.lesson).toFixed(1)},${Y(p[k]).toFixed(1)}`).join(''), fill: 'none', stroke: C[k], 'stroke-width': 2, 'stroke-linejoin': 'round', 'stroke-linecap': 'round' });
    }
    const cross = el('line', { y1: T, y2: B, stroke: C['ink-2'], 'stroke-width': 1, visibility: 'hidden' });
    const tip = box.querySelector('.tip') || Object.assign(document.createElement('div'), { className: 'tip', hidden: true });
    svg.addEventListener('pointermove', (e) => {
      if (h.length < 2) return;
      const r = svg.getBoundingClientRect(), lx = ((e.clientX - r.left) / r.width) * W;
      const lesson = ((lx - L) / (R - L)) * maxL;
      let best = h[0];
      for (const p of h) if (Math.abs(p.lesson - lesson) < Math.abs(best.lesson - lesson)) best = p;
      cross.setAttribute('x1', X(best.lesson)); cross.setAttribute('x2', X(best.lesson)); cross.setAttribute('visibility', 'visible');
      tip.textContent = `Lesson ${fmtN(best.lesson)} · Eden ${Math.round(best.eden * 100)}% · Standard ${Math.round(best.std * 100)}%`;
      tip.hidden = false;
      tip.style.left = Math.min((X(best.lesson) / W) * r.width + 10, r.width - tip.offsetWidth - 4) + 'px';
      tip.style.top = '0px';
    });
    svg.addEventListener('pointerleave', () => { cross.setAttribute('visibility', 'hidden'); tip.hidden = true; });
    box.textContent = '';
    box.append(svg, tip);
  }

  // ---------- Super Max scoreboard: numbers only, no network drawing ----------
  function renderBoard() {
    const box = $('#supermax-board');
    if (!box || !S.state) return;
    const s = S.state, row = (side) => {
      const sd = s.sides && s.sides[side];
      if (!sd) return `<tr><td>${NAME[side]}</td><td colspan="5" class="muted">off (solo)</td></tr>`;
      const rec = sd.recent_total ? Math.round((sd.recent_right / sd.recent_total) * 100) + '%' : '–';
      return `<tr><td><span class="dot ${side}"></span>${NAME[side]}</td><td>${(sd.accuracy * 100).toFixed(1)}%</td><td>${rec}</td><td>${reachText(side)}</td>` +
        `<td>${sd.first ? fmtN(sd.first.lesson) : '–'}</td><td>${sd.result ? '✓ ' + fmtN(sd.result.lesson) : '–'}</td><td>${fmtN(sd.neurons)}</td></tr>`;
    };
    const es = s.eden_stats;
    const quant = es ? ` · fixed cores set ${fmtN(es.anchors_set || 0)}, released ${fmtN(es.anchors_released || 0)}, bunch wires ${fmtN(es.bunch_wires || 0)}` : '';
    box.innerHTML = `<div class="sm-head"><strong>⚡ Super Max</strong><span class="num">Lesson ${fmtN(s.lesson)} · ~${fmtN(Math.round(S.rate || 0))} lessons/s · drawing off</span></div>` +
      `<p class="sm-win">${statusText()}</p>` +
      `<table class="sm-table"><tr><th>Brain</th><th>Test acc</th><th>Last 100</th><th>${isCounting() ? 'Counts to' : 'Passing'}</th><th>First full marks</th><th>Won hold</th><th>Neurons</th></tr>${row('eden')}${row('std')}</table>` +
      `<p class="muted" style="font-size:12px">Network views, DNA refresh and animation are paused for speed${quant}. Pick another speed to see the brains again.</p>`;
  }

  function onState(state) {
    S.state = state;
    S.stateAt = performance.now();
    const ex = state.ex ? state.ex.x : new Array(state.task.n_in).fill(0);
    const vEden = state.views ? state.views.eden : null;
    const vStd = state.views ? state.views.std : null;
    S.views = {
      eden: vEden ? edenView(vEden) : null,
      std: vStd ? stdView(vStd, ex, state.task.n_out) : null
    };
    if (S.views.eden && state.sides && state.sides.eden) S.views.eden.pred = state.sides.eden.answer;
    if (S.views.std && state.sides && state.sides.std) S.views.std.pred = state.sides.std.answer;
    panels.eden.view = S.views.eden;
    panels.std.view = S.views.std;
    renderLesson(); renderMeter('eden'); renderMeter('std'); renderInner();
    if (isSuper()) renderBoard();
    pushHistory();
    if (!S.lastChart || performance.now() - S.lastChart > 500) { renderRewardChart(); S.lastChart = performance.now(); }
    if (!S.sawDone && state.done && state.lesson > 0) { S.sawDone = true; setRunning(false); saveRace('finished'); }
  }

  // ---------- saving runs where Claude can read them (only inside the claude.ai viewer) ----------
  let store = null;
  function connectStore() {
    if (LOCAL && window.claude && typeof window.claude.use === 'function') {
      window.claude.use('db').then((db) => { store = db; showSaved(db ? 'Your finished races and batches are saved so Claude can read them.' : ''); }, () => {});
    }
  }
  function showSaved(text) { const el = $('#saved'); if (el) { el.textContent = text; el.hidden = !text; } }
  function raceRecord(reason) {
    const s = S.state, v = S.views && S.views.eden ? S.views.eden.v : null;
    const sides = {};
    for (const [k, sd] of Object.entries(s.sides))
      sides[k] = { reach: sd.reach, best: sd.best, accuracy: sd.accuracy, first: sd.first, result: sd.result, stability: sd.stability,
        neurons: sd.neurons, updates: sd.updates, seconds: sd.seconds, recent_right: sd.recent_right };
    return { kind: 'race', reason, saved_at: new Date().toISOString(), lesson: s.lesson, task: s.task.name, config: s.config, sides,
      eden_stats: s.eden_stats, events: v ? v.events : [], instructions: v ? v.instructions : [] };
  }
  async function saveRace(reason) {
    if (!store || !S.state || !S.state.lesson || S.state.lesson === S.savedLesson) return;
    S.savedLesson = S.state.lesson;
    try {
      await store.doc(`races/${S.raceKey}`).set(raceRecord(reason));
      showSaved(`Saved for Claude at lesson ${fmtN(S.state.lesson)} (${reason}).`);
    } catch (e) { showSaved('Could not save this race: ' + (e.message || e.code)); }
  }
  async function saveBatch(cfg, res) {
    if (!store) return;
    try {
      await store.collection('batches').add({ kind: 'batch', saved_at: new Date().toISOString(), config: cfg, summary: res.summary, rows: res.rows });
      showSaved(`Saved these ${res.rows.length} races for Claude.`);
    } catch (e) { showSaved('Could not save the batch: ' + (e.message || e.code)); }
  }

  // ---------- race lifecycle ----------
  function setRunning(on) {
    if (S.running && !on) saveRace('paused');
    S.running = on;
    $('#play').textContent = on ? 'Pause' : S.state && S.state.lesson ? 'Resume' : 'Start race';
  }

  async function newRace() {
    if (S.state) await saveRace('replaced by a new race');
    S.raceKey = `${new Date().toISOString().replace(/[^0-9]/g, '').slice(0, 14)}-${S.config.task}-${S.config.seed}`;
    S.savedLesson = 0;
    const old = S.raceId;
    const cfg = { ...S.config };
    if (!cfg.dataset) delete cfg.dataset;
    const created = await api('POST', '/api/races', cfg);
    S.raceId = created.id;
    S.hist = []; S.sawDone = false;
    for (const p of Object.values(panels)) p.pos.clear();
    onState(await api('GET', `/api/races/${S.raceId}?detail=view`));
    refreshDNA();
    fillApiExample();
    if (old) api('DELETE', `/api/races/${old}`).catch(() => {});
  }

  async function change(liveChanges, needsNew) {
    try {
      showError(null);
      if (needsNew || S.keep === 'new') { const was = S.running; await newRace(); setRunning(was); return; }
      await api('POST', `/api/races/${S.raceId}/settings`, liveChanges);
      if (liveChanges.task) { S.hist = []; S.sawDone = false; }
      onState(await api('GET', `/api/races/${S.raceId}?detail=view`));
    } catch (e) { showError(e); }
  }

  async function pump() {
    if (S.inflight || !S.raceId) return;
    const n = Math.min(isSuper() ? SUPER_PER_REQ : MAX_PER_REQ, Math.floor(S.acc));
    if (n < 1) return;
    S.inflight = true;
    S.acc -= n;
    try {
      const t0 = performance.now();
      const res = await api('POST', `/api/races/${S.raceId}/step`, { lessons: n, detail: isSuper() ? 'summary' : 'view' });
      S.rate = n / Math.max(0.001, (performance.now() - t0) / 1000);
      onState(res.state);
    } catch (e) { showError(e); setRunning(false); }
    S.inflight = false;
  }

  async function refreshDNA() {
    if (!S.raceId) return;
    S.dnaAt = performance.now();
    try {
      const pre = $('#dna'), top = pre.scrollTop;
      pre.textContent = await api('GET', `/api/races/${S.raceId}/dna`);
      pre.scrollTop = top;
    } catch (e) { /* the next refresh retries */ }
  }

  function frame(t) {
    const dt = S.lastT ? Math.min(0.1, (t - S.lastT) / 1000) : 0;
    S.lastT = t;
    if (S.running) {
      S.acc = Math.min(S.acc + dt * SPEEDS[S.speedKey], SPEEDS[S.speedKey] * 0.5 + 1);
      pump();
      if (!isSuper() && performance.now() - S.dnaAt > 1500) refreshDNA();
    }
    if (!isSuper()) { draw(panels.eden, t); draw(panels.std, t); }
    requestAnimationFrame(frame);
  }

  // ---------- ask the brains ----------
  function buildAsk() {
    const box = $('#ask-lamps'), task = S.state.task;
    box.textContent = '';
    $('#ask-x-row').hidden = task.name === 'lights' || task.name === 'recite';
    box.hidden = !$('#ask-x-row').hidden;
    if (!box.hidden) {
      for (let i = 0; i < 10; i++) {
        const b = document.createElement('button'); b.type = 'button'; b.className = 'lamp' + (S.ask[i] ? ' on' : ''); b.setAttribute('aria-label', `Lamp ${i}`); b.setAttribute('aria-pressed', String(!!S.ask[i]));
        b.addEventListener('click', () => {
          if (task.name === 'recite') S.ask = S.ask.map((_, j) => (j === i ? 1 : 0));
          else S.ask[i] = S.ask[i] ? 0 : 1;
          buildAsk();
        });
        box.appendChild(b);
      }
    }
    $('#teach-y').max = task.n_out - 1;
  }
  function askBody() {
    const t = S.state.task.name;
    if (t === 'lights') return { key: S.ask.map((v) => (v ? '1' : '0')).join('') };
    if (t === 'recite') return { x: S.ask.slice() };
    return { x: $('#ask-x').value.split(',').map(Number) };
  }
  async function doAsk() {
    try {
      showError(null);
      const res = await api('POST', `/api/races/${S.raceId}/predict`, askBody());
      const out = $('#ask-out'); out.textContent = '';
      for (const side of ['eden', 'std']) {
        const r = res[side], d = document.createElement('div'); d.className = 'who'; d.style.setProperty('--side', C[side]);
        const l = document.createElement('span'); l.className = 'lbl'; l.textContent = side === 'eden' ? 'Eden says' : 'Standard AI says';
        const a = document.createElement('strong'); a.textContent = r.answer < 0 ? '?' : r.answer;
        const probs = document.createElement('div'); probs.className = 'probs';
        for (const p of r.p) { const i = document.createElement('i'); i.style.height = Math.max(1, p * 100) + '%'; probs.appendChild(i); }
        const note = document.createElement('p'); note.className = 'muted'; note.style.fontSize = '12px';
        note.textContent = side === 'eden' ? (r.memory ? `memory ${r.memory} fired · wiring alone says ${r.wiring_alone}` : `no memory for this pattern · wiring alone says ${r.wiring_alone}`) : 'bars: how sure it is of each answer';
        d.append(l, a, probs, note); out.appendChild(d);
      }
    } catch (e) { showError(e); }
  }
  async function doTeach() {
    try {
      showError(null);
      const y = Number($('#teach-y').value);
      onState((await api('POST', `/api/races/${S.raceId}/teach`, { examples: [{ ...askBody(), y }] }), await api('GET', `/api/races/${S.raceId}?detail=view`)));
      doAsk();
    } catch (e) { showError(e); }
  }

  // ---------- API console ----------
  function fillApiExample() {
    const sel = $('#api-ex'), eps = S.info ? S.info.endpoints : [];
    if (!sel.childElementCount) {
      eps.forEach((e, i) => { const o = document.createElement('option'); o.value = i; o.textContent = `${e.method} ${e.path} — ${e.does}`; sel.appendChild(o); });
      sel.addEventListener('change', fillApiExample);
      sel.value = String(Math.max(0, eps.findIndex((e) => e.path.endsWith('/predict'))));
    }
    const e = eps[+sel.value];
    if (!e) return;
    $('#api-method').value = e.method;
    $('#api-path').value = e.path.replace('{id}', S.raceId || 'r1');
    $('#api-body').value = e.body ? JSON.stringify(e.body, null, 1) : '';
    curlLine();
  }
  function curlLine() {
    const m = $('#api-method').value, path = $('#api-path').value, body = $('#api-body').value.trim();
    const origin = LOCAL ? 'http://127.0.0.1:8765' : location.origin;
    $('#api-curl').textContent = `${LOCAL ? 'Same request against python run.py gui: ' : ''}curl -s ${m === 'GET' ? '' : `-X ${m} `}${origin}${path}${body && m !== 'GET' ? ` -d '${body.replace(/\s+/g, ' ')}'` : ''}`;
  }
  async function sendApi() {
    const out = $('#api-out');
    out.hidden = false;
    try {
      const m = $('#api-method').value, raw = $('#api-body').value.trim();
      const res = await api(m, $('#api-path').value, m === 'GET' || !raw ? undefined : JSON.parse(raw));
      const text = typeof res === 'string' ? res : JSON.stringify(res, null, 1);
      out.textContent = text.length > 30000 ? text.slice(0, 30000) + '\n… (cut for display)' : text;
      if (S.raceId) onState(await api('GET', `/api/races/${S.raceId}?detail=view`));
    } catch (e) { out.textContent = 'error: ' + e.message; }
  }

  // ---------- DNA instructions ----------
  function buildDnaChips() {
    const box = $('#dna-chips');
    for (const ins of S.info.dna_instructions) {
      const b = document.createElement('button'); b.type = 'button'; b.textContent = ins.syntax.split(' ')[0]; b.title = `${ins.syntax}: ${ins.effect}`;
      b.addEventListener('click', () => { const ta = $('#dna-in'); ta.value = (ta.value.trim() ? ta.value.trim() + '\n' : '') + ins.syntax; ta.focus(); });
      box.appendChild(b);
    }
  }
  async function runDna() {
    const out = $('#dna-out');
    out.hidden = false;
    try {
      const res = await api('POST', `/api/races/${S.raceId}/dna`, { instructions: $('#dna-in').value });
      out.textContent = res.results.map((r) => `${r.ok ? '✓' : '✗'} ${r.line}  →  ${r.message}`).join('\n') || 'No instructions found.';
      onState(await api('GET', `/api/races/${S.raceId}?detail=view`));
      refreshDNA();
    } catch (e) { out.textContent = 'error: ' + e.message; }
  }

  // ---------- many races ----------
  const SERIES = [['eden', 'Eden (all ideas)'], ['std', 'Standard AI'], ['ctrl', 'Eden with ideas off']];
  const showMed = (m) => (m === null || !Number.isFinite(m) ? "didn't finish" : fmtN(m));
  async function runBatch() {
    const btn = $('#batch'), prog = $('#batch-progress'), n = Math.max(2, Math.min(200, +$('#batch-n').value || 20));
    btn.disabled = true; prog.textContent = `running ${n} races…`;
    try {
      const cfg = { ...S.config, control: true };
      delete cfg.seed;
      if (!cfg.dataset) delete cfg.dataset;
      S.batch = await api('POST', '/api/batch', { config: cfg, races: n });
      renderBatch();
      saveBatch(cfg, S.batch);
      prog.textContent = '';
    } catch (e) { prog.textContent = 'error: ' + e.message; }
    btn.disabled = false;
  }
  function renderBatch() {
    const res = S.batch, out = $('#batch-out');
    if (!res) return;
    out.textContent = '';
    const s = res.summary, rows = res.rows;
    const sum = document.createElement('div'); sum.className = 'summary';
    for (const [k, name] of SERIES) {
      const f = document.createElement('div'); f.className = 'fig';
      const l = document.createElement('span'); l.className = 'l'; const d = document.createElement('span'); d.className = 'dot ' + k; l.append(d, name);
      const v = document.createElement('strong'); v.className = 'num'; v.textContent = showMed(s[k].median);
      const sub = document.createElement('span'); sub.className = 's'; sub.textContent = `median lessons to hold full marks · first full marks ${showMed(s[k].median_first)}${s[k].did_not_finish ? ` · ${s[k].did_not_finish} didn't finish` : ''}`;
      f.append(l, v, sub); sum.appendChild(f);
    }
    const verdict = document.createElement('p');
    verdict.textContent = `Eden finished first in ${s.wins.eden} of ${rows.length} races, the standard AI in ${s.wins.std}${s.wins.tie ? `, ${s.wins.tie} ties` : ''}.`;
    const legend = document.createElement('div'); legend.className = 'legend';
    for (const [k, name] of SERIES) { const sp = document.createElement('span'), d = document.createElement('span'); d.className = 'dot ' + k; sp.append(d, name); legend.appendChild(sp); }
    const box = document.createElement('div'); box.className = 'chart-box'; const tip = document.createElement('div'); tip.className = 'tip'; tip.hidden = true; box.appendChild(tip);
    out.append(sum, verdict, legend, box);
    drawDots(box, tip, rows, s);
  }
  function niceStep(raw) { const p = Math.pow(10, Math.floor(Math.log10(raw))), f = raw / p; return (f <= 1 ? 1 : f <= 2 ? 2 : f <= 2.5 ? 2.5 : f <= 5 ? 5 : 10) * p; }
  function drawDots(box, tip, rows, s) {
    const NS = 'http://www.w3.org/2000/svg', W = Math.max(300, box.clientWidth), rowH = 66, top = 6, H = top + rowH * 3 + 34, L = 10, R = W - 18;
    const vals = rows.flatMap((r) => SERIES.map(([k]) => r.result[k])).filter((v) => v !== null && v !== undefined);
    const maxV = Math.max(1, ...vals), stepV = niceStep(maxV / 5), maxX = Math.ceil(maxV / stepV) * stepV;
    const X = (v) => L + (Math.min(v, maxX) / maxX) * (R - L);
    const svg = document.createElementNS(NS, 'svg'); svg.setAttribute('viewBox', `0 0 ${W} ${H}`); svg.setAttribute('role', 'img'); svg.setAttribute('aria-label', 'Lessons each brain needed, one dot per race');
    const el = (tag, a) => { const e = document.createElementNS(NS, tag); for (const k in a) e.setAttribute(k, a[k]); svg.appendChild(e); return e; };
    const axisY = top + rowH * 3;
    for (let x = 0; x <= maxX + 1e-9; x += stepV) {
      el('line', { x1: X(x), x2: X(x), y1: top, y2: axisY, stroke: C.grid, 'stroke-width': 1 });
      el('text', { x: X(x), y: axisY + 16, 'text-anchor': x === 0 ? 'start' : 'middle', fill: C.muted, 'font-size': 11, 'font-family': 'IBM Plex Mono, monospace' }).textContent = x >= 1000 ? x / 1000 + 'K' : x;
    }
    el('text', { x: R, y: axisY + 30, 'text-anchor': 'end', fill: C.muted, 'font-size': 11 }).textContent = 'lessons until it held full marks (fewer is faster)';
    SERIES.forEach(([k, name], i) => {
      const y0 = top + i * rowH, cy = y0 + 42;
      const lab = el('text', { x: L, y: y0 + 15, fill: C.ink, 'font-size': 13, 'font-weight': 700 }); lab.textContent = `${name}  `;
      const t2 = document.createElementNS(NS, 'tspan'); t2.setAttribute('fill', C['ink-2']); t2.setAttribute('font-weight', 400); t2.textContent = `median ${showMed(s[k].median)}`; lab.appendChild(t2);
      if (s[k].median !== null && Number.isFinite(s[k].median)) el('line', { x1: X(s[k].median), x2: X(s[k].median), y1: cy - 14, y2: cy + 14, stroke: C.ink, 'stroke-width': 2 });
      rows.forEach((r) => {
        const v = r.result[k], dnf = v === null || v === undefined, cx = dnf ? R : X(v), jy = cy + (((r.seed * 37) % 7) - 3) * 3;
        const dot = el('circle', { cx, cy: jy, r: 4.5, fill: dnf ? C.panel : C[k], stroke: dnf ? C[k] : C.panel, 'stroke-width': 2 });
        const hit = el('circle', { cx, cy: jy, r: 12, fill: 'transparent' });
        hit.addEventListener('pointerenter', () => {
          dot.setAttribute('r', 6.5);
          tip.textContent = `${dnf ? "Didn't finish" : fmtN(v) + ' lessons'} · ${name} · race #${r.seed}`;
          tip.hidden = false;
          const bw = box.clientWidth;
          tip.style.left = Math.min(Math.max(0, (cx / W) * bw - tip.offsetWidth / 2), bw - tip.offsetWidth) + 'px';
          tip.style.top = Math.max(0, (jy / H) * box.clientHeight - tip.offsetHeight - 12) + 'px';
        });
        hit.addEventListener('pointerleave', () => { dot.setAttribute('r', 4.5); tip.hidden = true; });
      });
    });
    box.insertBefore(svg, tip);
  }

  // ---------- validation ----------
  const VSETS = [['ablation_lights', 'Counting, told the answer'], ['ablation_recite', 'Next number, told the answer'], ['reward_lights', 'Counting, only right/wrong']];
  function renderValidation() {
    const v = S.validation, box = $('#validation');
    if (!v) return;
    box.textContent = '';
    const p = document.createElement('p'); p.className = 'muted';
    p.textContent = `Races ${v.seeds[0]}–${v.seeds[1]}, never used for tuning. Each idea was switched off on its own and every race compared with full Eden (sign test, p < 0.05 for a verdict). Full report: results/REPORT.md.`;
    const lines = document.createElement('ul'); lines.className = 'notes';
    const h2h = (key, label) => {
      const h = v[key];
      if (!h) return;
      const li2 = document.createElement('li');
      li2.textContent = `${label}: Eden ${showMed(h.eden.median)}, standard AI ${showMed(h.std.median)}, ideas off ${showMed(h.ctrl.median)} median lessons; Eden first in ${h.eden_vs_std.better} races, standard in ${h.eden_vs_std.worse} (p ${h.eden_vs_std.p < 0.001 ? '< 0.001' : '= ' + h.eden_vs_std.p.toFixed(3)}).`;
      lines.appendChild(li2);
    };
    h2h('teacher_lights', 'Counting the lights'); h2h('teacher_lights_same_size', 'Counting, Eden same size'); h2h('teacher_lights_no_memory', 'Counting, Eden with no memory'); h2h('teacher_recite', 'Next number'); h2h('reward_recite', 'Next number, only right/wrong');
    if (v.reward_lights) {
      const r = v.reward_lights, li3 = document.createElement('li');
      li3.textContent = `Counting with only right/wrong, accuracy after ${fmtN(r.lessons)} lessons: Eden ${(r.eden * 100).toFixed(1)}%, standard AI ${(r.std * 100).toFixed(1)}%, ideas off ${(r.ctrl * 100).toFixed(1)}%.`;
      lines.appendChild(li3);
    }
    const scroll = document.createElement('div'); scroll.className = 'table-scroll';
    const tbl = document.createElement('table'), thead = document.createElement('tr');
    for (const h of ['Idea', ...VSETS.map((x) => x[1])]) { const th = document.createElement('th'); th.textContent = h; thead.appendChild(th); }
    tbl.appendChild(thead);
    for (const idea of S.info.ideas) {
      const tr = document.createElement('tr'), td0 = document.createElement('td'); td0.textContent = idea.name; tr.appendChild(td0);
      for (const [key] of VSETS) {
        const r = v[key] && v[key].ideas[idea.key], td = document.createElement('td');
        td.textContent = r ? `${r.verdict} (${r.worse}–${r.better})` : '–';
        if (r) td.className = 'v-' + r.verdict.split(' ')[0];
        tr.appendChild(td);
      }
      tbl.appendChild(tr);
    }
    scroll.appendChild(tbl);
    const note = document.createElement('p'); note.className = 'muted'; note.style.fontSize = '13px';
    note.textContent = '(a–b): races worse without the idea – races better without it.';
    box.append(p, lines, scroll, note);
  }

  // ---------- ideas ----------
  function buildIdeas() {
    const box = $('#ideas');
    box.textContent = '';
    for (const idea of S.info.ideas) {
      const l = document.createElement('label'); l.className = 'idea'; l.htmlFor = 'idea-' + idea.key;
      const inp = document.createElement('input'); inp.type = 'checkbox'; inp.id = 'idea-' + idea.key; inp.checked = S.config.ideas[idea.key] !== false;
      inp.addEventListener('change', () => { S.config.ideas[idea.key] = inp.checked; change({ ideas: { [idea.key]: inp.checked } }); });
      const sp = document.createElement('span'), b = document.createElement('b'), d = document.createElement('span');
      b.textContent = idea.name; d.className = 'd'; d.textContent = idea.what;
      const badges = document.createElement('span'); badges.className = 'v';
      if (S.validation) for (const [key, label] of VSETS) {
        const r = S.validation[key] && S.validation[key].ideas[idea.key];
        if (!r) continue;
        const bd = document.createElement('span'); bd.className = r.verdict.split(' ')[0]; bd.textContent = `${label}: ${r.verdict}`; badges.appendChild(bd);
      }
      sp.append(b, d, badges); l.append(inp, sp); box.appendChild(l);
    }
  }

  function pressSeg(id, val) { for (const b of document.querySelectorAll(`#${id} button`)) b.setAttribute('aria-pressed', String(b.dataset.v === val)); }


  // ---------- Fullscreen & Idea Weights Tuning ----------
  function setupFullscreen() {
    for (const btn of document.querySelectorAll('.btn-fs')) {
      btn.addEventListener('click', () => {
        const side = btn.dataset.fs;
        const card = $('#card-' + side);
        if (card) {
          card.classList.add('is-fullscreen');
          if (panels[side]) sizeCanvas(panels[side]);
        }
      });
    }
    for (const btn of document.querySelectorAll('.btn-exit-fs')) {
      btn.addEventListener('click', () => {
        const side = btn.dataset.exitFs;
        const card = $('#card-' + side);
        if (card) {
          card.classList.remove('is-fullscreen');
          if (panels[side]) sizeCanvas(panels[side]);
        }
      });
    }
    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape') {
        for (const side of ['eden', 'std']) {
          const card = $('#card-' + side);
          if (card && card.classList.contains('is-fullscreen')) {
            card.classList.remove('is-fullscreen');
            if (panels[side]) sizeCanvas(panels[side]);
          }
        }
      }
    });
  }

  function setupWeightsSliders() {
    const panel = $('#weights-panel');
    if (!panel) return;
    const sliders = panel.querySelectorAll('input[type="range"]');
    for (const sl of sliders) {
      const param = sl.dataset.param;
      const valEl = $('#val-' + param);
      sl.addEventListener('input', () => {
        const val = parseFloat(sl.value);
        if (valEl) valEl.textContent = Number.isInteger(val) ? String(val) : val.toFixed(2);
      });
      sl.addEventListener('change', async () => {
        const val = parseFloat(sl.value);
        try {
          const status = $('#weights-status');
          if (status) status.textContent = `Tuning ${param}...`;
          await api('POST', `/api/races/${S.raceId}/settings`, { params: { [param]: val } });
          if (status) {
            status.textContent = `Updated ${param} = ${val}`;
            setTimeout(() => { if (status.textContent === `Updated ${param} = ${val}`) status.textContent = 'Live Tuning'; }, 2000);
          }
        } catch (err) {
          const status = $('#weights-status');
          if (status) status.textContent = 'Error: ' + err.message;
        }
      });
    }
  }

  function updateWeightsFromState(params) {
    if (!params) return;
    for (const [k, v] of Object.entries(params)) {
      const sl = $(`#sl-${k}`);
      const valEl = $(`#val-${k}`);
      if (sl && document.activeElement !== sl) {
        sl.value = v;
        if (valEl) valEl.textContent = Number.isInteger(v) ? String(v) : v.toFixed(2);
      }
    }
  }

  async function boot() {
    readColors();
    S.info = await api('GET', '/api');
    const val = await api('GET', '/api/validation');
    S.validation = val.available === false ? null : val;
    $('#version').textContent = S.info.version;
    $('#summary').textContent = S.info.summary;
    for (const i of S.info.ideas) S.config.ideas[i.key] = true;
    const guide = $('#guide');
    for (const [k, v] of Object.entries(S.info.view_guide)) {
      const d = document.createElement('div'), dt = document.createElement('dt'), dd = document.createElement('dd');
      dt.textContent = k; dd.textContent = v; d.append(dt, dd); guide.appendChild(d);
    }
    for (const f of S.info.fairness) { const l = document.createElement('li'); l.textContent = f; $('#fair-list').appendChild(l); }
    buildIdeas(); buildDnaChips(); renderValidation();
    for (const d of await api('GET', '/api/datasets')) {
      const o = document.createElement('option'); o.value = 'custom:' + d.name;
      o.textContent = d.name === 'digits' ? 'Handwritten digits (real data)' : `Your data: ${d.name}`;
      $('#task').appendChild(o);
    }
    if (LOCAL) $('#api-note').textContent = 'This page runs the C++ engine itself (compiled to WebAssembly), so these requests are answered inside the page. The same requests work over HTTP against python run.py gui.';
    connectStore();
    document.addEventListener('visibilitychange', () => { if (document.hidden) saveRace('page hidden'); });
    pressSeg('mode', S.config.mode); pressSeg('speed', S.speedKey); pressSeg('keep', S.keep); pressSeg('solo', S.config.solo);
    for (const b of document.querySelectorAll('#solo button')) {
      b.addEventListener('click', () => {
        S.config.solo = b.dataset.v;
        pressSeg('solo', S.config.solo);
        renderArena();
        change({ solo: S.config.solo }, true);
      });
    }
    setupFullscreen();
    setupWeightsSliders();
    $('#play').addEventListener('click', () => setRunning(!S.running));
    $('#step').addEventListener('click', async () => { setRunning(false); try { onState((await api('POST', `/api/races/${S.raceId}/step`, { lessons: 1, detail: 'view' })).state); } catch (e) { showError(e); } });
    $('#newrace').addEventListener('click', async () => { S.config.seed += 1; $('#seed').value = S.config.seed; const was = S.running; await newRace(); setRunning(was); });
    $('#task').addEventListener('change', (e) => {
      const v = e.target.value, custom = v.startsWith('custom:');
      const live = !custom && !S.config.dataset;
      S.config.task = custom ? 'custom' : v; S.config.dataset = custom ? v.slice(7) : null;
      change({ task: S.config.task }, !live).then(buildAsk);
    });
    for (const b of document.querySelectorAll('#mode button')) b.addEventListener('click', () => { S.config.mode = b.dataset.v; pressSeg('mode', S.config.mode); change({ mode: S.config.mode }); });
    for (const b of document.querySelectorAll('#speed button')) b.addEventListener('click', () => { S.speedKey = b.dataset.v; pressSeg('speed', S.speedKey); document.body.classList.toggle('supermax', isSuper()); if (S.state) renderBoard(); });
    for (const b of document.querySelectorAll('#keep button')) b.addEventListener('click', () => { S.keep = b.dataset.v; pressSeg('keep', S.keep); });
    const eCap = $('#eden-cap');
    if (eCap) eCap.addEventListener('change', () => { S.config.eden_cap = Math.max(2, Math.min(2000, +eCap.value || 29)); eCap.value = S.config.eden_cap; change({ eden_cap: S.config.eden_cap }, true); });
    const sCap = $('#std-cap');
    if (sCap) sCap.addEventListener('change', () => { S.config.std_cap = Math.max(2, Math.min(2000, +sCap.value || 29)); sCap.value = S.config.std_cap; change({ std_cap: S.config.std_cap }, true); });
    const eStart = $('#eden-start');
    if (eStart) eStart.addEventListener('change', () => { S.config.eden_start = Math.max(1, Math.min(100, +eStart.value || 6)); eStart.value = S.config.eden_start; change({ eden_start: S.config.eden_start }, true); });
    const oldCapEl = $('#cap');
    if (oldCapEl) oldCapEl.addEventListener('change', () => { S.config.cap = Math.max(2, Math.min(2000, +oldCapEl.value || 29)); oldCapEl.value = S.config.cap; change({}, true); });
    const oldStartEl = $('#start');
    if (oldStartEl) oldStartEl.addEventListener('change', () => { const v = oldStartEl.value; S.config.eden_start = v === 'same' ? 'same' : 6; change({}, true); });
    $('#seed').addEventListener('change', () => { S.config.seed = Math.max(1, +$('#seed').value || 1); change({}, true); });
    $('#fair').addEventListener('change', () => { S.config.fair = $('#fair').checked; change({ fair: S.config.fair }); });
    $('#copy-dna').addEventListener('click', () => {
      const btn = $('#copy-dna');
      navigator.clipboard.writeText($('#dna').textContent).then(() => { btn.textContent = 'Copied'; setTimeout(() => (btn.textContent = 'Copy DNA'), 1500); },
        () => { const r = document.createRange(); r.selectNodeContents($('#dna')); const s = getSelection(); s.removeAllRanges(); s.addRange(r); });
    });
    $('#dna-run').addEventListener('click', runDna);
    $('#ask').addEventListener('click', doAsk);
    $('#teach').addEventListener('click', doTeach);
    $('#api-send').addEventListener('click', sendApi);
    for (const id of ['#api-method', '#api-path', '#api-body']) $(id).addEventListener('input', curlLine);
    $('#batch').addEventListener('click', runBatch);
    $('#ds-up').addEventListener('click', async () => {
      try {
        const body = JSON.parse($('#ds-in').value);
        const res = await api('POST', '/api/datasets', body);
        $('#ds-msg').textContent = `uploaded ${res.examples} examples`;
        const o = document.createElement('option'); o.value = 'custom:' + res.name; o.textContent = `Your data: ${res.name}`;
        $('#task').appendChild(o); $('#task').value = o.value;
        S.config.task = 'custom'; S.config.dataset = res.name;
        await change({}, true); buildAsk();
      } catch (e) { $('#ds-msg').textContent = 'error: ' + e.message; }
    });
    const retheme = () => { readColors(); renderRewardChart(); if (S.batch) renderBatch(); };
    matchMedia('(prefers-color-scheme: dark)').addEventListener('change', retheme);
    let lastW = 0;
    new ResizeObserver(() => { const w = document.documentElement.clientWidth; if (w !== lastW) { lastW = w; renderRewardChart(); if (S.batch) renderBatch(); } }).observe(document.documentElement);
    await newRace();
    buildAsk();
    setRunning(!reduceMotion);
    requestAnimationFrame(frame);
  }

  boot().catch(showError);
})();
