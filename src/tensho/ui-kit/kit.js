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

  /** Cor digitada: "#RRGGBB", "RRGGBB", "#RGB" ou, com alfa, "#RRGGBBAA". Sem o alfa, mantém `alpha`. null se não for cor. */
  H.parseHex = function (text, hasAlpha, alpha) {
    let t = String(text).trim().replace(/^#/, '');
    if (/^[0-9a-f]{3}$/i.test(t)) t = t.replace(/./g, '$&$&');
    if (!/^[0-9a-f]{6}$/i.test(t) && !(hasAlpha && /^[0-9a-f]{8}$/i.test(t))) return null;
    return { hex: '#' + t.slice(0, 6).toUpperCase(), alpha: t.length === 8 ? parseInt(t.slice(6), 16) : (alpha | 0) };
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
      if (it.type === 'ease') it.names.forEach((n) => out.push(n));
      if (it.type === 'frame') { out.push(it.x); out.push(it.y); (it.fields || []).forEach(walk); }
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
    (p.styles || []).forEach((n) => out.push(n));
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
        colors: (p.styles || p.colors).map((n) => byName.get(n)),
        styleKey: p.styles ? (p.key || 'c1') : null,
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
      if (e.type === 'ease') {
        const cs = e.names.map((n) => byName.get(n));
        cs.forEach((c) => used.add(c));
        return { kind: 'ease', controls: cs, label: H.tr(e.label, lang) || '' };
      }
      if (e.type === 'frame') {
        const cx = byName.get(e.x), cy = byName.get(e.y);
        used.add(cx); used.add(cy);
        return { kind: 'frame', cx, cy, fields: (e.fields || []).map(item), label: H.tr(e.label, lang) || '' };
      }
      if (e.pair) {
        const cs = e.pair.map((n) => byName.get(n));
        cs.forEach((c) => used.add(c));
        const caps = (e.captions || []).map((x) => H.tr(x, lang) || '');
        return { kind: 'pair', controls: cs, label: H.tr(e.label, lang) != null ? H.tr(e.label, lang) : H.labelFor(cs[0], controls), arrow: e.arrow !== false, unit: H.tr(e.unit, lang) || '', captions: caps, labels: (e.labels || []).map((x) => H.tr(x, lang) || ''), mode: e.mode || null };
      }
      const c = byName.get(e.name);
      used.add(c);
      const it = { kind: c.cls === 'checkbox' ? 'switch' : 'field', control: c, label: labelOf(c, e.label), ui: e.ui || '', range: e.range || null, unit: H.tr(e.unit, lang) || '', hint: H.tr(e.hint, lang) || '' };
      if (it.kind === 'switch') it.reveals = (e.reveals || []).map(item);
      if (e.mode) it.mode = e.mode;
      return it;
    };
    const topPreviews = H.previewList(layout).map(parsePreview);
    plan.topPreviews = topPreviews;
    for (const sec of layout.sections) {
      plan.sections.push({ title: H.tr(sec.title, lang) || '', when: sec.when || null, tab: sec.tab || null, col: sec.col == null ? null : Number(sec.col), items: (sec.rows || []).map(item) });
    }
    for (const n of Object.keys(layout.hide || {})) { const c = byName.get(n); used.add(c); plan.hidden.push({ control: c, mode: layout.hide[n] }); }
    if (layout.remember) { plan.remember = byName.get(layout.remember); used.add(plan.remember); }
    else {
      // sem `remember` no layout: o "Lembrar último" (pelo rótulo ou pelo nome rem_*) vai para o rodapé mesmo assim
      const rc = H.findRemember(controls);
      if (rc) { plan.remember = rc; used.add(rc); }
    }
    plan.modes = layout.modes || null;
    plan.loop = !!layout.loop;
    plan.columns = layout.columns || null;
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

  /* ---------- 2.9: Lembrar último no rodapé, famílias de layout, modos e prévia em loop ---------- */

  /** O checkbox "Lembrar último" do diálogo: pelo rótulo (pt/en) ou pelo nome rem / rem_*. */
  H.findRemember = function (controls) {
    const want = ['lembrarultimo', 'rememberlast'];
    return controls.find((c) => c.cls === 'checkbox' && (/^rem(_|$)/.test(c.name || '') || want.includes(H.norm(H.stripMnemonic(c.label || ''))))) || null;
  };

  /**
   * Layout e plano para o diálogo. O Lua das ferramentas não diz em que modo está (Gradient: Cores/Estilos, Curves:
   * Simples/Bézier): se o layout do id não bate com os controles, tenta os outros da mesma `family`.
   * Devolve { id, layout, plan } (plan null = layout `auto`: grade do Lua com os extras do kit) ou null.
   */
  H.pickPlan = function (layouts, id, title, controls, lang) {
    const first = H.pickLayout(layouts, id, title);
    if (!first) return null;
    const idOf = (l) => Object.keys(layouts).find((k) => layouts[k] === l);
    if (first.auto) return { id: idOf(first), layout: first, plan: null };
    let plan = H.buildPlan(first, controls, lang);
    if (plan) return { id: idOf(first), layout: first, plan };
    if (first.family) {
      for (const k of Object.keys(layouts)) {
        const l = layouts[k];
        if (l === first || l.family !== first.family) continue;
        plan = H.buildPlan(l, controls, lang);
        if (plan) return { id: k, layout: l, plan };
      }
    }
    return null;
  };

  /** Modos do layout (um dropdown no topo no lugar de botões do Lua) resolvidos contra os botões; null se algum não existe. */
  H.resolveModes = function (modes, buttons, lang) {
    if (!modes || !Array.isArray(modes.options) || modes.options.length < 2) return null;
    const opts = [];
    for (const o of modes.options) {
      const bi = buttons.findIndex((b) => H.matchButton(b, o.button));
      if (bi < 0) return null;
      opts.push({ label: H.tr(o.label, lang) || '', button: bi });
    }
    return { label: H.tr(modes.label, lang) || '', options: opts, apply: opts[0].button, hidden: opts.slice(1).map((o) => o.button) };
  };

  /** A linha do `mode` aparece no modo `index`? (`mode` ausente = sempre) */
  H.modeShows = function (mode, index) { return !mode || (Array.isArray(mode) ? mode.includes(index) : mode === index); };

  /** Índices dos botões "Voltar" (o rótulo que o loader manda em `back`). */
  H.backButtons = function (buttons, back) {
    if (!back) return [];
    return buttons.map((b, i) => (b.label === back || b.caption === back ? i : -1)).filter((i) => i >= 0);
  };

  /** Botões escondidos do rodapé: modos, abas e o Voltar que só leva ao menu (o Voltar de uma aba continua sendo a aba). */
  H.hiddenButtons = function (buttons, back, tabs, modes, tabsDeclaredButUnknown, activeLocal, extra) {
    const out = new Set();
    (extra || []).forEach((i) => out.add(i));   // 2.11: botões que viraram interruptor (ReverseK)
    const tabBtns = new Set();
    if (tabs) {
      if (tabs.kind === 'switch') { tabs.hidden.forEach((i) => out.add(i)); tabs.tabs.forEach((t) => { if (t.button >= 0) tabBtns.add(t.button); }); }
      else H.localHidden(tabs, activeLocal).forEach((i) => out.add(i));
    }
    if (modes) modes.hidden.forEach((i) => out.add(i));
    if (!tabsDeclaredButUnknown) H.backButtons(buttons, back).forEach((i) => { if (!tabBtns.has(i)) out.add(i); });
    return out;
  };

  /** Progresso do easing do Curves simples: mesmas contas de private_interpolate_ease (índice 0 linear, 1 in, 2 out, 3 in-out). */
  H.easeFn = function (index, cubic) {
    return (t) => {
      if (index === 1) return cubic ? t * t * t : t * t;
      if (index === 2) return cubic ? 1 - Math.pow(1 - t, 3) : t * (2 - t);
      if (index === 3) {
        if (cubic) return t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2;
        return t < 0.5 ? 2 * t * t : -1 + (4 - 2 * t) * t;
      }
      return t;
    };
  };

  /** Quadro do período de `n` quadros que dura `period` ms, no instante `elapsed` (loop). */
  H.loopIndex = function (elapsed, period, n) {
    if (n <= 0 || period <= 0) return 0;
    const ph = ((elapsed % period) + period) % period;
    return Math.min(n - 1, Math.floor((ph / period) * n));
  };

  /** Pixel clicado na imagem (w x h em px de tela) -> coordenadas do script (PlayRes px x py). */
  H.framePoint = function (cx, cy, w, h, px, py) {
    if (w <= 0 || h <= 0) return null;
    return [Math.max(0, Math.min(px, Math.round((cx / w) * px))), Math.max(0, Math.min(py, Math.round((cy / h) * py)))];
  };

  /** Posição (em % da imagem) do ponto (x,y) do script. */
  H.framePercent = function (x, y, px, py) {
    return [Math.max(0, Math.min(100, (x / px) * 100)), Math.max(0, Math.min(100, (y / py) * 100))];
  };

  /* ---------- 2.11: colunas, interruptores que viram botão, aviso de karaokê, lupa ---------- */

  /**
   * Seções em blocos: as que têm `col` (0, 1, ...) e vêm em sequência formam um bloco de colunas lado a lado; as outras ficam
   * na largura toda. [{ sec } | { cols: [[sec...], [sec...]] }]
   */
  H.groupColumns = function (sections) {
    const out = [];
    let cur = null;
    for (const s of sections) {
      if (s.col == null) { cur = null; out.push({ sec: s }); continue; }
      if (!cur) { cur = { cols: [] }; out.push(cur); }
      (cur.cols[s.col] = cur.cols[s.col] || []).push(s);
    }
    for (const b of out) if (b.cols) for (let i = 0; i < b.cols.length; i++) b.cols[i] = b.cols[i] || [];
    return out;
  };

  /** `grid-template-columns` de um bloco de `n` colunas; `spec` = lista de trilhas CSS do layout ("auto", "1fr", "320px"...). */
  H.columnTracks = function (spec, n) {
    const out = [];
    for (let i = 0; i < n; i++) {
      const t = Array.isArray(spec) && spec[i] ? String(spec[i]) : '1fr';
      out.push(/^\d*\.?\d*fr$/.test(t) ? 'minmax(0, ' + t + ')' : t);
    }
    return out;
  };

  /** Interruptores do layout que equivalem a um botão do Lua (ReverseK): só os cujo botão existe; o botão some do rodapé. */
  H.resolveToggles = function (toggles, buttons, lang) {
    if (!Array.isArray(toggles)) return [];
    const out = [];
    for (const t of toggles) {
      const bi = buttons.findIndex((b) => H.matchButton(b, t.button));
      if (bi < 0) continue;
      out.push({ id: t.id, label: H.tr(t.label, lang) || '', hint: H.tr(t.hint, lang) || '', button: bi });
    }
    return out;
  };

  /** O botão que vale ao apertar `clicked`: se é o Aplicar e algum interruptor está ligado, o botão desse interruptor. */
  H.toggleTarget = function (toggles, states, applyIndex, clicked) {
    if (clicked !== applyIndex) return clicked;
    for (let i = 0; i < toggles.length; i++) if (states[i]) return toggles[i].button;
    return clicked;
  };

  H.memoKey = function (layoutId, toggleId) { return 'toggle:' + layoutId + ':' + toggleId; };

  /** Estado inicial de um interruptor: só volta ligado se o "Lembrar último" abriu ligado e o kit guardou "ligado". */
  H.toggleInitial = function (memo, key, rememberOn) { return !!rememberOn && !!memo && memo[key] === '1'; };

  /** Valor a guardar ao aplicar: o estado, só com o "Lembrar último" ligado; senão desliga (a próxima abertura começa limpa). */
  H.toggleStore = function (state, rememberOn) { return rememberOn && state ? '1' : '0'; };

  /** 2.12: faixa vertical do gráfico do Bézier para a curva atual (a altura em px é fixa; muda só a escala). */
  H.curveYRange = function (v) {
    return [Math.min(0, v[1], v[3]) - 0.08, Math.max(1, v[1], v[3]) + 0.08];
  };

  /** 2.12: estado do "Lembrar último" guardado pelo kit (chave `remember:<id>`): sem nada guardado, vale ligado (como o Lua da aba Simples). */
  H.memoRemInitial = function (memo, key) { return !memo || memo[key] === undefined ? true : memo[key] === '1'; };

  /** 2.12: curva guardada como texto "x1,y1,x2,y2" (4 números finitos) ou null. */
  H.memoCurveParse = function (s) {
    if (typeof s !== 'string') return null;
    const p = s.split(',').map((x) => Number(x));
    return p.length === 4 && p.every((x) => isFinite(x)) ? H.clampCurve(p) : null;
  };
  H.memoCurveFormat = function (v) { return v.map((x) => String(Math.round(Number(x) * 1e4) / 1e4)).join(','); };

  /** Avisos do layout (`warn: [{ when, text, tab }]`) que valem para o diálogo: `when` é uma propriedade verdadeira do diálogo. */
  H.warnList = function (layout, dialog, lang) {
    const out = [];
    for (const w of (layout && layout.warn) || []) {
      if (w && dialog && dialog[w.when]) out.push({ text: H.tr(w.text, lang) || '', tab: w.tab || null });
    }
    return out;
  };

  /** `loop` do layout: true, ou { only_new: true } (a prévia mostra só o que a ferramenta criou ou alterou). */
  H.loopOpts = function (layout) {
    const l = layout && layout.loop;
    return { on: !!l, onlyNew: !!(l && typeof l === 'object' && l.only_new) };
  };

  /** Lupa: o quadrado (em px do canvas) do pixel central numa grade de `n` x `n` células de `cell` px. */
  H.zoomCenter = function (n, cell) {
    const half = Math.floor(n / 2);
    return { x: half * cell, y: half * cell, w: cell };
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
  const frameWaiting = new Map();
  let frameSeq = 0;
  const zoomWaiting = new Map();
  let zoomSeq = 0;
  const memo = Object.assign({}, init.memo || {});   // 2.11: o que o kit lembra entre aberturas (arquivo ?user/tensho_ui_memory.json)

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
    memoGet: (k) => memo[k],
    memoSet: (k, v) => { memo[k] = String(v); post({ type: 'memo_set', key: k, value: String(v) }); },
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
      if (f) f(m.value);   // o seletor manda a cor a cada mudança (e a original no Cancelar): vale até o próximo pedido
    } else if (m.type === 'render_result') {
      if (root.__tensho_loop) root.__tensho_loop.onResult(m);
    } else if (m.type === 'frame_result') {
      const f = frameWaiting.get(m.id);
      if (f) { frameWaiting.delete(m.id); f(m); }
    } else if (m.type === 'zoom_result') {
      const f = zoomWaiting.get(m.id);
      if (f) { zoomWaiting.delete(m.id); f(m); }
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
  const ICON_WARN = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M10.3 3.9L1.8 18a2 2 0 0 0 1.7 3h17a2 2 0 0 0 1.7-3L13.7 3.9a2 2 0 0 0-3.4 0z"/><path d="M12 9v4M12 17h.01"/></svg>';
  const ICON_PLAY = '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M7 4.5v15a1 1 0 0 0 1.5.86l12-7.5a1 1 0 0 0 0-1.72l-12-7.5A1 1 0 0 0 7 4.5z"/></svg>';

  const lang = init.lang === 'pt' ? 'pt' : 'en';
  const getters = new Map();   // controle -> () => valor
  const setters = new Map();   // controle -> (valor) => void (só os numéricos: o clique na imagem do Color Tracker preenche X e Y)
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
    setters.set(c, (v) => { value = H.clamp(isInt ? Math.round(v) : v, c.min, c.max); show(); box.dispatchEvent(new Event('change', { bubbles: true })); });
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
    // duas partes: a amostra abre o seletor de cores; o código é um campo de texto
    const box = el('div', 'swatch');
    const chip = el('button', 'chip', { type: 'button', 'aria-label': lang === 'pt' ? 'Abrir o seletor de cores' : 'Open the colour picker' });
    const fill = el('i');
    chip.append(fill);
    const hex = el('input', 'hex', { type: 'text', spellcheck: 'false', autocomplete: 'off', maxlength: has ? '9' : '7' });
    box.append(chip, hex);
    const paint = () => {
      fill.style.background = H.cssForColor(cur.hex, has ? cur.alpha : 0);
      hex.value = H.colorOut(cur.hex, cur.alpha, has);
      hex.classList.remove('bad');
    };
    paint();
    const changed = () => box.dispatchEvent(new Event('change', { bubbles: true }));   // a prévia do gradiente escuta
    const typed = () => H.parseHex(hex.value, has, cur.alpha);
    /** Fecha a edição: aceita a cor digitada ou volta à última válida. */
    const commit = () => { const p = typed(); if (p) cur = p; paint(); };
    hex.addEventListener('focus', () => hex.select());
    hex.addEventListener('input', (e) => {
      e.stopPropagation();
      const p = typed();
      hex.classList.toggle('bad', !p);
      // só com o código completo (6 ou 8 dígitos) a amostra acompanha a digitação; o "#RGB" espera sair do campo
      if (!p || hex.value.trim().replace(/^#/, '').length < 6) return;
      cur = p;
      fill.style.background = H.cssForColor(cur.hex, has ? cur.alpha : 0);
      changed();
    });
    hex.addEventListener('change', (e) => { e.stopPropagation(); commit(); changed(); });
    hex.addEventListener('blur', commit);
    chip.addEventListener('click', () => {
      commit();
      const id = ++colorSeq;
      colorWaiting.clear();
      colorWaiting.set(id, (v) => {
        if (v == null) return;
        cur = H.colorIn(v, has);
        paint();
        changed();
      });
      post({ type: 'pick_color', id, value: H.colorOut(cur.hex, cur.alpha, has), alpha: has });
    });
    getters.set(c, () => { const p = typed(); if (p) cur = p; return H.colorOut(cur.hex, cur.alpha, has); });
    focusables.push(hex, chip);
    return box;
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
  let persistHook = null;   // 2.11: guarda o estado dos interruptores que o kit lembra (liga em render)
  function submit(index, keep) {
    if (sent) return;
    if (persistHook) persistHook(index, !!keep);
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
    const UX = 232, PX = 14, PY = 8, AH = 248;   // ~260 px de largura (quadrado 0..1 com 232 px); área útil de 248 px de altura
    const X0 = -0.04, X1 = 1.04;
    // 2.12: a altura é fixa; a escala vertical (UY, ymax) acompanha a curva (H.curveYRange), então a janela não muda de tamanho
    let UY = AH / 1.16, Y1 = 1.08;
    const W = Math.round((X1 - X0) * UX + 2 * PX), Hh = AH + 2 * PY;
    const gx = (x) => PX + (x - X0) * UX, gy = (y) => PY + (Y1 - y) * UY;

    const box = el('div', 'curve');
    const plot = el('div', 'curve-plot');
    const svg = sv('svg', { viewBox: '0 0 ' + W + ' ' + Hh, width: W, height: Hh, class: 'curve-svg', role: 'img' });
    // grade: quadrado 0..1 com divisões de 0,25; fora dele, a área de overshoot
    const boxRect = sv('rect', { x: gx(0), width: UX, class: 'curve-box' });
    svg.append(boxRect);
    const vlines = [], hlines = [];
    for (let i = 0; i <= 4; i++) {
      const a = sv('line', { x1: gx(i / 4), x2: gx(i / 4), class: 'curve-grid' }), b = sv('line', { x1: gx(0), x2: gx(1), class: 'curve-grid' });
      vlines.push(a); hlines.push(b);
      svg.append(a, b);
    }
    const diag = sv('line', { x1: gx(0), x2: gx(1), class: 'curve-diag' });
    svg.append(diag);
    const hl1 = sv('line', { class: 'curve-arm' }), hl2 = sv('line', { class: 'curve-arm' });
    const end0 = sv('circle', { cx: gx(0), r: 4, class: 'curve-end' }), end1 = sv('circle', { cx: gx(1), r: 4, class: 'curve-end' });
    const path = sv('path', { class: 'curve-path' });
    const ballDot = sv('circle', { r: 5, class: 'curve-ball' });
    svg.append(hl1, hl2, path, end0, end1, ballDot);
    const mkHandle = (k) => {
      const h = sv('circle', { r: 7, class: 'curve-handle h' + k, tabindex: '0', role: 'slider', 'aria-label': 'P' + k });
      svg.append(h);
      return h;
    };
    const h1 = mkHandle(1), h2 = mkHandle(2);
    const rail = el('div', 'curve-rail');
    const railBall = el('i');
    rail.append(railBall);
    // escala vertical: reposiciona o que depende de gy (caixa 0..1, grade, diagonal, pontas, trilho)
    let frozen = false;
    const rescale = () => {
      const [lo, hi] = H.curveYRange(v);
      UY = AH / (hi - lo); Y1 = hi;
      boxRect.setAttribute('y', gy(1)); boxRect.setAttribute('height', UY);
      for (let i = 0; i <= 4; i++) {
        vlines[i].setAttribute('y1', gy(0)); vlines[i].setAttribute('y2', gy(1));
        hlines[i].setAttribute('y1', gy(i / 4)); hlines[i].setAttribute('y2', gy(i / 4));
      }
      diag.setAttribute('y1', gy(0)); diag.setAttribute('y2', gy(1));
      end0.setAttribute('cy', gy(0)); end1.setAttribute('cy', gy(1));
      rail.style.setProperty('--r0', (gy(0) - 5) + 'px');
    };
    rescale();
    plot.append(svg, rail);

    const side = el('div', 'curve-side');
    const chips = el('div', 'curve-presets');
    const field = el('input', 'curve-text', { type: 'text', spellcheck: 'false', autocomplete: 'off', 'aria-label': item.label || 'cubic-bezier' });
    const toolbar = el('div', 'curve-bar');
    const pauseBtn = el('button', 'curve-pause', { type: 'button' });
    toolbar.append(field, pauseBtn);
    side.append(toolbar, chips);   // 2.11: gráfico à esquerda; à direita, os valores e depois as predefinições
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
      if (!frozen) rescale();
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
      railBall.style.transform = 'translateY(' + (-y * UY) + 'px)';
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
      return [X0 + (px - PX) / UX, Y1 - (py - PY) / UY];   // a escala fica congelada durante o arraste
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
        if (frozen) { frozen = false; draw(); }   // ao soltar, recalcula a escala
        window.removeEventListener('pointermove', move);
        window.removeEventListener('pointerup', up);
        window.removeEventListener('pointercancel', up);
      };
      h.addEventListener('pointerdown', (ev) => {
        ev.preventDefault();
        stopAnim();
        try { h.setPointerCapture(ev.pointerId); } catch (e) { /* sem captura: os ouvintes da janela cobrem */ }
        h.classList.add('drag');
        frozen = true;   // sem reescalar a cada movimento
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


  /* ---------- easing do Curves simples (gráfico só de leitura) ---------- */
  function buildEase(item) {
    const [cMode, cCubic] = item.controls;
    const UX = 232, UY = 150, PX = 14, PY = 14, X0 = -0.04, X1 = 1.04, Y0 = -0.1, Y1 = 1.1;
    const W = Math.round((X1 - X0) * UX + 2 * PX), Hh = Math.round((Y1 - Y0) * UY + 2 * PY);
    const gx = (x) => PX + (x - X0) * UX, gy = (y) => PY + (Y1 - y) * UY;
    const box = el('div', 'curve ease');
    const plot = el('div', 'curve-plot');
    const svg = sv('svg', { viewBox: '0 0 ' + W + ' ' + Hh, width: W, height: Hh, class: 'curve-svg', role: 'img', 'aria-label': item.label || 'easing' });
    svg.append(sv('rect', { x: gx(0), y: gy(1), width: UX, height: UY, class: 'curve-box' }));
    for (let i = 0; i <= 4; i++) {
      svg.append(sv('line', { x1: gx(i / 4), y1: gy(0), x2: gx(i / 4), y2: gy(1), class: 'curve-grid' }));
      svg.append(sv('line', { x1: gx(0), y1: gy(i / 4), x2: gx(1), y2: gy(i / 4), class: 'curve-grid' }));
    }
    svg.append(sv('line', { x1: gx(0), y1: gy(0), x2: gx(1), y2: gy(1), class: 'curve-diag' }));
    const path = sv('path', { class: 'curve-path' });
    const ball = sv('circle', { r: 5, class: 'curve-ball' });
    svg.append(path, ball);
    plot.append(svg);
    const bar = el('div', 'curve-bar');
    const pauseBtn = el('button', 'curve-pause', { type: 'button' });
    bar.append(pauseBtn);
    box.append(plot, bar);
    const fn = () => {
      const g = getters.get(cMode), gc = getters.get(cCubic);
      const idx = Math.max(0, (cMode.items || []).indexOf(g ? g() : cMode.value));
      return H.easeFn(idx, !!(gc && gc()));
    };
    const draw = () => {
      const f = fn();
      let d = '';
      for (let i = 0; i <= 48; i++) { const x = i / 48; d += (i ? ' L' : 'M') + gx(x).toFixed(1) + ' ' + gy(f(x)).toFixed(1); }
      path.setAttribute('d', d);
    };
    let paused = reduceMotion(), raf = 0, t0 = 0;
    const PERIOD = 1700, HOLD = 450;
    const place = (x) => { ball.setAttribute('cx', gx(x)); ball.setAttribute('cy', gy(fn()(x))); };
    const tick = (ts) => {
      raf = 0;
      if (paused || !box.isConnected) return;
      if (!t0) t0 = ts;
      place(Math.min(1, ((ts - t0) % (PERIOD + HOLD)) / PERIOD));
      raf = requestAnimationFrame(tick);
    };
    const setPaused = (p) => {
      paused = p;
      pauseBtn.innerHTML = p ? ICON_PLAY : ICON_PAUSE;
      pauseBtn.setAttribute('aria-pressed', String(p));
      pauseBtn.title = p ? (lang === 'pt' ? 'Reproduzir a bolinha' : 'Play the ball') : (lang === 'pt' ? 'Pausar a bolinha' : 'Pause the ball');
      if (!p) { t0 = 0; if (!raf) raf = requestAnimationFrame(tick); } else place(1);
    };
    pauseBtn.addEventListener('click', () => setPaused(!paused));
    // o desenho acompanha o dropdown e o interruptor (que o kit cria depois: ouve o formulário)
    box.refresh = () => { draw(); if (paused) place(1); };
    box.dataset.ease = item.controls.map((c) => c.name).join(',');
    queueMicrotask(() => { box.refresh(); setPaused(paused); });
    return box;
  }

  /* ---------- quadro do vídeo com mira (Color Tracker) ---------- */
  /** Imagem do quadro atual do vídeo ao lado dos campos X e Y. Clicar nela preenche os campos com o pixel, em coordenadas do
   *  script (PlayRes), e mostra a mira. Sem vídeo a imagem some e os campos continuam. */
  function buildFrame(item) {
    const wrap = el('div', 'framebox');
    wrap.hidden = true;
    const stage = el('div', 'frame-stage');
    const img = el('img', 'frame-img', { alt: '', draggable: 'false' });
    const cross = el('div', 'frame-cross');
    stage.append(img, cross);
    wrap.append(stage);
    let px = 1920, py = 1080;
    const place = () => {
      const gx = getters.get(item.cx), gy = getters.get(item.cy);
      if (!gx || !gy) return;
      const [a, b] = H.framePercent(Number(gx()), Number(gy()), px, py);
      cross.style.left = a + '%'; cross.style.top = b + '%';
    };
    stage.addEventListener('click', (e) => {
      const r = img.getBoundingClientRect();
      const pt = H.framePoint(e.clientX - r.left, e.clientY - r.top, r.width, r.height, px, py);
      if (!pt) return;
      const sx = setters.get(item.cx), sy = setters.get(item.cy);
      if (sx) sx(pt[0]);
      if (sy) sy(pt[1]);
      place();
    });
    wrap.refresh = place;
    const id = ++frameSeq;
    frameWaiting.set(id, (m) => {
      if (!m.ok || !m.img) return;   // sem vídeo: a imagem some
      px = m.px || px; py = m.py || py;
      img.src = m.img;
      stage.style.aspectRatio = m.w + ' / ' + m.h;
      wrap.hidden = false;
      place();
      remeasure();
      if (wrap.afterFrame) wrap.afterFrame();
    });
    post({ type: 'frame', id });
    wrap.dataset.frame = '1';
    return wrap;
  }

  /* ---------- lupa do pixel (2.11) ---------- */
  /** A região de 11 x 11 px do quadro original (resolução cheia) em volta do pixel escolhido, ampliada 8x com pixels nítidos
   *  e o pixel central marcado, mais o hex da cor com uma amostra. Atualiza ao clicar na cena e ao mudar X/Y. */
  function buildLupa(item) {
    const N = 11, CELL = 8;
    const node = el('div', 'lupa');
    node.hidden = true;
    const canvas = el('canvas', 'lupa-canvas', { width: String(N * CELL), height: String(N * CELL), 'aria-label': lang === 'pt' ? 'Lupa do pixel' : 'Pixel magnifier' });
    const info = el('div', 'lupa-info');
    const chip = el('i', 'lupa-chip');
    const hex = el('span', 'lupa-hex');
    const pos = el('span', 'lupa-pos');
    const line = el('div', 'lupa-line');
    line.append(chip, hex);
    info.append(line, pos);
    node.append(canvas, info);
    const ctx = canvas.getContext('2d');
    let last = '', timer = 0;
    const c = H.zoomCenter(N, CELL);
    const paint = (m) => {
      ctx.clearRect(0, 0, canvas.width, canvas.height);
      (m.px || []).forEach((h, i) => {
        const x = (i % m.n) * CELL, y = Math.floor(i / m.n) * CELL;
        if (!h) { ctx.fillStyle = ((i % m.n + Math.floor(i / m.n)) % 2) ? '#2b2b30' : '#1c1c1f'; }   // fora do quadro: xadrez escuro
        else ctx.fillStyle = h;
        ctx.fillRect(x, y, CELL, CELL);
      });
      // pixel central: contorno preto por fora e branco por dentro (aparece sobre qualquer cor)
      ctx.lineWidth = 1;
      ctx.strokeStyle = '#000'; ctx.strokeRect(c.x - 0.5, c.y - 0.5, c.w + 1, c.w + 1);
      ctx.strokeStyle = '#fff'; ctx.strokeRect(c.x + 0.5, c.y + 0.5, c.w - 1, c.w - 1);
      hex.textContent = m.hex || '';
      chip.style.background = m.hex || 'transparent';
      pos.textContent = m.vx + ', ' + m.vy;
      pos.title = (lang === 'pt' ? 'Pixel do vídeo (' : 'Video pixel (') + m.vw + '\u00d7' + m.vh + ')';
      node.dataset.hex = m.hex || '';
      node.dataset.cells = (m.px || []).join(',');   // para os testes de fumaça
      node.dataset.vx = String(m.vx); node.dataset.vy = String(m.vy);
      node.hidden = false;
    };
    node.refresh = (force) => {
      const gx = getters.get(item.cx), gy = getters.get(item.cy);
      if (!gx || !gy || node.dataset.noVideo) return;
      const x = Number(gx()), y = Number(gy());
      const key = x + ',' + y;
      if (!force && key === last) return;
      last = key;
      if (timer) clearTimeout(timer);
      timer = setTimeout(() => {
        timer = 0;
        const id = ++zoomSeq;
        zoomWaiting.set(id, (m) => {
          if (id !== zoomSeq) return;   // pedido já trocado por outro
          if (!m.ok) { node.dataset.noVideo = '1'; node.hidden = true; return; }
          paint(m);
          remeasure();
        });
        post({ type: 'zoom', id, x, y, r: (N - 1) / 2 });
      }, force ? 0 : 90);
    };
    return node;
  }

  /* ---------- prévia em loop (2.9) ---------- */
  /** A linha selecionada com o efeito aplicado, em loop: o C++ roda a ferramenta numa caixa de areia e desenha os quadros
   *  (render_result). Os quadros antigos ficam na tela até os novos chegarem; ~300 ms depois da última mudança pede de novo. */
  function createLoop() {
    const node = el('div', 'lprev');
    const stage = el('div', 'lprev-stage');
    const canvas = el('canvas', 'lprev-canvas');
    const busy = el('i', 'lprev-busy');
    const msg = el('div', 'lprev-msg');
    const pauseBtn = el('button', 'lprev-pause', { type: 'button' });
    stage.append(canvas, busy, msg, pauseBtn);
    node.append(stage);
    const ctx = canvas.getContext('2d');
    const L = { node, bound: null };
    let imgs = [], period = 1000, t0 = 0, paused = reduceMotion(), raf = 0, seq = 0, timer = 0, shown = -1;
    node.dataset.state = 'idle';

    const draw = (i) => {
      if (!imgs.length) return;
      i = Math.max(0, Math.min(imgs.length - 1, i));
      if (i === shown) return;
      shown = i;
      ctx.clearRect(0, 0, canvas.width, canvas.height);   // PNG com alfa: não acumula sobre o quadro anterior
      ctx.drawImage(imgs[i], 0, 0, canvas.width, canvas.height);
    };
    const tick = (ts) => {
      raf = 0;
      if (paused || !node.isConnected) return;
      if (!t0) t0 = ts;
      draw(H.loopIndex(ts - t0, period, imgs.length));
      raf = requestAnimationFrame(tick);
    };
    const setPaused = (p) => {
      paused = p;
      pauseBtn.innerHTML = p ? ICON_PLAY : ICON_PAUSE;
      pauseBtn.setAttribute('aria-pressed', String(p));
      pauseBtn.title = p ? (lang === 'pt' ? 'Reproduzir a prévia' : 'Play the preview') : (lang === 'pt' ? 'Pausar a prévia' : 'Pause the preview');
      if (!p) { t0 = 0; if (!raf && imgs.length) raf = requestAnimationFrame(tick); }
      else if (imgs.length) draw(Math.floor(imgs.length / 2));   // parada: mostra o quadro do meio
    };
    pauseBtn.addEventListener('click', () => setPaused(!paused));
    setPaused(paused);

    const text = (pt, en) => (lang === 'pt' ? pt : en);
    L.send = () => {
      timer = 0;
      if (!L.bound || sent) return;
      seq += 1;
      busy.classList.add('on');
      node.dataset.state = 'busy';
      post({ type: 'render', id: seq, button: L.bound.button(), values: L.bound.collect(), only_new: !!L.bound.onlyNew });
    };
    /** Agenda um pedido novo depois de `delay` ms sem mudanças. */
    L.schedule = (delay) => {
      if (timer) clearTimeout(timer);
      timer = setTimeout(L.send, delay == null ? 300 : delay);
    };
    L.onResult = (m) => {
      if (m.id !== seq) return;   // resposta de um pedido que já foi trocado por outro
      busy.classList.remove('on');
      if (!m.ok) {
        node.dataset.state = 'error';
        node.dataset.error = String(m.error || '');
        msg.textContent = text('Prévia indisponível', 'Preview unavailable');
        msg.hidden = false;
        return;
      }
      if (m.empty) {   // nenhum pixel visível em nenhum quadro
        imgs = []; shown = -1;
        ctx.clearRect(0, 0, canvas.width, canvas.height);
        stage.dataset.empty = '1';
        msg.textContent = text('Sem texto visível nesta linha', 'No visible text on this line');
        msg.hidden = false;
        node.dataset.state = 'empty';
        node.dataset.frames = '0';
        return;
      }
      const list = (m.frames || []).map((u) => { const im = new Image(); im.src = u; return im; });
      Promise.all(list.map((im) => (im.decode ? im.decode().catch(() => {}) : Promise.resolve()))).then(() => {
        if (m.id !== seq || !list.length) return;
        imgs = list;
        period = Math.max(300, m.ms || 1000);
        if (canvas.width !== m.w || canvas.height !== m.h) { canvas.width = m.w; canvas.height = m.h; }
        delete stage.dataset.empty;
        shown = -1;
        msg.hidden = true;
        node.dataset.state = 'ok';
        node.dataset.frames = String(list.length);
        node.dataset.took = String(m.took || 0);
        if (paused) draw(Math.floor(list.length / 2));
        else { draw(H.loopIndex(performance.now() - t0, period, list.length)); if (!raf) { t0 = performance.now(); raf = requestAnimationFrame(tick); } }
        remeasure();
      });
    };
    L.close = () => { if (timer) clearTimeout(timer); timer = 0; if (raf) cancelAnimationFrame(raf); raf = 0; };
    msg.hidden = true;
    canvas.width = 560; canvas.height = 315;
    return L;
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
        if (!g) continue;
        let v = String(g());
        if (pv.styleKey) {   // dropdown de estilos: a cor do estilo escolhido (o C++ manda dialog.styles)
          const st = dialog.styles && dialog.styles[v];
          if (!st) continue;
          v = st[pv.styleKey];
        }
        cols.push(String(v).slice(0, 7));
      }
      if (pv.styleKey && !dialog.styles) wrap.hidden = true;
      if (wrap.captionEl) wrap.captionEl.hidden = wrap.hidden;   // a legenda some junto com a faixa (a grade da prévia é de 2 colunas)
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
    const all = dialog.controls.filter((c) => !(H.isDecorTitle(c, dialog.controls) && dialog.title));   // o título já está na barra
    const rc = H.findRemember(all);   // "Lembrar último" vai para o rodapé, à esquerda
    const controls = rc ? all.filter((c) => c !== rc) : all;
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
    let remember = null;
    if (rc) {
      remember = createNode(rc, ncols, all, { layout: true });
      remember.classList.add('remember');
    }
    return { form, remember, setTab: null, getMode: null };
  }

  /* ---------- layout por ferramenta ---------- */
  function renderLayout(plan, tabs, modes) {
    const form = el('div', 'form layout');
    const conditional = [];
    const modeRows = [];
    let modeIndex = 0;
    const ctrlNode = (c, extra) => createNode(c, 2, dialog.controls, Object.assign({ layout: true }, extra || {}));
    const unitNode = (text) => { const u = el('span', 'unit'); u.textContent = text; return u; };
    const pairNode = (it) => {
      const pair = el('div', 'pair' + (it.controls.every((c) => c.cls === 'checkbox') ? ' sws' : ''));
      it.controls.forEach((c, k) => {
        if (k) { const a = el('span', 'arrow'); if (it.arrow) a.innerHTML = ARROW_RIGHT; pair.append(a); }
        const n = ctrlNode(c, it.labels && it.labels[k] ? { label: it.labels[k] } : {});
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
      const r = row0(it);
      if (it.mode) modeRows.push({ r, mode: it.mode });
      return r;
    };
    const row0 = (it) => {
      if (it.kind === 'preview') { const r = el('div', 'row prevrow'); r.append(makePreview(it.pv)); return r; }
      if (it.kind === 'curve') { const r = el('div', 'row curverow'); r.append(buildCurve(it)); return r; }
      if (it.kind === 'ease') { const r = el('div', 'row curverow'); const e = buildEase(it); previews.push(e); r.append(e); return r; }
      if (it.kind === 'frame') {
        const r = el('div', 'row framerow');
        const fb = buildFrame(it);
        const fields = el('div', 'framefields');
        for (const f of it.fields) fields.append(row(f));
        const lupa = buildLupa(it);
        fb.afterFrame = () => lupa.refresh(true);
        fields.append(lupa);
        previews.push(fb, lupa);
        r.append(fb, fields);
        return r;
      }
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
      const r = el('div', 'row' + (wide(it) ? ' wide' : '') + (it.kind === 'pair' && it.controls.every((c) => c.cls === 'checkbox') ? ' stack' : ''));
      const lab = el('div', 'rlabel'); lab.textContent = it.label;
      if (it.hint) r.title = it.hint;
      r.append(lab, control(it));
      return r;
    };
    // faixas de prévia (gradiente): acima das seções
    const previews = [];
    if (modes) {
      // dropdown de modos no topo (no lugar dos botões Karaoke/ReverseK do Lua): o botão Aplicar aperta o do modo escolhido
      const bar = el('div', 'modebar');
      const lab = el('span', 'modelabel'); lab.textContent = modes.label;
      const sel = el('select', null, { 'aria-label': modes.label });
      modes.options.forEach((o, i) => { const op = el('option'); op.value = String(i); op.textContent = o.label; sel.append(op); });
      sel.addEventListener('change', () => { modeIndex = Number(sel.value) || 0; applyModes(); });
      bar.append(lab, sel);
      form.append(bar);
      focusables.push(sel);
    }
    const applyModes = () => { for (const m of modeRows) m.r.hidden = !H.modeShows(m.mode, modeIndex); remeasure(); };
    const makePreview = (pv) => { const w = buildPreview(pv); previews.push(w); return w; };
    if (plan.topPreviews.length) {
      const pbox = el('div', 'gprevs');
      for (const pv of plan.topPreviews) {
        const gp = makePreview(pv);
        if (pv.caption) { const t = el('div', 'gprev-cap'); t.textContent = pv.caption; pbox.append(t); gp.captionEl = t; }
        else gp.classList.add('gprev-bare');
        pbox.append(gp);
      }
      form.append(pbox);
    }
    const sections = plan.sections.slice();
    if (plan.extras.length || plan.notes.length) sections.push({ title: plan.sections.length ? (lang === 'pt' ? 'Outros' : 'Other') : '', when: null, tab: null, items: plan.extras, notes: plan.notes });
    let activeTab = tabs && tabs.kind === 'local' ? tabs.active : -1;
    const tabIds = tabs && tabs.kind === 'local' ? tabs.tabs.map((t) => t.id) : [];
    const boxOf = new Map();
    for (const sec of sections) {
      const box = el('section', 'sec');
      if (sec.title) { const t = el('h2', 'sec-title'); t.textContent = sec.title; box.append(t); }
      for (const it of sec.items) box.append(row(it));
      for (const n of sec.notes || []) { const d = el('div', 'note'); d.textContent = n; box.append(d); }
      conditional.push({ box, when: sec.when, tab: sec.tab });
      boxOf.set(sec, box);
    }
    // 2.11: seções com `col` ficam em colunas lado a lado (a janela fica mais larga e mais baixa)
    for (const blk of H.groupColumns(sections)) {
      if (blk.sec) { form.append(boxOf.get(blk.sec)); continue; }
      const wrap = el('div', 'cols');
      wrap.style.gridTemplateColumns = H.columnTracks(plan.columns, blk.cols.length).join(' ');
      for (const list of blk.cols) {
        const col = el('div', 'col');
        for (const s of list) col.append(boxOf.get(s));
        wrap.append(col);
      }
      form.append(wrap);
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
    for (const m of modeRows) m.r.hidden = !H.modeShows(m.mode, modeIndex);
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
      getMode: modes ? () => modeIndex : null,
    };
  }

  let remeasure = () => {};
  let tabsEl = null;                 // a faixa de abas sobrevive à troca de diálogo (o indicador desliza em vez de recomeçar)
  let loopObj = null;                // a prévia em loop também sobrevive (quadros antigos até os novos chegarem)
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
        const all = Array.from(document.querySelectorAll('input:not([type=hidden]), select, textarea, button.btn, button.chip, button.curve-chip, button.curve-pause, button.lprev-pause, button.seg-opt[tabindex="0"], .curve-handle'))
          .filter((n) => (n.offsetParent !== null || n instanceof SVGElement || n === document.activeElement) && !n.closest('[hidden]'));
        if (!all.length) return;
        const first = all[0], last = all[all.length - 1];
        if (!e.shiftKey && t === last) { e.preventDefault(); first.focus(); }
        else if (e.shiftKey && t === first) { e.preventDefault(); last.focus(); }
      }
    }, true);
  }

  function render() {
    getters.clear(); setters.clear(); nodes.clear(); focusables.length = 0;
    sent = false;
    document.documentElement.classList.remove('busy');
    document.documentElement.classList.remove('has-layout');
    document.title = dialog.title || '';
    const controls = dialog.controls;
    const picked = H.pickPlan(root.__tensho_layouts, dialog.layout, dialog.title || (controls.find((c) => H.isTitle(c, H.columns(controls), controls)) || {}).label, controls, lang);
    const layout = picked ? picked.layout : null;
    const plan = picked ? picked.plan : null;
    const tabs = plan ? H.resolveTabs(layout, dialog.buttons, picked.id || dialog.layout || '', lang) : null;
    const modes = plan && plan.modes ? H.resolveModes(plan.modes, dialog.buttons, lang) : null;
    // 2.12: "Lembrar último" compartilhado entre as abas (Curves): o kit guarda o estado em `remember:<id>` e, quando o layout
    // lista `controls`, a curva em `curve:<id>`. Sem o checkbox do Lua (aba Bézier), o kit desenha o interruptor no rodapé.
    const mr = layout && layout.memo_remember;
    const mrKey = mr ? 'remember:' + mr.key : null;
    const mrCtl = mr ? H.findRemember(dialog.controls) : null;
    let mrOn = true;
    if (mr) {
      mrOn = H.memoRemInitial(memo, mrKey);
      if (mrCtl) { if (memo[mrKey] !== undefined) mrCtl.value = mrOn; else mrOn = mrCtl.value === true; }
      if (mr.controls) {
        const vals = mrOn ? H.memoCurveParse(memo['curve:' + mr.key]) : (mr.defaults || null);
        if (vals) mr.controls.forEach((n, i) => { const c = dialog.controls.find((x) => x.name === n); if (c) c.value = vals[i]; });
      }
    }
    let { form, remember, setTab, getMode } = plan ? renderLayout(plan, tabs, modes) : renderAuto();
    let mrSynth = null;
    if (mr && !mrCtl && !remember) {
      mrSynth = { cls: 'checkbox', name: null, label: lang === 'pt' ? 'Lembrar Último' : 'Remember Last', value: mrOn };
      remember = createNode(mrSynth, 4, [mrSynth], {});
      remember.classList.add('remember');
      remember.title = lang === 'pt' ? 'Guarda estas opções e reabre a janela com elas na próxima vez.' : 'Saves these options and reopens the window with them next time.';
    }
    if (plan) document.documentElement.classList.add('has-layout');
    const tabsUnknown = !!(layout && layout.tabs && !tabs);   // abas declaradas que não deu para reconhecer: os botões voltam ao rodapé

    const roles = H.buttonRoles(dialog.buttons);
    const btns = [];
    let activeLocal = tabs && tabs.kind === 'local' ? tabs.active : -1;
    const modeButton = () => modes.options[getMode ? getMode() : 0].button;

    // 2.11: botões do Lua que viram interruptor no formulário (ReverseK do Karaoke FX). Aplicar com o interruptor ligado
    // devolve ao Lua o botão do interruptor, como se ele tivesse sido clicado; desligado, devolve Aplicar.
    const toggles = H.resolveToggles(layout && layout.toggles, dialog.buttons, lang);
    const remCtl = H.findRemember(dialog.controls);
    const layoutId = (picked && picked.id) || dialog.layout || '';
    const togState = toggles.map((t) => H.toggleInitial(memo, H.memoKey(layoutId, t.id), !!(remCtl && remCtl.value === true)));
    const applyIdx = () => (tabs && tabs.kind === 'local' && tabs.tabs[activeLocal].apply >= 0 ? tabs.tabs[activeLocal].apply : roles.enter);
    const target = (i) => (toggles.length ? H.toggleTarget(toggles, togState, roles.enter, i) : i);
    persistHook = (mr || toggles.length) ? (index, keep) => {
      if (index === roles.esc) return;
      if (mr) {
        const gm = mrSynth ? getters.get(mrSynth) : (mrCtl && getters.get(mrCtl));
        const on = !!(gm && gm());
        root.tensho.memoSet(mrKey, on ? '1' : '0');
        if (mr.controls && on) { const all = collect(); root.tensho.memoSet('curve:' + mr.key, H.memoCurveFormat(mr.controls.map((n) => all[n]))); }
      }
      if (keep || !toggles.length) return;
      if (index !== roles.enter && !toggles.some((t) => t.button === index)) return;
      const g = remCtl && getters.get(remCtl);
      const remOn = !!(g && g());
      toggles.forEach((t, i) => root.tensho.memoSet(H.memoKey(layoutId, t.id), H.toggleStore(togState[i], remOn)));
    } : null;
    if (toggles.length) {
      const tb = el('div', 'togglebar');
      toggles.forEach((t, i) => {
        const n = el('label', 'sw');
        const input = el('input', null, { type: 'checkbox' });
        input.checked = togState[i];
        input.addEventListener('change', () => { togState[i] = input.checked; });
        const track = el('span', 'track');
        const txt = el('span', 'txt'); txt.textContent = t.label;
        n.append(input, track, txt);
        n.dataset.name = 'kit_toggle_' + t.id;
        if (t.hint) n.title = t.hint;
        tb.append(n);
        focusables.push(input);
      });
      // controles do Lua que o layout pede para ficarem na mesma linha dos interruptores (KaraFX: "Preservar gradiente")
      for (const nm of (layout && layout.toggles_with) || []) {
        const c = dialog.controls.find((x) => x.name === nm);
        const nd = c && nodes.get(c);
        if (nd) { nd.style.gridColumn = ''; nd.style.gridRow = ''; tb.append(nd); }
      }
      form.prepend(tb);   // topo do formulário, logo abaixo da prévia e acima das outras opções
    }
    const hiddenNow = () => H.hiddenButtons(dialog.buttons, dialog.back, tabs, modes, tabsUnknown, activeLocal, toggles.map((t) => t.button));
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
      btn.addEventListener('click', () => submit(target(modes && i === modes.apply ? modeButton() : i)));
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
      enterIndex: () => target(modes ? modeButton() : applyIdx()),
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
          paintBanners();
          if (loopObj) loopObj.schedule(60);   // 2.11: a prévia é refeita já no modo da aba nova (o botão de aplicar é o da aba)
          remeasure();
        }
      };
      if (tabs.kind === 'local') bar.setActive(activeLocal);
    }
    tabsEl = bar;

    // prévia em loop no topo (a ferramenta passou uma função de prévia e o layout pede): o nó sobrevive à troca de modo,
    // então os quadros antigos continuam na tela até os novos chegarem
    const wantLoop = !!(dialog.preview && layout && layout.loop);
    if (wantLoop) {
      if (!loopObj) { loopObj = createLoop(); root.__tensho_loop = loopObj; }
      loopObj.bound = { collect, onlyNew: H.loopOpts(layout).onlyNew, button: () => { const e = cur.enterIndex(); return e >= 0 ? e : roles.primary; } };
      const again = () => loopObj.schedule();
      form.addEventListener('input', again);
      form.addEventListener('change', again);
    }
    else if (loopObj) { loopObj.close(); loopObj = null; root.__tensho_loop = null; }

    // 2.11: avisos do layout no topo da janela (ex.: a Onda do Rainbow não funciona em linhas com \k)
    const banners = H.warnList(layout, dialog, lang).map((w) => {
      const b = el('div', 'banner', { role: 'status' });
      const ic = el('span', 'banner-icon', { 'aria-hidden': 'true' });
      ic.innerHTML = ICON_WARN;
      const t = el('span', 'banner-text'); t.textContent = w.text;
      b.append(ic, t);
      b.dataset.kind = 'warn';
      return { node: b, tab: w.tab };
    });
    function paintBanners() {
      for (const b of banners) b.node.hidden = !!(b.tab && tabs && tabs.kind === 'local' && tabs.tabs[activeLocal].id !== b.tab);
    }
    paintBanners();

    const app = document.getElementById('app');
    app.replaceChildren();
    for (const b of banners) app.append(b.node);
    if (bar) app.append(bar);
    if (wantLoop) app.append(loopObj.node);
    app.append(form);
    if (dialog.buttons.length) app.append(footer);

    if (wantLoop) loopObj.schedule(80);
    const first = focusables.find((n) => n.offsetParent !== null) || focusables[0];
    if (focusTabs && bar) { focusTabs = false; bar.focusActive(); }
    else if (first) { first.focus({ preventScroll: true }); if (first.select && first.tagName === 'INPUT' && first.type === 'text') first.select(); }

    // mede o tamanho natural (sem limite de altura) e avisa o C++, que limita pela tela
    const measure = () => {
      const r = document.documentElement;
      // 2.10: medir sem o limite de altura tira a rolagem do formulário por um instante e o navegador zera o scrollTop
      // (o conteúdo pulava para o topo a cada interruptor): guarda a posição e devolve depois da medida
      const keep = form.scrollTop, keepLeft = form.scrollLeft;
      r.classList.add('measuring');
      const w = Math.ceil(app.offsetWidth), h = Math.ceil(app.offsetHeight);
      r.classList.remove('measuring');
      if (form.scrollTop !== keep) form.scrollTop = keep;
      if (form.scrollLeft !== keepLeft) form.scrollLeft = keepLeft;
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
