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

  const getters = new Map();   // controle -> () => valor
  const focusables = [];

  function buildNumber(c) {
    const isInt = c.cls === 'intedit';
    const box = el('div', 'num');
    const input = el('input', null, { type: 'text', inputmode: isInt ? 'numeric' : 'decimal', spellcheck: 'false', autocomplete: 'off' });
    let value = c.value;
    const show = () => { input.value = H.fmtNum(value, isInt); };
    const commit = () => {
      const p = H.parseNum(input.value, isInt);
      if (p !== null) value = H.clamp(p, c.min, c.max);
      show();
    };
    const bump = (dir) => { commit(); value = H.stepValue(c, value, dir); show(); };
    show();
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
    return box;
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

  function buildControl(c, ncols, controls) {
    let node;
    switch (c.cls) {
      case 'label': {
        const title = H.isTitle(c, ncols, controls);
        node = el('div', 'lbl' + (title ? ' title' : '') + (H.isSpacer(c) ? ' spacer' : ''));
        node.textContent = c.label;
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
      case 'intedit': case 'floatedit': node = buildNumber(c); break;
      case 'dropdown': {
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
        const txt = el('span', 'txt'); txt.textContent = c.label;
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
    node.style.gridColumn = (c.x + 1) + ' / span ' + Math.max(1, c.w);
    node.style.gridRow = (c.y + 1) + ' / span ' + Math.max(1, c.h);
    if (c.cls === 'label' || c.cls === 'checkbox') node.style.justifySelf = 'start';
    if (c.cls === 'textbox') node.style.alignSelf = 'stretch';
    return node;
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

  function render() {
    document.title = dialog.title || '';
    const ncols = H.columns(dialog.controls);
    const form = el('div', 'form');
    const grid = el('div', 'grid');
    grid.style.gridTemplateColumns = 'repeat(' + ncols + ', auto)';
    for (const c of dialog.controls) grid.append(buildControl(c, ncols, dialog.controls));
    form.append(grid);

    const roles = H.buttonRoles(dialog.buttons);
    const footer = el('div', 'footer');
    dialog.buttons.forEach((b, i) => {
      const btn = el('button', 'btn' + (i === roles.primary ? ' primary' : ''), { type: 'button' });
      btn.textContent = b.caption || b.label;
      btn.dataset.index = String(i);
      btn.dataset.id = b.id;
      btn.addEventListener('click', () => submit(i));
      footer.append(btn);
    });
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
        const all = Array.from(document.querySelectorAll('input:not([type=hidden]), select, textarea, button.btn, button.swatch'))
          .filter((n) => n.offsetParent !== null || n === document.activeElement);
        if (!all.length) return;
        const first = all[0], last = all[all.length - 1];
        if (!e.shiftKey && t === last) { e.preventDefault(); first.focus(); }
        else if (e.shiftKey && t === first) { e.preventDefault(); last.focus(); }
      }
    }, true);

    const first = focusables[0];
    if (first) { first.focus(); if (first.select && first.tagName === 'INPUT' && first.type === 'text') first.select(); }

    // mede o tamanho natural (sem limite de altura) e avisa o C++, que limita pela tela
    const measure = () => {
      const r = document.documentElement;
      r.classList.add('measuring');
      const w = Math.ceil(app.offsetWidth), h = Math.ceil(app.offsetHeight);
      r.classList.remove('measuring');
      root.tensho.resize(w, h);
    };
    const go = () => requestAnimationFrame(() => requestAnimationFrame(measure));
    if (document.fonts && document.fonts.ready) document.fonts.ready.then(go); else go();
  }

  render();
})(typeof window !== 'undefined' ? window : globalThis);
