/* Tensho Edition: kit das janelas das ferramentas (tensho.ui).
 *
 * Duas partes:
 *  - a ponte (`window.tensho`): submit/cancel/preview/resize, que fala com o C++ por chrome.webview;
 *  - o renderizador do diálogo do Automation 4 (tensho.ui.display), usado só quando o C++ injeta
 *    `window.__tensho_init.dialog`.
 * Nenhum texto fixo aqui: rótulos, título e dicas vêm do Lua.
 *
 * As funções puras (H) são exportadas para o node (dist/tools/ui-kit.test.mjs).
 */
(function (root) {
  'use strict';

  /* ---------- funções puras ---------- */
  const H = {};

  H.clamp = function (v, lo, hi) {
    if (lo != null && v < lo) v = lo;
    if (hi != null && v > hi) v = hi;
    return v;
  };

  /** Texto de um campo numérico -> número, ou null se não for um número. Aceita vírgula decimal. */
  H.parseNum = function (text, isInt) {
    const t = String(text).trim().replace(',', '.');
    if (!/^[-+]?(\d+\.?\d*|\.\d+)(e[-+]?\d+)?$/i.test(t)) return null;
    const v = Number(t);
    if (!isFinite(v)) return null;
    return isInt ? Math.trunc(v) : v;
  };

  H.fmtNum = function (v, isInt) {
    if (isInt) return String(Math.trunc(v));
    return String(Math.round(v * 1e6) / 1e6);
  };

  /** Passo das setinhas: o `step` do diálogo, ou 1 (0,1 quando o valor é pequeno). */
  H.stepFor = function (c, v) {
    if (c.cls === 'intedit') return 1;
    if (c.step && c.step > 0) return c.step;
    return v !== 0 && Math.abs(v) < 1 ? 0.1 : 1;
  };

  H.stepValue = function (c, v, dir) {
    const isInt = c.cls === 'intedit';
    const step = H.stepFor(c, v);
    let n = v + dir * step;
    // evita lixo de ponto flutuante (0.1 + 0.2)
    n = isInt ? Math.round(n) : Math.round(n * 1e6) / 1e6;
    return H.clamp(n, c.min, c.max);
  };

  H.columns = function (controls) {
    let n = 1;
    for (const c of controls) n = Math.max(n, (c.x || 0) + (c.w || 1));
    return n;
  };

  /** Rótulo no topo, ocupando a linha toda, vira o título da ferramenta. */
  H.isTitle = function (c, ncols, controls) {
    if (c.cls !== 'label' || (c.y || 0) !== 0 || (c.x || 0) !== 0 || !c.label) return false;
    if ((c.w || 1) < ncols || ncols < 2) return false;
    return !controls.some((o) => o !== c && (o.y || 0) === 0);
  };

  /** Rótulo vazio (os diálogos usam como espaçador). */
  H.isSpacer = function (c) { return c.cls === 'label' && !String(c.label || '').trim(); };

  /** Papéis dos botões, como o Aegisub (wxWidgets): Enter = último ok/yes/save, Esc = cancel, senão close/no. */
  H.buttonRoles = function (buttons) {
    let enter = -1, esc = -1, escAlt = -1;
    buttons.forEach((b, i) => {
      if (b.id === 'ok' || b.id === 'yes' || b.id === 'save') enter = i;
      if (b.id === 'cancel') esc = esc < 0 ? i : esc;
      if (b.id === 'close' || b.id === 'no') escAlt = i;
    });
    if (esc < 0) esc = escAlt;
    let primary = enter;
    if (primary < 0 && buttons.length === 1) primary = 0;
    return { enter, esc, primary };
  };

  /** Cor de texto legível sobre a cor de destaque. */
  H.contrastText = function (css) {
    const m = /rgba?\(\s*(\d+)[ ,]+(\d+)[ ,]+(\d+)/i.exec(css) || /^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})/i.exec(css);
    if (!m) return '#fff';
    const hex = m[0][0] === '#';
    const [r, g, b] = [1, 2, 3].map((i) => (hex ? parseInt(m[i], 16) : Number(m[i])));
    const lum = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255;
    return lum > 0.6 ? '#101114' : '#fff';
  };

  /** "#RRGGBB" + alfa cru (0 = opaco) -> "#RRGGBB" ou "#RRGGBBAA". */
  H.colorOut = function (hex, alpha, hasAlpha) {
    const h = String(hex).toUpperCase();
    if (!hasAlpha) return h;
    return h + Math.max(0, Math.min(255, alpha | 0)).toString(16).toUpperCase().padStart(2, '0');
  };

  /** "#RRGGBB(AA)" -> { hex, alpha } */
  H.colorIn = function (value, hasAlpha) {
    const m = /^#([0-9a-f]{6})([0-9a-f]{2})?$/i.exec(String(value));
    if (!m) return { hex: '#000000', alpha: 0 };
    return { hex: '#' + m[1].toUpperCase(), alpha: hasAlpha && m[2] ? parseInt(m[2], 16) : 0 };
  };

  H.cssForColor = function (hex, alpha) {
    const r = parseInt(hex.slice(1, 3), 16), g = parseInt(hex.slice(3, 5), 16), b = parseInt(hex.slice(5, 7), 16);
    return 'rgba(' + r + ',' + g + ',' + b + ',' + (1 - alpha / 255).toFixed(3) + ')';
  };

  /* ---------- layouts por ferramenta (2.6) ---------- */

  /** Texto para comparar títulos: minúsculas, sem acento nem pontuação. */
  H.norm = function (s) {
    return String(s == null ? '' : s).toLowerCase().normalize('NFD').replace(/[\u0300-\u036f]/g, '').replace(/[^a-z0-9]/g, '');
  };

  /** Layout da ferramenta: pelo id, ou pelo título (lista `match` de cada layout). null se não houver. */
  H.pickLayout = function (layouts, id, title) {
    if (!layouts) return null;
    if (id && layouts[id]) return layouts[id];
    const t = H.norm(title);
    if (!t) return null;
    for (const k of Object.keys(layouts)) {
      const m = layouts[k].match || [];
      if (m.some((x) => H.norm(x) && t.includes(H.norm(x)))) return layouts[k];
    }
    return null;
  };

  /** Texto no idioma pedido: string pura, ou { pt, en }. */
  H.tr = function (v, lang) {
    if (v == null) return null;
    if (typeof v === 'string') return v;
    return v[lang] || v.en || v.pt || null;
  };

  /** Rótulo do controle no diálogo do Lua: o label mais próximo à esquerda, na mesma linha. Sem ':' no fim. */
  H.labelFor = function (c, controls) {
    if (c.cls === 'checkbox') return H.stripMnemonic(String(c.label || '')).replace(/\s*:\s*$/, '').trim();
    let best = null;
    for (const o of controls) {
      if (o.cls !== 'label' || !String(o.label || '').trim()) continue;
      if ((o.y || 0) !== (c.y || 0) || (o.x || 0) >= (c.x || 0)) continue;
      if (!best || o.x > best.x) best = o;
    }
    return best ? H.stripMnemonic(String(best.label)).replace(/\s*:\s*$/, '').trim() : '';
  };

  /** "&&" é um & de verdade; um & sozinho marca a tecla de atalho do wxWidgets e some. */
  H.stripMnemonic = function (s) {
    return String(s == null ? '' : s).replace(/&&/g, '\u0001').replace(/&/g, '').replace(/\u0001/g, '&');
  };

  /** O título decorativo do Lua: rótulo no canto de cima à esquerda, sozinho na linha (a barra de título já o mostra). */
  H.isDecorTitle = function (c, controls) {
    if (c.cls !== 'label' || (c.x || 0) !== 0 || !String(c.label || '').trim()) return false;
    const y0 = controls.reduce((m, o) => Math.min(m, o.y || 0), Infinity);
    return (c.y || 0) === y0 && H.fullRowLabel(c, controls);
  };

  /** Todo `name` citado por um layout (para checar contra o diálogo). */
  H.layoutNames = function (layout) {
    const out = [];
    const walk = (it) => {
      if (typeof it === 'string') { out.push(it); return; }
      if (!it) return;
      if (it.name) out.push(it.name);
      if (it.pair) it.pair.forEach((n) => out.push(n));
      (it.reveals || []).forEach(walk);
      (it.rows || []).forEach(walk);
    };
    (layout.sections || []).forEach((sec) => { (sec.rows || []).forEach(walk); if (sec.when && sec.when.name) out.push(sec.when.name); });
    if (layout.remember) out.push(layout.remember);
    return out;
  };

  /**
   * Layout + controles do diálogo -> plano de desenho, ou null se o layout cita um `name` que não existe
   * (aí vale o layout automático). O plano tem: sections[{title, when, items}], remember (controle ou null),
   * extras (controles com valor que o layout não citou: continuam no diálogo) e notes (textos soltos do Lua).
   */
  H.buildPlan = function (layout, controls, lang) {
    if (!layout || !Array.isArray(layout.sections)) return null;
    const byName = new Map();
    for (const c of controls) if (c.name) byName.set(c.name, c);
    const names = H.layoutNames(layout);
    if (names.some((n) => !byName.has(n))) return null;
    const used = new Set();
    const labelOf = (c, given, fallbackNone) => {
      const g = H.tr(given, lang);
      if (g != null) return g;
      return fallbackNone ? '' : H.labelFor(c, controls);
    };
    const item = (e) => {
      if (typeof e === 'string') e = { name: e };
      if (e.pair) {
        const cs = e.pair.map((n) => byName.get(n));
        cs.forEach((c) => used.add(c));
        return { kind: 'pair', controls: cs, label: H.tr(e.label, lang) != null ? H.tr(e.label, lang) : H.labelFor(cs[0], controls), arrow: e.arrow !== false, unit: H.tr(e.unit, lang) || '' };
      }
      const c = byName.get(e.name);
      used.add(c);
      const it = { kind: c.cls === 'checkbox' ? 'switch' : 'field', control: c, label: labelOf(c, e.label), ui: e.ui || '', range: e.range || null, unit: H.tr(e.unit, lang) || '', hint: H.tr(e.hint, lang) || '' };
      if (it.kind === 'switch') it.reveals = (e.reveals || []).map(item);
      return it;
    };
    const plan = { sections: [], remember: null, extras: [], notes: [] };
    for (const sec of layout.sections) {
      plan.sections.push({ title: H.tr(sec.title, lang) || '', when: sec.when || null, items: (sec.rows || []).map(item) });
    }
    if (layout.remember) { plan.remember = byName.get(layout.remember); used.add(plan.remember); }
    for (const c of controls) {
      if (c.cls === 'label') continue;
      if (!used.has(c)) plan.extras.push({ kind: c.cls === 'checkbox' ? 'switch' : 'field', control: c, label: H.labelFor(c, controls), ui: '', range: null, unit: '', hint: '', reveals: [] });
    }
    if (layout.notes) {
      const titled = new Set();
      for (const c of controls) if (c.cls === 'label') titled.add(c);
      const labelsUsed = new Set();
      for (const c of controls) { if (c.cls !== 'label') { const l = c.cls === 'checkbox' ? null : H.labelFor(c, controls); if (l) labelsUsed.add(l); } }
      for (const c of controls) {
        if (c.cls !== 'label') continue;
        const t = String(c.label || '').trim();
        if (!t || H.isTitle(c, H.columns(controls), controls) || H.isDecorTitle(c, controls)) continue;
        if (labelsUsed.has(t.replace(/\s*:\s*$/, ''))) continue;
        if (H.fullRowLabel(c, controls) && layout.notes === true) plan.notes.push(t);
      }
    }
    return plan;
  };

  /** Rótulo sozinho na linha (sem controle com valor na mesma linha): título de seção ou nota. */
  H.fullRowLabel = function (c, controls) {
    if (c.cls !== 'label') return false;
    return !controls.some((o) => o !== c && o.cls !== 'label' && (o.y || 0) >= (c.y || 0) && (o.y || 0) < (c.y || 0) + Math.max(1, c.h || 1));
  };

  /** Colunas do grid automático: rótulos curtos ocupam `max-content`, o resto divide o espaço. */
  H.autoColumns = function (controls, ncols) {
    const cols = [];
    for (let k = 0; k < ncols; k++) {
      let hasCtl = false, hasLbl = false;
      for (const c of controls) {
        if ((c.x || 0) !== k || Math.max(1, c.w || 1) !== 1) continue;
        if (c.cls === 'label') { if (String(c.label || '').trim()) hasLbl = true; } else hasCtl = true;
      }
      cols.push(hasCtl ? 'ctl' : hasLbl ? 'lbl' : 'auto');
    }
    return cols.map((k) => (k === 'ctl' ? 'minmax(96px, 1fr)' : k === 'lbl' ? 'max-content' : 'auto'));
  };

  /** Índice do item selecionado de um dropdown (-1 se não achar). */
  H.itemIndex = function (c, value) { return (c.items || []).indexOf(value); };

  /** `when: { name, index }` (index = número ou lista de números) vale para o valor atual do dropdown? */
  H.whenMatches = function (when, c, value) {
    if (!when || !c) return false;
    const i = H.itemIndex(c, value);
    return Array.isArray(when.index) ? when.index.includes(i) : when.index === i;
  };

  /** Dropdown de até 4 itens vira controle segmentado. */
  H.isSegmentable = function (c) { return c.cls === 'dropdown' && (c.items || []).length >= 2 && c.items.length <= 4; };

  if (typeof module !== 'undefined' && module.exports) module.exports = { H };
  if (typeof window === 'undefined' || !window.chrome || !window.chrome.webview) {
    if (typeof module !== 'undefined') return;
  }

  /* ---------- ponte com o C++ ---------- */
  const init = root.__tensho_init || {};
  const wv = root.chrome && root.chrome.webview;
  const post = (o) => { if (wv) wv.postMessage(o); };
  const previewWaiting = new Map();
  let previewSeq = 0;
  const colorWaiting = new Map();
  let colorSeq = 0;

  function applyTheme(ui) {
    if (!ui) return;
    const r = document.documentElement;
    if (!r) { document.addEventListener('DOMContentLoaded', () => applyTheme(ui)); return; }   // a ponte roda antes do documento existir
    const set = (k, v) => { if (v) r.style.setProperty('--' + k, v); };
    set('window', ui.window); set('surface', ui.surface); set('surface2', ui.surface2);
    set('text', ui.text); set('text2', ui.text2); set('border', ui.border); set('accent', ui.accent);
    set('on-accent', H.contrastText(ui.accent || ''));
    r.style.colorScheme = ui.dark ? 'dark' : 'light';
  }

  root.tensho = {
    data: init.data,
    submit: (obj) => post({ type: 'submit', data: obj == null ? null : obj }),
    cancel: () => post({ type: 'cancel' }),
    resize: (w, h) => post({ type: 'size', w: Math.ceil(w), h: Math.ceil(h) }),
    preview: (obj) => new Promise((resolve) => {
      const id = ++previewSeq;
      previewWaiting.set(id, resolve);
      post({ type: 'preview', id, data: obj == null ? null : obj });
    }),
    theme: init.theme,
  };

  if (wv) wv.addEventListener('message', (e) => {
    const m = e.data || {};
    if (m.type === 'preview_result') {
      const f = previewWaiting.get(m.id);
      if (f) { previewWaiting.delete(m.id); f(m.data); }
    } else if (m.type === 'color') {
      const f = colorWaiting.get(m.id);
      if (f) { colorWaiting.delete(m.id); f(m.value); }
    } else if (m.type === 'theme') {
      applyTheme(m.ui);
      root.tensho.theme = m.ui;
      document.dispatchEvent(new CustomEvent('tensho-theme', { detail: m.ui }));
    }
  });
  applyTheme(init.theme);

  /* ---------- diálogo do Automation 4 ---------- */
  const dialog = init.dialog;
  if (!dialog) {
    // HTML próprio (tensho.ui.open): informa o tamanho se o Lua não deu width/height
    const report = () => {
      if (init.width && init.height) root.tensho.resize(init.width, init.height);
      else {
        const d = document.documentElement;
        root.tensho.resize(Math.max(d.scrollWidth, 320), Math.max(d.scrollHeight, 120));
      }
    };
    if (document.readyState === 'complete') report(); else root.addEventListener('load', () => requestAnimationFrame(report));
    return;
  }

  const el = (tag, cls, attrs) => {
    const e = document.createElement(tag);
    if (cls) e.className = cls;
    if (attrs) for (const k in attrs) { if (attrs[k] != null) e.setAttribute(k, attrs[k]); }
    return e;
  };

  const ARROW_UP = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"><path d="M6 15l6-6l6 6"/></svg>';
  const ARROW_DOWN = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"><path d="M6 9l6 6l6-6"/></svg>';
  const ARROW_RIGHT = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"><path d="M5 12h14M13 6l6 6l-6 6"/></svg>';

  const lang = init.lang === 'pt' ? 'pt' : 'en';
  const getters = new Map();   // controle -> () => valor
  const focusables = [];
  const nodes = new Map();     // controle -> nó raiz (para o layout mostrar/esconder)

  /** Número com setinhas e roda; com `range`, também um slider ligado ao mesmo valor. */
  function buildNumber(c, range) {
    const isInt = c.cls === 'intedit';
    const box = el('div', 'num');
    const input = el('input', null, { type: 'text', inputmode: isInt ? 'numeric' : 'decimal', spellcheck: 'false', autocomplete: 'off' });
    let value = c.value;
    let slider = null;
    const show = () => { input.value = H.fmtNum(value, isInt); if (slider) slider.value = String(H.clamp(value, range[0], range[1])); };
    const commit = () => {
      const p = H.parseNum(input.value, isInt);
      if (p !== null) value = H.clamp(p, c.min, c.max);
      show();
    };
    const bump = (dir) => { commit(); value = H.stepValue(c, value, dir); show(); };
    input.addEventListener('blur', commit);
    input.addEventListener('keydown', (e) => {
      if (e.key === 'ArrowUp') { e.preventDefault(); bump(1); }
      else if (e.key === 'ArrowDown') { e.preventDefault(); bump(-1); }
    });
    box.addEventListener('wheel', (e) => {
      if (!e.deltaY) return;
      e.preventDefault();
      bump(e.deltaY < 0 ? 1 : -1);
    }, { passive: false });
    const arrows = el('div', 'arrows');
    const up = el('button', null, { type: 'button', tabindex: '-1' });
    const down = el('button', null, { type: 'button', tabindex: '-1' });
    up.innerHTML = ARROW_UP; down.innerHTML = ARROW_DOWN;
    up.addEventListener('click', () => { bump(1); input.focus(); });
    down.addEventListener('click', () => { bump(-1); input.focus(); });
    arrows.append(up, down);
    box.append(input, arrows);
    getters.set(c, () => { commit(); return value; });
    focusables.push(input);
    if (!range) { show(); return box; }
    // slider (faixa "suave" do layout; o campo continua aceitando qualquer valor dentro de min/max do diálogo)
    slider = el('input', 'range', { type: 'range', min: String(range[0]), max: String(range[1]), step: String(isInt ? 1 : (c.step > 0 ? c.step : 0.1)) });
    slider.addEventListener('input', () => { value = H.clamp(Number(slider.value), c.min, c.max); input.value = H.fmtNum(value, isInt); });
    const wrap = el('div', 'numslider');
    wrap.append(slider, box);
    show();
    focusables.push(slider);
    return wrap;
  }

  function buildColor(c) {
    const has = !!c.hasAlpha;
    let cur = { hex: H.colorIn(c.value, false).hex, alpha: c.alpha | 0 };
    const btn = el('button', 'swatch', { type: 'button' });
    const chip = el('span', 'chip');
    const fill = el('i');
    chip.append(fill);
    const hex = el('span', 'hex');
    btn.append(chip, hex);
    const paint = () => {
      fill.style.background = H.cssForColor(cur.hex, has ? cur.alpha : 0);
      hex.textContent = H.colorOut(cur.hex, cur.alpha, has);
    };
    paint();
    btn.addEventListener('click', () => {
      const id = ++colorSeq;
      colorWaiting.set(id, (v) => {
        if (v == null) return;
        cur = H.colorIn(v, has);
        paint();
      });
      post({ type: 'pick_color', id, value: H.colorOut(cur.hex, cur.alpha, has), alpha: has });
    });
    getters.set(c, () => H.colorOut(cur.hex, cur.alpha, has));
    focusables.push(btn);
    return btn;
  }

  /** Dropdown curto como controle segmentado: o indicador desliza por transform. O <input hidden> guarda o valor
   *  (os testes de fumaça leem e gravam nele). */
  function buildSegmented(c) {
    const items = c.items || [];
    const root = el('div', 'seg', { role: 'radiogroup' });
    root.style.setProperty('--n', String(items.length));
    const hidden = el('input', null, { type: 'hidden' });
    const ind = el('span', 'seg-ind');
    root.append(hidden, ind);
    const btns = items.map((it, i) => {
      const b = el('button', 'seg-opt', { type: 'button', role: 'radio' });
      b.textContent = it;
      b.addEventListener('click', () => select(i, true));
      root.append(b);
      return b;
    });
    let cur = Math.max(0, items.indexOf(c.value));
    function select(i, user) {
      cur = Math.max(0, Math.min(items.length - 1, i));
      hidden.value = items[cur];
      root.style.setProperty('--i', String(cur));
      btns.forEach((b, k) => { b.setAttribute('aria-checked', String(k === cur)); b.tabIndex = k === cur ? 0 : -1; });
      if (user) root.dispatchEvent(new Event('change', { bubbles: true }));
    }
    hidden.addEventListener('input', () => { const k = items.indexOf(hidden.value); if (k >= 0) select(k, true); });
    hidden.addEventListener('change', (e) => e.stopPropagation());
    root.addEventListener('keydown', (e) => {
      if (e.key === 'ArrowRight' || e.key === 'ArrowDown') { e.preventDefault(); select(cur + 1, true); btns[cur].focus(); }
      else if (e.key === 'ArrowLeft' || e.key === 'ArrowUp') { e.preventDefault(); select(cur - 1, true); btns[cur].focus(); }
    });
    select(cur, false);
    getters.set(c, () => items[cur]);
    focusables.push(btns[cur]);
    return root;
  }

  /** Nó de um controle (sem posição). `opts`: ui ('slider'|'segmented'|'select'|'number'), range, unit. */
  function createNode(c, ncols, controls, opts) {
    opts = opts || {};
    let node;
    switch (c.cls) {
      case 'label': {
        const title = H.isTitle(c, ncols, controls);
        const section = !title && H.fullRowLabel(c, controls) && String(c.label || '').trim() && Math.max(1, c.w) > 1;
        node = el('div', 'lbl' + (title ? ' title' : '') + (section ? ' section' : '') + (H.isSpacer(c) ? ' spacer' : ''));
        node.textContent = H.stripMnemonic(c.label);
        break;
      }
      case 'edit': case 'alpha': {
        node = el('input', null, { type: 'text', spellcheck: 'false', autocomplete: 'off' });
        node.value = c.value || '';
        getters.set(c, () => node.value);
        focusables.push(node);
        break;
      }
      case 'textbox': {
        node = el('textarea', null, { spellcheck: 'false' });
        node.value = c.value || '';
        node.style.minHeight = Math.max(1, c.h) * 30 + 'px';
        getters.set(c, () => node.value);
        focusables.push(node);
        break;
      }
      case 'intedit': case 'floatedit': node = buildNumber(c, opts.range && opts.ui !== 'number' ? opts.range : null); break;
      case 'dropdown': {
        if (opts.layout && opts.ui !== 'select' && (opts.ui === 'segmented' || H.isSegmentable(c))) { node = buildSegmented(c); break; }
        node = el('select');
        const items = c.items || [];
        const list = items.includes(c.value) || c.value === '' || c.value == null ? items : [c.value].concat(items);
        for (const it of list) {
          const o = el('option'); o.value = it; o.textContent = it; node.append(o);
        }
        node.value = c.value;
        getters.set(c, () => node.value);
        focusables.push(node);
        break;
      }
      case 'checkbox': {
        node = el('label', 'sw');
        const input = el('input', null, { type: 'checkbox' });
        input.checked = !!c.value;
        const track = el('span', 'track');
        const txt = el('span', 'txt'); txt.textContent = opts.label != null ? opts.label : H.stripMnemonic(c.label);
        node.append(input, track, txt);
        getters.set(c, () => input.checked);
        focusables.push(input);
        break;
      }
      case 'color': case 'coloralpha': node = buildColor(c); break;
      default: node = el('div');
    }
    if (c.hint) node.title = c.hint;
    if (c.name) node.dataset.name = c.name;   // para os testes de fumaça (CDP)
    nodes.set(c, node);
    return node;
  }

  /** Posição do grid original do Lua (layout automático). */
  function place(node, c, y0) {
    node.style.gridColumn = (c.x + 1) + ' / span ' + Math.max(1, c.w);
    node.style.gridRow = (c.y - (y0 || 0) + 1) + ' / span ' + Math.max(1, c.h);
    if (c.cls === 'label' || c.cls === 'checkbox') node.style.justifySelf = 'start';
    if (c.cls === 'textbox') node.style.alignSelf = 'stretch';
  }

  function collect() {
    const values = {};
    for (const c of dialog.controls) {
      const g = getters.get(c);
      if (g && c.name) values[c.name] = g();
    }
    return values;
  }

  let sent = false;
  function submit(index) {
    if (sent) return;
    sent = true;
    post({ type: 'submit', button: index, values: collect() });
  }

  /* ---------- layout automático (grade do Lua, com colunas melhores) ---------- */
  function renderAuto() {
    const controls = dialog.controls.filter((c) => !(H.isDecorTitle(c, dialog.controls) && dialog.title));   // o título já está na barra
    const ncols = H.columns(controls);
    const form = el('div', 'form');
    const grid = el('div', 'grid');
    grid.style.gridTemplateColumns = H.autoColumns(controls, ncols).join(' ');
    const y0 = controls.reduce((m, c) => Math.min(m, c.y || 0), Infinity);
    for (const c of controls) {
      const n = createNode(c, ncols, controls, {});
      place(n, c, isFinite(y0) ? y0 : 0);
      grid.append(n);
    }
    form.append(grid);
    return { form, remember: null };
  }

  /* ---------- layout por ferramenta ---------- */
  function renderLayout(plan) {
    const form = el('div', 'form layout');
    const conditional = [];
    const ctrlNode = (c, extra) => createNode(c, 2, dialog.controls, Object.assign({ layout: true }, extra || {}));
    const unitNode = (text) => { const u = el('span', 'unit'); u.textContent = text; return u; };
    const pairNode = (it) => {
      const pair = el('div', 'pair');
      it.controls.forEach((c, k) => {
        if (k) { const a = el('span', 'arrow'); if (it.arrow) a.innerHTML = ARROW_RIGHT; pair.append(a); }
        pair.append(ctrlNode(c));
      });
      if (it.unit) pair.append(unitNode(it.unit));
      return pair;
    };
    /** O controle de um item, sem rótulo (usado também dentro de um interruptor). */
    const control = (it) => {
      if (it.kind === 'pair') return pairNode(it);
      const wrap = el('div', 'rctl');
      wrap.append(ctrlNode(it.control, { ui: it.ui, range: it.range }));
      if (it.unit) wrap.append(unitNode(it.unit));
      return wrap;
    };
    const row = (it) => {
      if (it.kind === 'switch') {
        const r = el('div', 'row switchrow');
        const sw = ctrlNode(it.control, { label: it.label });
        if (it.hint) sw.title = it.hint;
        r.append(sw);
        if (it.reveals && it.reveals.length) {
          const box = el('div', 'reveal');
          for (const sub of it.reveals) box.append(control(sub));
          r.append(box);
          const input = sw.querySelector('input');
          const apply = (animate) => {
            box.hidden = !input.checked;
            if (input.checked && animate) { box.classList.remove('enter'); void box.offsetWidth; box.classList.add('enter'); }
          };
          input.addEventListener('change', () => { apply(true); remeasure(); });
          apply(false);
        }
        return r;
      }
      const r = el('div', 'row');
      const lab = el('div', 'rlabel'); lab.textContent = it.label;
      if (it.hint) r.title = it.hint;
      r.append(lab, control(it));
      return r;
    };
    const sections = plan.sections.slice();
    if (plan.extras.length || plan.notes.length) sections.push({ title: plan.sections.length ? (lang === 'pt' ? 'Outros' : 'Other') : '', when: null, items: plan.extras, notes: plan.notes });
    for (const sec of sections) {
      const box = el('section', 'sec');
      if (sec.title) { const t = el('h2', 'sec-title'); t.textContent = sec.title; box.append(t); }
      for (const it of sec.items) box.append(row(it));
      for (const n of sec.notes || []) { const d = el('div', 'note'); d.textContent = n; box.append(d); }
      if (sec.when) conditional.push({ box, when: sec.when });
      form.append(box);
    }
    // seções condicionais ("só aparece quando o modo é X"): reavaliadas a cada mudança
    const byName = new Map(dialog.controls.map((c) => [c.name, c]));
    const evalWhen = () => {
      for (const s of conditional) {
        const c = byName.get(s.when.name);
        const g = c && getters.get(c);
        s.box.hidden = !(g && H.whenMatches(s.when, c, g()));
      }
    };
    form.addEventListener('change', () => { evalWhen(); remeasure(); });
    form.addEventListener('input', evalWhen);
    evalWhen();
    let remember = null;
    if (plan.remember) {
      remember = ctrlNode(plan.remember, { label: plan.remember.label });
      remember.classList.add('remember');
      if (plan.remember.hint) remember.title = plan.remember.hint;
    }
    return { form, remember };
  }

  let remeasure = () => {};

  function render() {
    document.title = dialog.title || '';
    const controls = dialog.controls;
    const layout = H.pickLayout(root.__tensho_layouts, dialog.layout, dialog.title || (controls.find((c) => H.isTitle(c, H.columns(controls), controls)) || {}).label);
    const plan = layout ? H.buildPlan(layout, controls, lang) : null;
    const { form, remember } = plan ? renderLayout(plan) : renderAuto();
    if (plan) document.documentElement.classList.add('has-layout');

    const roles = H.buttonRoles(dialog.buttons);
    const footer = el('div', 'footer');
    if (remember) footer.append(remember);
    const spacer = el('span', 'grow');
    footer.append(spacer);
    dialog.buttons.forEach((b, i) => {
      const btn = el('button', 'btn' + (i === roles.primary ? ' primary' : ''), { type: 'button' });
      btn.textContent = H.stripMnemonic(b.caption || b.label);
      btn.dataset.index = String(i);
      btn.dataset.id = b.id;
      btn.addEventListener('click', () => submit(i));
      footer.append(btn);
    });
    // a ação principal por último (à direita), como no rodapé do Windows; a ordem do Tab segue o rodapé
    const prim = footer.querySelector('.btn.primary');
    if (prim) footer.append(prim);
    const app = document.getElementById('app');
    app.append(form);
    if (dialog.buttons.length) app.append(footer);

    document.addEventListener('keydown', (e) => {
      if (e.isComposing) return;
      const t = e.target;
      if (e.key === 'Escape') {
        if (e.defaultPrevented) return;
        if (roles.esc >= 0) { e.preventDefault(); submit(roles.esc); }
      } else if (e.key === 'Enter') {
        if (t instanceof HTMLButtonElement && !e.ctrlKey) return;   // Enter num botão = clicar nele
        if (t instanceof HTMLTextAreaElement && !e.ctrlKey) return;
        if (roles.enter >= 0) { e.preventDefault(); submit(roles.enter); }
      } else if (e.key === 'Tab') {
        const all = Array.from(document.querySelectorAll('input:not([type=hidden]), select, textarea, button.btn, button.swatch, button.seg-opt[tabindex="0"]'))
          .filter((n) => n.offsetParent !== null || n === document.activeElement);
        if (!all.length) return;
        const first = all[0], last = all[all.length - 1];
        if (!e.shiftKey && t === last) { e.preventDefault(); first.focus(); }
        else if (e.shiftKey && t === first) { e.preventDefault(); last.focus(); }
      }
    }, true);

    const first = focusables.find((n) => n.offsetParent !== null) || focusables[0];
    if (first) { first.focus(); if (first.select && first.tagName === 'INPUT' && first.type === 'text') first.select(); }

    // mede o tamanho natural (sem limite de altura) e avisa o C++, que limita pela tela
    const measure = () => {
      const r = document.documentElement;
      r.classList.add('measuring');
      const w = Math.ceil(app.offsetWidth), h = Math.ceil(app.offsetHeight);
      r.classList.remove('measuring');
      root.tensho.resize(w, h);
    };
    remeasure = () => requestAnimationFrame(measure);
    const go = () => requestAnimationFrame(() => requestAnimationFrame(measure));
    if (document.fonts && document.fonts.ready) document.fonts.ready.then(go); else go();
  }

  render();
})(typeof window !== 'undefined' ? window : globalThis);
