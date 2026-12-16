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
      if (it.names) it.names.forEach((n) => out.push(n));
      if (it.preview) H.previewNames(it.preview, out);
      if (it.type === 'curve' && it.hide) Object.keys(it.hide).forEach((n) => out.push(n));
      (it.reveals || []).forEach(walk);
      (it.rows || []).forEach(walk);
    };
    (layout.sections || []).forEach((sec) => { (sec.rows || []).forEach(walk); if (sec.when && sec.when.name) out.push(sec.when.name); });
    if (layout.remember) out.push(layout.remember);
    H.previewList(layout).forEach((p) => H.previewNames(p, out));
    (layout.links || []).forEach((l) => { out.push(l.when); out.push(l.set); });
    Object.keys(layout.hide || {}).forEach((n) => out.push(n));
    return out;
  };

  H.previewNames = function (p, out) {
    (p.colors || []).forEach((n) => out.push(n));
    Object.keys(p.enabled || {}).forEach((k) => out.push(p.enabled[k]));
    if (p.when) out.push(p.when);
  };

  /** `preview` do layout como lista (aceita um objeto ou uma lista de objetos). */
  H.previewList = function (layout) {
    const p = layout && layout.preview;
    if (!p) return [];
    return (Array.isArray(p) ? p : [p]).filter((x) => x && x.type === 'gradient');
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
    const plan = { sections: [], remember: null, extras: [], notes: [], previews: [], links: (layout.links || []).slice(), hidden: [] };
    const parsePreview = (p) => {
      const o = {
        colors: p.colors.map((n) => byName.get(n)),
        enabled: Object.keys(p.enabled || {}).map((n) => [byName.get(n), byName.get(p.enabled[n])]),
        when: p.when ? byName.get(p.when) : null,
        caption: H.tr(p.label, lang) || '',
        cycle: !!p.cycle,
        span: p.span == null ? H.GRAD_SPAN : p.span,
      };
      plan.previews.push(o);
      return o;
    };
    const item = (e) => {
      if (typeof e === 'string') e = { name: e };
      if (e.preview) return { kind: 'preview', pv: parsePreview(e.preview) };
      if (e.type === 'curve') {
        const cs = e.names.map((n) => byName.get(n));
        cs.forEach((c) => used.add(c));
        const hide = Object.keys(e.hide || {}).map((n) => { const c = byName.get(n); used.add(c); return { control: c, mode: e.hide[n] }; });
        const presets = (e.presets || []).map((p) => ({ label: H.tr(p.label, lang) || '', v: p.v.slice() }));
        return { kind: 'curve', controls: cs, hide, presets, label: H.tr(e.label, lang) || '', hint: H.tr(e.hint, lang) || '' };
      }
      if (e.pair) {
        const cs = e.pair.map((n) => byName.get(n));
        cs.forEach((c) => used.add(c));
        const caps = (e.captions || []).map((x) => H.tr(x, lang) || '');
        return { kind: 'pair', controls: cs, label: H.tr(e.label, lang) != null ? H.tr(e.label, lang) : H.labelFor(cs[0], controls), arrow: e.arrow !== false, unit: H.tr(e.unit, lang) || '', captions: caps };
      }
      const c = byName.get(e.name);
      used.add(c);
      const it = { kind: c.cls === 'checkbox' ? 'switch' : 'field', control: c, label: labelOf(c, e.label), ui: e.ui || '', range: e.range || null, unit: H.tr(e.unit, lang) || '', hint: H.tr(e.hint, lang) || '' };
      if (it.kind === 'switch') it.reveals = (e.reveals || []).map(item);
      return it;
    };
    const topPreviews = H.previewList(layout).map(parsePreview);
    plan.topPreviews = topPreviews;
    for (const sec of layout.sections) {
      plan.sections.push({ title: H.tr(sec.title, lang) || '', when: sec.when || null, tab: sec.tab || null, items: (sec.rows || []).map(item) });
    }
    for (const n of Object.keys(layout.hide || {})) { const c = byName.get(n); used.add(c); plan.hidden.push({ control: c, mode: layout.hide[n] }); }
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

  /* ---------- botões, abas e links (2.8) ---------- */

  /** O rótulo do botão do Lua bate com o `spec` do layout (texto, ou { pt, en })? Compara sem acento, caixa nem pontuação. */
  H.matchButton = function (b, spec) {
    if (spec == null) return false;
    const have = [b.label, b.caption].map((x) => H.norm(H.stripMnemonic(x == null ? '' : x))).filter(Boolean);
    const want = (typeof spec === 'string' ? [spec] : Object.keys(spec).map((k) => spec[k])).map((x) => H.norm(H.stripMnemonic(x))).filter(Boolean);
    return have.some((h) => want.includes(h));
  };

  /**
   * Abas do layout, resolvidas contra os botões do diálogo. Dois tipos:
   *  - "switch": cada aba é um modo que o Lua abre por um botão (`button`) e tem o layout `layout`; a ativa é a do
   *    `layoutId` atual. Clicar numa aba equivale a apertar o botão dela (que some do rodapé).
   *  - "local": as abas só mostram/escondem seções (`sec.tab`); `apply` é o botão que aplica naquela aba.
   * Devolve null se o layout não tem abas ou se não der para reconhecê-las (aí os botões ficam no rodapé).
   */
  H.resolveTabs = function (layout, buttons, layoutId, lang) {
    const tabs = layout && Array.isArray(layout.tabs) ? layout.tabs : null;
    if (!tabs || tabs.length < 2) return null;
    if (tabs.every((t) => t.layout)) {
      const active = tabs.findIndex((t) => t.layout === layoutId);
      if (active < 0) return null;
      const out = { kind: 'switch', active, tabs: [], hidden: [] };
      for (let i = 0; i < tabs.length; i++) {
        const t = tabs[i];
        let bi = -1;
        if (i !== active) {
          bi = buttons.findIndex((b) => H.matchButton(b, t.button));
          if (bi < 0) return null;
          out.hidden.push(bi);
        }
        out.tabs.push({ label: H.tr(t.label, lang) || '', button: bi, layout: t.layout });
      }
      return out;
    }
    if (tabs.every((t) => t.id)) {
      const out = { kind: 'local', active: 0, tabs: [], hidden: [] };
      for (const t of tabs) {
        let bi = -1;
        if (t.apply != null) { bi = buttons.findIndex((b) => H.matchButton(b, t.apply)); if (bi < 0) return null; }
        out.tabs.push({ id: t.id, label: H.tr(t.label, lang) || '', apply: bi });
      }
      return out;
    }
    return null;
  };

  /** Índices dos botões do rodapé, na ordem do Lua (esquerda para a direita), sem os escondidos. */
  H.footerOrder = function (buttons, hidden) {
    const hide = new Set(hidden || []);
    return buttons.map((b, i) => i).filter((i) => !hide.has(i));
  };

  /** Botões escondidos nas abas locais: os `apply` das outras abas. */
  H.localHidden = function (tabs, active) {
    const out = [];
    tabs.tabs.forEach((t, i) => { if (t.apply >= 0 && i !== active) out.push(t.apply); });
    return out;
  };

  /** Efeitos de um `links` quando o controle `name` passa a valer `value`: [{ set, to }]. */
  H.linkEffects = function (links, name, value) {
    const out = [];
    for (const l of links || []) if (l.when === name && l.is === value) out.push({ set: l.set, to: l.to });
    return out;
  };

  /* ---------- prévia do gradiente ---------- */

  /** "#RRGGBB(AA)" -> [r,g,b] */
  H.rgb = function (hex) {
    const m = /^#?([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})/i.exec(String(hex));
    return m ? [parseInt(m[1], 16), parseInt(m[2], 16), parseInt(m[3], 16)] : [0, 0, 0];
  };

  /** Cores que entram na faixa: a cor vale se não tem interruptor ou se o interruptor está ligado. */
  H.activeColors = function (colors, enabledOf) {
    return colors.filter((c, i) => enabledOf(i));
  };

  /** O acgrad do Lua recebe total=100 e l=local*100+1, então o fator é local*100/99 (chega ao fim em 99% do trecho). */
  H.GRAD_SPAN = 0.99;

  /** CSS da faixa: as cores na ordem, igualmente espaçadas (a letra k de n fica em k/(n-1)), com o mesmo trecho do acgrad. */
  H.gradientCss = function (hexes, opts) {
    opts = opts || {};
    if (opts.cycle && hexes.length > 1) hexes = hexes.concat([hexes[0]]);
    const span = opts.span == null ? H.GRAD_SPAN : opts.span;
    if (!hexes.length) return 'none';
    const c = hexes.map((h) => '#' + String(h).replace('#', '').slice(0, 6).toUpperCase());
    if (c.length === 1) return 'linear-gradient(90deg, ' + c[0] + ', ' + c[0] + ')';
    const n = c.length - 1;
    const pct = (v) => (Math.round(v * 10000) / 100) + '%';
    const stops = [];
    for (let k = 0; k < n; k++) {
      stops.push(c[k] + ' ' + pct(k / n));
      stops.push(c[k + 1] + ' ' + pct((k + span) / n));
    }
    stops.push(c[n] + ' 100%');
    return 'linear-gradient(90deg, ' + stops.join(', ') + ')';
  };

  /** A cor da posição `f` (0..1) com a mesma conta do tensho_gradient.lua (acgrad entre pontos vizinhos, canal arredondado). */
  H.gradientAt = function (hexes, f) {
    if (hexes.length === 1) return H.rgb(hexes[0]);
    const n = hexes.length - 1;
    const fl = f * n;
    const k = Math.min(Math.floor(fl) + 1, n);
    const local = fl - (k - 1);
    const a = H.rgb(hexes[k - 1]), b = H.rgb(hexes[k]);
    const fac = Math.max(0, Math.min(1, (local * 100) / 99));
    return a.map((v, i) => Math.max(0, Math.min(255, Math.floor(fac * (b[i] - v) + v + 0.5))));
  };

  /* ---------- curva de aceleração (bézier cúbica, como o Curves) ---------- */

  H.CURVE_RANGE = { x: [0, 1], y: [-0.6, 1.6] };

  /** x(t) ou y(t) da bézier cúbica de (0,0) a (1,1) com os controles p1 e p2. */
  H.bez = function (t, p1, p2) {
    const u = 1 - t;
    return 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t;
  };

  /** Progresso y para o tempo x (0..1): resolve t em x(t)=x por Newton, com bisseção de reserva (x1, x2 em 0..1). */
  H.bezierY = function (x, x1, y1, x2, y2) {
    x = Math.max(0, Math.min(1, x));
    if (x === 0 || x === 1) return x;
    x1 = Math.max(0, Math.min(1, x1)); x2 = Math.max(0, Math.min(1, x2));
    let t = x;
    for (let i = 0; i < 8; i++) {
      const err = H.bez(t, x1, x2) - x;
      if (Math.abs(err) < 1e-7) return H.bez(t, y1, y2);
      const d = 3 * (1 - t) * (1 - t) * x1 + 6 * (1 - t) * t * (x2 - x1) + 3 * t * t * (1 - x2);
      if (Math.abs(d) < 1e-6) break;
      t -= err / d;
    }
    let lo = 0, hi = 1;
    t = x;
    for (let i = 0; i < 50; i++) {
      const v = H.bez(t, x1, x2);
      if (Math.abs(v - x) < 1e-7) break;
      if (v < x) lo = t; else hi = t;
      t = (lo + hi) / 2;
    }
    return H.bez(t, y1, y2);
  };

  /** "0.42, 0, 0.58, 1" (ou "cubic-bezier(...)") -> [x1,y1,x2,y2], ou null. x1 e x2 ficam em 0..1. */
  H.parseCurve = function (text) {
    const m = String(text).replace(/cubic-bezier|[()]/gi, ' ').split(/[\s,;]+/).filter(Boolean);
    if (m.length !== 4) return null;
    const v = m.map((x) => H.parseNum(x, false));
    if (v.some((x) => x === null)) return null;
    return H.clampCurve(v);
  };

  H.clampCurve = function (v) {
    const R = H.CURVE_RANGE;
    return [H.clamp(v[0], R.x[0], R.x[1]), H.clamp(v[1], R.y[0], R.y[1]), H.clamp(v[2], R.x[0], R.x[1]), H.clamp(v[3], R.y[0], R.y[1])];
  };

  H.fmtCurve = function (v) { return v.map((x) => H.fmtNum(Math.round(x * 1000) / 1000, false)).join(', '); };

  /** Interpola os 4 números (para animar a troca de predefinição). */
  H.lerpCurve = function (a, b, p) { return a.map((x, i) => x + (b[i] - x) * p); };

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
    } else if (m.type === 'dialog') {
      if (root.__tensho_load && m.dialog) root.__tensho_load(m.dialog);
    } else if (m.type === 'theme') {
      applyTheme(m.ui);
      root.tensho.theme = m.ui;
      document.dispatchEvent(new CustomEvent('tensho-theme', { detail: m.ui }));
    }
  });
  applyTheme(init.theme);

  /* ---------- diálogo do Automation 4 ---------- */
  let dialog = init.dialog;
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
  const ICON_PAUSE = '<svg viewBox="0 0 24 24" fill="currentColor"><rect x="6" y="5" width="4" height="14" rx="1"/><rect x="14" y="5" width="4" height="14" rx="1"/></svg>';
  const ICON_PLAY = '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M7 4.5v15a1 1 0 0 0 1.5.86l12-7.5a1 1 0 0 0 0-1.72l-12-7.5A1 1 0 0 0 7 4.5z"/></svg>';

  const lang = init.lang === 'pt' ? 'pt' : 'en';
  const getters = new Map();   // controle -> () => valor
  const focusables = [];
  const nodes = new Map();     // controle -> nó raiz (para o layout mostrar/esconder)
  const reduceMotion = () => !!(root.matchMedia && root.matchMedia('(prefers-reduced-motion: reduce)').matches);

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
        btn.dispatchEvent(new Event('change', { bubbles: true }));   // a prévia do gradiente escuta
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
  function submit(index, keep) {
    if (sent) return;
    sent = true;
    if (keep) document.documentElement.classList.add('busy');   // o Lua vai mandar o próximo diálogo para esta mesma janela
    post({ type: 'submit', button: index, values: collect(), keep: !!keep });
  }

  /* ---------- curva de aceleração (type "curve") ---------- */
  const SVGNS = 'http://www.w3.org/2000/svg';
  const sv = (tag, attrs) => { const e = document.createElementNS(SVGNS, tag); for (const k in attrs || {}) e.setAttribute(k, attrs[k]); return e; };

  /** Editor de bézier cúbica estilo Flow: grade, duas alças, predefinições, os 4 números e uma bolinha em loop.
   *  Os quatro controles do diálogo (`names`) continuam existindo: o kit só desenha e devolve os números. */
  function buildCurve(item) {
    const cs = item.controls;
    let v = H.clampCurve(cs.map((c) => Number(c.value) || 0));
    const U = 128, PX = 12, PY = 12;
    const X0 = -0.04, X1 = 1.04, Y0 = -0.7, Y1 = 1.7;
    const W = Math.round((X1 - X0) * U + 2 * PX), Hh = Math.round((Y1 - Y0) * U + 2 * PY);
    const gx = (x) => PX + (x - X0) * U, gy = (y) => PY + (Y1 - y) * U;

    const box = el('div', 'curve');
    const plot = el('div', 'curve-plot');
    const svg = sv('svg', { viewBox: '0 0 ' + W + ' ' + Hh, width: W, height: Hh, class: 'curve-svg', role: 'img' });
    // grade: quadrado 0..1 com divisões de 0,25; fora dele, a área de overshoot
    svg.append(sv('rect', { x: gx(0), y: gy(1), width: U, height: U, class: 'curve-box' }));
    for (let i = 0; i <= 4; i++) {
      svg.append(sv('line', { x1: gx(i / 4), y1: gy(0), x2: gx(i / 4), y2: gy(1), class: 'curve-grid' }));
      svg.append(sv('line', { x1: gx(0), y1: gy(i / 4), x2: gx(1), y2: gy(i / 4), class: 'curve-grid' }));
    }
    svg.append(sv('line', { x1: gx(0), y1: gy(0), x2: gx(1), y2: gy(1), class: 'curve-diag' }));
    const hl1 = sv('line', { class: 'curve-arm' }), hl2 = sv('line', { class: 'curve-arm' });
    const path = sv('path', { class: 'curve-path' });
    const ballDot = sv('circle', { r: 5, class: 'curve-ball' });
    svg.append(hl1, hl2, path, ballDot);
    const mkHandle = (k) => {
      const h = sv('circle', { r: 7, class: 'curve-handle h' + k, tabindex: '0', role: 'slider', 'aria-label': 'P' + k });
      svg.append(h);
      return h;
    };
    const h1 = mkHandle(1), h2 = mkHandle(2);
    const rail = el('div', 'curve-rail');
    const railBall = el('i');
    rail.append(railBall);
    plot.append(svg, rail);

    const side = el('div', 'curve-side');
    const chips = el('div', 'curve-presets');
    const field = el('input', 'curve-text', { type: 'text', spellcheck: 'false', autocomplete: 'off', 'aria-label': item.label || 'cubic-bezier' });
    const toolbar = el('div', 'curve-bar');
    const pauseBtn = el('button', 'curve-pause', { type: 'button' });
    toolbar.append(field, pauseBtn);
    side.append(chips, toolbar);
    box.append(plot, side);

    // os 4 controles do diálogo: entradas escondidas com o `name` (para o Lua, para a fumaça e para quem quiser ligar nelas)
    const hid = cs.map((c, i) => {
      const inp = el('input', null, { type: 'hidden' });
      inp.dataset.name = c.name;
      inp.addEventListener('input', () => { const n = H.parseNum(inp.value, false); if (n !== null) { v[i] = n; v = H.clampCurve(v); draw(); } });
      box.append(inp);
      getters.set(c, () => Math.round(v[i] * 1e4) / 1e4);
      nodes.set(c, inp);
      return inp;
    });
    for (const hd of item.hide || []) {
      createNode(hd.control, 2, dialog.controls, {});
      if (hd.mode === 'first') getters.set(hd.control, () => (hd.control.items || [])[0]);
    }

    const sameAs = (a, b) => a.every((x, i) => Math.abs(x - b[i]) < 0.0005);
    const presetBtns = item.presets.map((p) => {
      const b = el('button', 'curve-chip', { type: 'button', title: p.label });
      const ic = sv('svg', { viewBox: '0 0 28 28', width: 28, height: 28, class: 'curve-mini' });
      let d = 'M3 25';
      for (let i = 1; i <= 24; i++) { const x = i / 24; d += ' L' + (3 + 22 * x).toFixed(2) + ' ' + (25 - 22 * Math.max(-0.2, Math.min(1.2, H.bezierY(x, p.v[0], p.v[1], p.v[2], p.v[3])))).toFixed(2); }
      ic.append(sv('path', { d }));
      const t = el('span'); t.textContent = p.label;
      b.append(ic, t);
      b.addEventListener('click', () => animateTo(H.clampCurve(p.v)));
      chips.append(b);
      return b;
    });

    function draw() {
      const p1 = [gx(v[0]), gy(v[1])], p2 = [gx(v[2]), gy(v[3])];
      path.setAttribute('d', 'M' + gx(0) + ' ' + gy(0) + ' C' + p1[0] + ' ' + p1[1] + ' ' + p2[0] + ' ' + p2[1] + ' ' + gx(1) + ' ' + gy(1));
      hl1.setAttribute('x1', gx(0)); hl1.setAttribute('y1', gy(0)); hl1.setAttribute('x2', p1[0]); hl1.setAttribute('y2', p1[1]);
      hl2.setAttribute('x1', gx(1)); hl2.setAttribute('y1', gy(1)); hl2.setAttribute('x2', p2[0]); hl2.setAttribute('y2', p2[1]);
      h1.setAttribute('cx', p1[0]); h1.setAttribute('cy', p1[1]); h2.setAttribute('cx', p2[0]); h2.setAttribute('cy', p2[1]);
      h1.setAttribute('aria-valuetext', v[0].toFixed(2) + ', ' + v[1].toFixed(2)); h2.setAttribute('aria-valuetext', v[2].toFixed(2) + ', ' + v[3].toFixed(2));
      if (document.activeElement !== field) field.value = H.fmtCurve(v);
      field.removeAttribute('aria-invalid');
      hid.forEach((inp, i) => { inp.value = String(Math.round(v[i] * 1e4) / 1e4); });
      presetBtns.forEach((b, i) => b.setAttribute('aria-pressed', String(sameAs(v, H.clampCurve(item.presets[i].v)))));
    }

    // bolinha: o tempo anda linear em x, o progresso é y(x); em loop, com uma pausa no fim
    let paused = reduceMotion(), raf = 0, t0 = 0;
    const PERIOD = 1700, HOLD = 450;
    const placeBall = (x) => {
      const y = H.bezierY(x, v[0], v[1], v[2], v[3]);
      ballDot.setAttribute('cx', gx(x)); ballDot.setAttribute('cy', gy(y));
      railBall.style.transform = 'translateY(' + (-y * U) + 'px)';
    };
    const tick = (ts) => {
      raf = 0;
      if (paused || !box.isConnected) return;
      if (!t0) t0 = ts;
      const ph = (ts - t0) % (PERIOD + HOLD);
      placeBall(Math.min(1, ph / PERIOD));
      raf = requestAnimationFrame(tick);
    };
    const pauseTitle = (p) => (p ? (lang === 'pt' ? 'Reproduzir a bolinha' : 'Play the ball') : (lang === 'pt' ? 'Pausar a bolinha' : 'Pause the ball'));
    const setPaused = (p) => {
      paused = p;
      pauseBtn.innerHTML = p ? ICON_PLAY : ICON_PAUSE;
      pauseBtn.setAttribute('aria-pressed', String(p));
      pauseBtn.title = pauseTitle(p);
      if (!p) { t0 = 0; if (!raf) raf = requestAnimationFrame(tick); } else placeBall(1);
    };
    pauseBtn.addEventListener('click', () => setPaused(!paused));

    // alças: arrastar segue o ponteiro, sem animação
    let anim = 0;
    const stopAnim = () => { if (anim) { cancelAnimationFrame(anim); anim = 0; } };
    const changed = () => { hid[0].dispatchEvent(new Event('change', { bubbles: true })); if (paused) placeBall(1); };
    const toUnits = (ev) => {
      const r = svg.getBoundingClientRect();
      const px = (ev.clientX - r.left) * (W / r.width), py = (ev.clientY - r.top) * (Hh / r.height);
      return [X0 + (px - PX) / U, Y1 - (py - PY) / U];
    };
    const wire = (h, ix) => {
      // o arraste ouve a janela (não depende da captura do ponteiro, que alguns hospedeiros soltam)
      const move = (ev) => {
        const [x, y] = toUnits(ev);
        v[ix] = x; v[ix + 1] = y;
        v = H.clampCurve(v);
        draw(); changed();
      };
      const up = () => {
        h.classList.remove('drag');
        window.removeEventListener('pointermove', move);
        window.removeEventListener('pointerup', up);
        window.removeEventListener('pointercancel', up);
      };
      h.addEventListener('pointerdown', (ev) => {
        ev.preventDefault();
        stopAnim();
        try { h.setPointerCapture(ev.pointerId); } catch (e) { /* sem captura: os ouvintes da janela cobrem */ }
        h.classList.add('drag');
        h.focus();
        window.addEventListener('pointermove', move);
        window.addEventListener('pointerup', up);
        window.addEventListener('pointercancel', up);
      });
      h.addEventListener('keydown', (ev) => {
        const st = ev.shiftKey ? 0.1 : 0.01;
        const d = { ArrowLeft: [-st, 0], ArrowRight: [st, 0], ArrowUp: [0, st], ArrowDown: [0, -st] }[ev.key];
        if (!d) return;
        ev.preventDefault();
        stopAnim();
        v[ix] += d[0]; v[ix + 1] += d[1];
        v = H.clampCurve(v);
        draw(); changed();
      });
    };
    wire(h1, 0); wire(h2, 2);

    /** Predefinição: interpola os 4 números em 180 ms (cubic-bezier(0.23,1,0.32,1)); com movimento reduzido, direto. */
    function animateTo(target) {
      stopAnim();
      const from = v.slice();
      if (reduceMotion() || sameAs(from, target)) { v = target.slice(); draw(); changed(); return; }
      const t1 = performance.now();
      const step = (now) => {
        const p = Math.min(1, (now - t1) / 180);
        v = H.lerpCurve(from, target, H.bezierY(p, 0.23, 1, 0.32, 1));
        draw();
        if (p < 1) anim = requestAnimationFrame(step); else { anim = 0; v = target.slice(); draw(); changed(); }
      };
      anim = requestAnimationFrame(step);
    }

    field.addEventListener('input', () => {
      const p = H.parseCurve(field.value);
      if (p) { stopAnim(); v = p; draw(); changed(); } else field.setAttribute('aria-invalid', 'true');
    });
    field.addEventListener('blur', () => { field.value = H.fmtCurve(v); field.removeAttribute('aria-invalid'); });
    field.addEventListener('focus', () => field.select());

    focusables.push(field);
    draw();
    setPaused(paused);
    placeBall(paused ? 1 : 0);
    if (item.hint) box.title = item.hint;
    box.dataset.curve = cs.map((c) => c.name).join(',');
    return box;
  }

  /* ---------- prévia do gradiente ---------- */
  function buildPreview(pv) {
    const wrap = el('div', 'gprev', { 'aria-hidden': 'true' });
    const bar = el('i');
    wrap.append(bar);
    wrap.refresh = () => {
      let on = true;
      if (pv.when) { const g = getters.get(pv.when); on = !!(g && g()); }
      wrap.hidden = !on;
      const gate = new Map(pv.enabled);
      const cols = [];
      for (const c of pv.colors) {
        const sw = gate.get(c);
        if (sw) { const g = getters.get(sw); if (!(g && g())) continue; }
        const g = getters.get(c);
        if (g) cols.push(String(g()).slice(0, 7));
      }
      bar.style.background = H.gradientCss(cols, { cycle: pv.cycle, span: pv.span });
      wrap.dataset.colors = cols.join(',');
    };
    return wrap;
  }

  /* ---------- abas ---------- */
  /** Controle segmentado de abas no topo. `onPick(i)` quando o usuário escolhe outra. */
  function buildTabs(tabs) {
    const bar = el('div', 'tabbar');
    const seg = el('div', 'seg tabs', { role: 'tablist' });
    seg.style.setProperty('--n', String(tabs.tabs.length));
    seg.append(el('span', 'seg-ind'));
    const btns = tabs.tabs.map((t, i) => {
      const b = el('button', 'seg-opt tab', { type: 'button', role: 'tab' });
      b.textContent = t.label;
      b.addEventListener('click', () => bar.onPick(i));
      seg.append(b);
      return b;
    });
    bar.append(seg);
    seg.addEventListener('keydown', (e) => {
      const at = btns.findIndex((b) => b.getAttribute('aria-selected') === 'true');
      let to = -1;
      if (e.key === 'ArrowRight') to = Math.min(btns.length - 1, at + 1);
      else if (e.key === 'ArrowLeft') to = Math.max(0, at - 1);
      if (to >= 0 && to !== at) { e.preventDefault(); bar.onPick(to); }
    });
    bar.setActive = (i) => {
      seg.style.setProperty('--i', String(i));
      btns.forEach((b, k) => { b.setAttribute('aria-selected', String(k === i)); b.tabIndex = k === i ? 0 : -1; });
    };
    bar.focusActive = () => { const b = btns.find((x) => x.getAttribute('aria-selected') === 'true'); if (b) b.focus(); };
    bar.sig = tabs.kind + ':' + tabs.tabs.map((t) => t.label).join('|');
    bar.setActive(tabs.active);
    return bar;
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
    return { form, remember: null, setTab: null };
  }

  /* ---------- layout por ferramenta ---------- */
  function renderLayout(plan, tabs) {
    const form = el('div', 'form layout');
    const conditional = [];
    const ctrlNode = (c, extra) => createNode(c, 2, dialog.controls, Object.assign({ layout: true }, extra || {}));
    const unitNode = (text) => { const u = el('span', 'unit'); u.textContent = text; return u; };
    const pairNode = (it) => {
      const pair = el('div', 'pair');
      it.controls.forEach((c, k) => {
        if (k) { const a = el('span', 'arrow'); if (it.arrow) a.innerHTML = ARROW_RIGHT; pair.append(a); }
        const n = ctrlNode(c);
        if (it.captions && it.captions[k]) {
          const cap = el('div', 'cap');
          const t = el('span', 'cap-t'); t.textContent = it.captions[k];
          cap.append(t, n);
          pair.append(cap);
        } else pair.append(n);
      });
      if (it.unit) pair.append(unitNode(it.unit));
      return pair;
    };
    /** O controle de um item, sem rótulo (usado também dentro de um interruptor). */
    const control = (it) => {
      if (it.kind === 'pair') return pairNode(it);
      if (it.kind === 'curve') return buildCurve(it);
      const wrap = el('div', 'rctl');
      wrap.append(ctrlNode(it.control, { ui: it.ui, range: it.range }));
      if (it.unit) wrap.append(unitNode(it.unit));
      return wrap;
    };
    const wide = (it) => it.kind === 'pair' ? it.controls.length >= 3 : (it.reveals || []).some(wide);   // várias amostras de cor na linha: o rótulo fica estreito
    const row = (it) => {
      if (it.kind === 'preview') { const r = el('div', 'row prevrow'); r.append(makePreview(it.pv)); return r; }
      if (it.kind === 'curve') { const r = el('div', 'row curverow'); r.append(buildCurve(it)); return r; }
      if (it.kind === 'switch') {
        const r = el('div', 'row switchrow' + (wide(it) ? ' wide' : ''));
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
      const r = el('div', 'row' + (wide(it) ? ' wide' : ''));
      const lab = el('div', 'rlabel'); lab.textContent = it.label;
      if (it.hint) r.title = it.hint;
      r.append(lab, control(it));
      return r;
    };
    // faixas de prévia (gradiente): acima das seções
    const previews = [];
    const makePreview = (pv) => { const w = buildPreview(pv); previews.push(w); return w; };
    if (plan.topPreviews.length) {
      const pbox = el('div', 'gprevs');
      for (const pv of plan.topPreviews) {
        if (pv.caption) { const t = el('div', 'gprev-cap'); t.textContent = pv.caption; pbox.append(t); }
        pbox.append(makePreview(pv));
      }
      form.append(pbox);
    }
    const sections = plan.sections.slice();
    if (plan.extras.length || plan.notes.length) sections.push({ title: plan.sections.length ? (lang === 'pt' ? 'Outros' : 'Other') : '', when: null, tab: null, items: plan.extras, notes: plan.notes });
    let activeTab = tabs && tabs.kind === 'local' ? tabs.active : -1;
    const tabIds = tabs && tabs.kind === 'local' ? tabs.tabs.map((t) => t.id) : [];
    for (const sec of sections) {
      const box = el('section', 'sec');
      if (sec.title) { const t = el('h2', 'sec-title'); t.textContent = sec.title; box.append(t); }
      for (const it of sec.items) box.append(row(it));
      for (const n of sec.notes || []) { const d = el('div', 'note'); d.textContent = n; box.append(d); }
      conditional.push({ box, when: sec.when, tab: sec.tab });
      form.append(box);
    }
    for (const h of plan.hidden) {
      createNode(h.control, 2, dialog.controls, {});
      if (h.mode === 'first') getters.set(h.control, () => (h.control.items || [])[0]);
    }
    // seções condicionais ("só aparece quando o modo é X") e por aba: reavaliadas a cada mudança
    const byName = new Map(dialog.controls.map((c) => [c.name, c]));
    const evalWhen = () => {
      for (const s of conditional) {
        let show = true;
        if (s.when) { const c = byName.get(s.when.name); const g = c && getters.get(c); show = !!(g && H.whenMatches(s.when, c, g())); }
        if (show && s.tab && tabIds.length) show = tabIds[activeTab] === s.tab;
        s.box.hidden = !show;
      }
    };
    const refreshPreviews = () => previews.forEach((p) => p.refresh());
    // links: ligar um interruptor liga outro (ligar a cor de entrada/saída liga "Alpha/Cor"); desligar não desliga o outro
    const nodeByName = new Map();
    for (const [c, n] of nodes) if (c.name) nodeByName.set(c.name, n);
    form.addEventListener('change', (e) => {
      const t = e.target;
      if (t instanceof HTMLInputElement && t.type === 'checkbox') {
        const holder = t.closest('[data-name]');
        if (holder) for (const ef of H.linkEffects(plan.links, holder.dataset.name, t.checked)) {
          const tn = nodeByName.get(ef.set);
          const inp = tn && tn.querySelector('input[type=checkbox]');
          if (inp && inp.checked !== ef.to) { inp.checked = ef.to; inp.dispatchEvent(new Event('change', { bubbles: true })); }
        }
      }
      evalWhen(); refreshPreviews(); remeasure();
    });
    form.addEventListener('input', () => { evalWhen(); refreshPreviews(); });
    evalWhen(); refreshPreviews();
    let remember = null;
    if (plan.remember) {
      remember = ctrlNode(plan.remember, { label: plan.remember.label });
      remember.classList.add('remember');
      if (plan.remember.hint) remember.title = plan.remember.hint;
    }
    return {
      form, remember,
      setTab: tabs && tabs.kind === 'local' ? (i) => { activeTab = i; evalWhen(); } : null,
    };
  }

  let remeasure = () => {};
  let tabsEl = null;                 // a faixa de abas sobrevive à troca de diálogo (o indicador desliza em vez de recomeçar)
  let cur = { roles: { enter: -1, esc: -1, primary: -1 }, enterIndex: () => -1 };
  let keysBound = false;
  let focusTabs = false;

  function bindKeys() {
    if (keysBound) return;
    keysBound = true;
    document.addEventListener('keydown', (e) => {
      if (e.isComposing || document.documentElement.classList.contains('busy')) return;
      const t = e.target;
      if (e.key === 'Escape') {
        if (e.defaultPrevented) return;
        if (cur.roles.esc >= 0) { e.preventDefault(); submit(cur.roles.esc); }
      } else if (e.key === 'Enter') {
        if (t instanceof HTMLButtonElement && !t.classList.contains('tab') && !e.ctrlKey) return;   // Enter num botão = clicar nele (na aba, aplica)
        if (t instanceof HTMLTextAreaElement && !e.ctrlKey) return;
        const en = cur.enterIndex();
        if (en >= 0) { e.preventDefault(); submit(en); }
      } else if (e.key === 'Tab') {
        const all = Array.from(document.querySelectorAll('input:not([type=hidden]), select, textarea, button.btn, button.swatch, button.curve-chip, button.curve-pause, button.seg-opt[tabindex="0"], .curve-handle'))
          .filter((n) => (n.offsetParent !== null || n instanceof SVGElement || n === document.activeElement) && !n.closest('[hidden]'));
        if (!all.length) return;
        const first = all[0], last = all[all.length - 1];
        if (!e.shiftKey && t === last) { e.preventDefault(); first.focus(); }
        else if (e.shiftKey && t === first) { e.preventDefault(); last.focus(); }
      }
    }, true);
  }

  function render() {
    getters.clear(); nodes.clear(); focusables.length = 0;
    sent = false;
    document.documentElement.classList.remove('busy');
    document.documentElement.classList.remove('has-layout');
    document.title = dialog.title || '';
    const controls = dialog.controls;
    const layout = H.pickLayout(root.__tensho_layouts, dialog.layout, dialog.title || (controls.find((c) => H.isTitle(c, H.columns(controls), controls)) || {}).label);
    const plan = layout ? H.buildPlan(layout, controls, lang) : null;
    const tabs = plan ? H.resolveTabs(layout, dialog.buttons, dialog.layout || '', lang) : null;
    const { form, remember, setTab } = plan ? renderLayout(plan, tabs) : renderAuto();
    if (plan) document.documentElement.classList.add('has-layout');

    const roles = H.buttonRoles(dialog.buttons);
    const btns = [];
    let activeLocal = tabs && tabs.kind === 'local' ? tabs.active : -1;
    const hiddenNow = () => (tabs ? (tabs.kind === 'switch' ? tabs.hidden : H.localHidden(tabs, activeLocal)) : []);
    const primaryNow = () => {
      if (tabs && tabs.kind === 'local' && tabs.tabs[activeLocal].apply >= 0) return tabs.tabs[activeLocal].apply;
      return roles.primary;
    };
    const footer = el('div', 'footer');
    if (remember) footer.append(remember);
    footer.append(el('span', 'grow'));
    // os botões ficam na ordem em que o Lua os passou, da esquerda para a direita; o `ok` só ganha o destaque
    dialog.buttons.forEach((b, i) => {
      const btn = el('button', 'btn', { type: 'button' });
      btn.textContent = H.stripMnemonic(b.caption || b.label);
      btn.dataset.index = String(i);
      btn.dataset.id = b.id;
      btn.addEventListener('click', () => submit(i));
      btns[i] = btn;
      footer.append(btn);
    });
    const paintButtons = () => {
      const hide = new Set(hiddenNow()), prim = primaryNow();
      btns.forEach((b, i) => { b.hidden = hide.has(i); b.classList.toggle('primary', i === prim); });
    };
    paintButtons();
    cur = {
      roles,
      enterIndex: () => (tabs && tabs.kind === 'local' && tabs.tabs[activeLocal].apply >= 0 ? tabs.tabs[activeLocal].apply : roles.enter),
    };
    bindKeys();

    // faixa de abas
    let bar = null;
    if (tabs) {
      const sig = tabs.kind + ':' + tabs.tabs.map((t) => t.label).join('|');
      if (tabsEl && tabsEl.sig === sig) { bar = tabsEl; bar.setActive(tabs.active); }
      else bar = buildTabs(tabs);
      // a faixa sobrevive entre diálogos: o que o clique faz vale sempre para o diálogo atual
      bar.onPick = (i) => {
        if (tabs.kind === 'switch') {
          if (i === tabs.active || sent) return;
          bar.setActive(i);               // o indicador começa a deslizar já; o conteúdo troca quando o Lua responder
          focusTabs = true;
          submit(tabs.tabs[i].button, true);
        } else {
          activeLocal = i;
          bar.setActive(i);
          if (setTab) setTab(i);
          paintButtons();
          remeasure();
        }
      };
      if (tabs.kind === 'local') bar.setActive(activeLocal);
    }
    tabsEl = bar;

    const app = document.getElementById('app');
    app.replaceChildren();
    if (bar) app.append(bar);
    app.append(form);
    if (dialog.buttons.length) app.append(footer);

    const first = focusables.find((n) => n.offsetParent !== null) || focusables[0];
    if (focusTabs && bar) { focusTabs = false; bar.focusActive(); }
    else if (first) { first.focus(); if (first.select && first.tagName === 'INPUT' && first.type === 'text') first.select(); }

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

  // o C++ manda o diálogo seguinte para esta mesma janela (modos como abas): troca o conteúdo sem fechar nem piscar
  root.__tensho_load = (d) => { dialog = d; render(); };
  render();
})(typeof window !== 'undefined' ? window : globalThis);
