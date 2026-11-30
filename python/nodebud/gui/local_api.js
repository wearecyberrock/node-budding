// The HTTP API, answered inside the page by the C++ engine compiled to WebAssembly.
// Loaded only in the standalone browser build; app.js calls NB_LOCAL.api() instead of fetch().
(() => {
  'use strict';
  const EXPORTS = ['nb_version', 'nb_alloc', 'nb_free', 'nb_last_error', 'nb_race_new', 'nb_race_free', 'nb_race_step',
    'nb_race_state', 'nb_race_dna', 'nb_race_instruct', 'nb_race_predict', 'nb_race_teach', 'nb_race_settings', 'nb_batch'];

  // the few WASI calls the engine's C runtime makes at startup; nothing touches files or the network
  function makeWasi(getMemory) {
    const view = () => new DataView(getMemory().buffer);
    return {
      environ_sizes_get: (c, s) => { view().setUint32(c, 0, true); view().setUint32(s, 0, true); return 0; },
      environ_get: () => 0, fd_prestat_get: () => 8, fd_prestat_dir_name: () => 8, fd_close: () => 0, fd_seek: () => 8,
      fd_write: (fd, iovs, n, out) => { let t = 0; for (let i = 0; i < n; i++) t += view().getUint32(iovs + i * 8 + 4, true); view().setUint32(out, t, true); return 0; },
      clock_time_get: (id, precision, out) => { view().setBigUint64(out, BigInt(Math.round(performance.now() * 1e6)), true); return 0; },
      proc_exit: (code) => { throw new Error('engine exited with code ' + code); },
    };
  }
  class Engine {
    constructor(x) { this.x = x; this.enc = new TextEncoder(); this.dec = new TextDecoder(); }
    put(s) { const b = this.enc.encode(s); const p = this.x.nb_alloc(b.length + 1); const m = new Uint8Array(this.x.memory.buffer, p, b.length + 1); m.set(b); m[b.length] = 0; return p; }
    cstr(p) { const m = new Uint8Array(this.x.memory.buffer); let e = p; while (m[e]) e++; return this.dec.decode(m.subarray(p, e)); }
    // a C++ throw stops the call; the engine recorded why before stopping
    call(name, ...args) {
      const owned = args.map((a) => (typeof a === 'string' ? this.put(a) : null));
      try { return this.x[name](...args.map((a, i) => (owned[i] === null ? a : owned[i]))); }
      catch (e) { if (e instanceof WebAssembly.RuntimeError) throw new Error(this.cstr(this.x.nb_last_error()) || 'the engine stopped: ' + e.message); throw e; }
      finally { for (const p of owned) if (p !== null) this.x.nb_free(p); }
    }
    text(name, ...args) { const p = this.call(name, ...args); const s = this.cstr(p); this.x.nb_free(p); return s; }
    json(name, ...args) { return JSON.parse(this.text(name, ...args)); }
  }
  async function instantiate(bytes) {
    let mem;
    const module = await WebAssembly.compile(bytes);
    const known = makeWasi(() => mem), wasi = {};
    // any system call the shim doesn't know answers "not supported" (52) instead of failing to load
    for (const imp of WebAssembly.Module.imports(module)) wasi[imp.name] = known[imp.name] || (() => 52);
    const instance = await WebAssembly.instantiate(module, { wasi_snapshot_preview1: wasi });
    mem = instance.exports.memory;
    instance.exports._initialize();
    return new Engine(instance.exports);
  }
  // workers get the same three pieces as source text, so no eval is needed anywhere
  const WORKER_LIB = [makeWasi, Engine, instantiate].map((f) => f.toString()).join('\n');
  const lib = { instantiate };

  let bytes = null;
  function wasmBytes() {
    if (!bytes) {
      const bin = atob(window.NB_WASM_B64);
      bytes = new Uint8Array(bin.length);
      for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
    }
    return bytes;
  }

  const races = new Map(), datasets = new Map();
  let engine = null, nextId = 1;
  for (const d of window.NB_DATASETS || []) datasets.set(d.name, d);

  function resolve(config) {
    const c = { ...(config || {}) };
    if (typeof c.dataset === 'string') {
      if (!datasets.has(c.dataset)) throw new Error(`no dataset called '${c.dataset}'; upload it first`);
      c.dataset = datasets.get(c.dataset);
      if (!c.task) c.task = 'custom';
    }
    return c;
  }
  function handle(id) {
    if (!races.has(id)) { const e = new Error(`no race '${id}'`); e.status = 404; throw e; }
    return races.get(id);
  }
  const state = (h, detail) => engine.json('nb_race_state', h, detail || 'summary');

  // ---------- many races, spread over workers ----------
  const median = (v) => { const s = v.map((x) => (x === null || x === undefined ? Infinity : x)).sort((a, b) => a - b); const n = s.length; const m = n % 2 ? s[(n - 1) / 2] : (s[n / 2 - 1] + s[n / 2]) / 2; return Number.isFinite(m) ? m : null; };
  function summarize(config, rows) {
    const sides = Object.keys(rows[0].result), summary = {};
    for (const k of sides) summary[k] = { median: median(rows.map((r) => r.result[k])), median_first: median(rows.map((r) => r.first[k])), did_not_finish: rows.filter((r) => r.result[k] === null).length };
    const wins = { eden: 0, std: 0, tie: 0 };
    for (const r of rows) {
      const e = r.result.eden ?? Infinity, s = r.result.std ?? Infinity;
      if (e < s) wins.eden++; else if (s < e) wins.std++; else wins.tie++;
    }
    summary.wins = wins;
    return { config, rows, summary };
  }
  function batchInWorkers(config, seeds) {
    const workerSrc = WORKER_LIB + `
      let engine = null;
      self.onmessage = async (e) => {
        if (!engine) engine = await instantiate(e.data.bytes);
        const res = engine.json('nb_batch', JSON.stringify({ config: e.data.config, seeds: [e.data.seed], threads: 1 }));
        self.postMessage(res.rows[0]);
      };`;
    const n = Math.max(1, Math.min(4, (navigator.hardwareConcurrency || 2) - 1));
    const url = URL.createObjectURL(new Blob([workerSrc], { type: 'text/javascript' }));
    const pool = Array.from({ length: n }, () => new Worker(url));
    const queue = seeds.slice(), rows = [];
    return new Promise((ok, fail) => {
      let active = pool.length;
      const feed = (w) => {
        if (!queue.length) { w.terminate(); if (--active === 0) { URL.revokeObjectURL(url); ok(rows); } return; }
        w.postMessage({ bytes: wasmBytes(), config, seed: queue.shift() });
      };
      for (const w of pool) {
        w.onmessage = (e) => { rows.push(e.data); feed(w); };
        w.onerror = (e) => { e.preventDefault(); pool.forEach((p) => p.terminate()); fail(new Error('workers unavailable')); };
        feed(w);
      }
    });
  }
  async function batch(body) {
    const config = { control: true, ...resolve(body.config) };
    const seeds = body.seeds || Array.from({ length: Math.min(200, body.races || 20) }, (_, i) => i + 1);
    let rows;
    try { rows = await batchInWorkers(config, seeds); }
    catch (e) {
      rows = [];
      for (const seed of seeds) {
        await new Promise((r) => setTimeout(r, 0));
        rows.push(engine.json('nb_batch', JSON.stringify({ config, seeds: [seed], threads: 1 })).rows[0]);
      }
    }
    rows.sort((a, b) => a.seed - b.seed);
    return summarize(config, rows);
  }

  const routes = [
    ['GET', /^\/api$/, () => window.NB_DESCRIBE],
    ['GET', /^\/api\/openapi\.json$/, () => window.NB_OPENAPI],
    ['GET', /^\/llms\.txt$/, () => window.NB_LLMS],
    ['GET', /^\/api\/ideas$/, () => window.NB_DESCRIBE.ideas],
    ['GET', /^\/api\/validation$/, () => window.NB_VALIDATION || { available: false }],
    ['GET', /^\/api\/races$/, () => [...races.keys()].map((id) => { const s = state(races.get(id)); return { id, lesson: s.lesson, task: s.config.task, mode: s.config.mode, done: s.done }; })],
    ['POST', /^\/api\/races$/, (q, b) => {
      const h = engine.call('nb_race_new', JSON.stringify(resolve(b)));
      if (!h) throw new Error(engine.cstr(engine.x.nb_last_error()));
      const id = 'r' + nextId++;
      races.set(id, h);
      return { id, state: state(h) };
    }],
    ['GET', /^\/api\/races\/(r\d+)$/, (q, b, id) => state(handle(id), q.detail)],
    ['DELETE', /^\/api\/races\/(r\d+)$/, (q, b, id) => { engine.call('nb_race_free', handle(id)); races.delete(id); return { deleted: id }; }],
    ['POST', /^\/api\/races\/(r\d+)\/step$/, (q, b, id) => {
      const n = Number(b.lessons ?? 1);
      if (!(n >= 0 && n <= 20000)) throw new Error('lessons must be 0..20000 per call');
      const ran = n ? engine.call('nb_race_step', handle(id), n) : 0;
      return { ran, state: state(handle(id), b.detail) };
    }],
    ['POST', /^\/api\/races\/(r\d+)\/settings$/, (q, b, id) => engine.json('nb_race_settings', handle(id), JSON.stringify(resolve(b)))],
    ['GET', /^\/api\/races\/(r\d+)\/dna$/, (q, b, id) => engine.text('nb_race_dna', handle(id))],
    ['POST', /^\/api\/races\/(r\d+)\/dna$/, (q, b, id) => {
      if (!b.instructions || !String(b.instructions).trim()) throw new Error('send {"instructions": "BUD H1\\nSET calm on"}');
      return engine.json('nb_race_instruct', handle(id), String(b.instructions));
    }],
    ['POST', /^\/api\/races\/(r\d+)\/predict$/, (q, b, id) => engine.json('nb_race_predict', handle(id), JSON.stringify({ x: b.x, key: b.key }))],
    ['POST', /^\/api\/races\/(r\d+)\/teach$/, (q, b, id) => {
      if (!Array.isArray(b.examples) || !b.examples.length) throw new Error('send {"examples": [{"x": [...], "y": answer}]}');
      return engine.json('nb_race_teach', handle(id), JSON.stringify({ examples: b.examples }));
    }],
    ['POST', /^\/api\/batch$/, (q, b) => batch(b)],
    ['GET', /^\/api\/datasets$/, () => [...datasets.values()].map((d) => ({ name: d.name, examples: d.examples.length }))],
    ['POST', /^\/api\/datasets$/, (q, b) => {
      if (!b.name || !Array.isArray(b.examples) || !b.examples.length) throw new Error('send {"name": "...", "examples": [{"x": [numbers], "y": answer}]}');
      const h = engine.call('nb_race_new', JSON.stringify({ task: 'custom', dataset: b }));  // the engine validates it
      if (!h) throw new Error(engine.cstr(engine.x.nb_last_error()));
      engine.call('nb_race_free', h);
      datasets.set(b.name, b);
      return { name: b.name, examples: b.examples.length };
    }],
  ];

  let ready = null;
  async function api(method, path, body) {
    if (!ready) ready = lib.instantiate(wasmBytes()).then((e) => { engine = e; });
    await ready;
    const [p, qs] = path.split('?');
    const q = Object.fromEntries(new URLSearchParams(qs || ''));
    for (const [m, re, fn] of routes) {
      const match = m === method && p.match(re);
      if (match) return fn(q, body || {}, match[1]);
    }
    const e = new Error(`no endpoint ${method} ${p}; see GET /api`);
    e.status = 404;
    throw e;
  }

  window.NB_LOCAL = { api, exports: EXPORTS };
})();
