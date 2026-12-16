-- Tensho Edition: previa em loop das ferramentas (etapa 2.9). Embutido no exe (ui-kit/generate.py) e carregado por
-- tensho::luaui::Register com a tabela `tensho.ui` como argumento. Define:
--
--   tensho.ui.make_preview(subs, sel, run) -> function(values, button) -> sandbox, holder | nil, erro
--
-- `run(sb, sel2, add, ak)` roda a funcao GUI da ferramenta (a mesma do Aegisub) contra uma caixa de areia:
--   sb   = copia temporaria do arquivo (cabecalho, estilos e so a linha selecionada), criada por tensho.ui.sandbox
--   add  = ADD falso: a 1a chamada devolve na hora (button, values) e as seguintes devolvem cancelar
--   ak   = aegisub.cancel falso: encerra so a previa
-- O arquivo real nunca e tocado. As globais da ferramenta ("Lembrar ultimo": <x>_last_res, <x>_remembered, etc.) sao
-- salvas antes e restauradas depois, e as funcoes do `aegisub` que a ferramenta chamaria ao aplicar (dialogos, progresso,
-- log, desfazer) ficam mudas durante a previa.
--
-- Sem dependencia do C++ alem de tensho.ui.sandbox: o lua-mock testa este arquivo com um sandbox simulado.

local ui = ...

local function copy1(t)
	local c = {}
	for k, v in pairs(t) do c[k] = v end
	return c
end

-- Foto rasa de _G; as tabelas do "Lembrar ultimo" e a tensho_cfg ganham uma copia de um nivel (a ferramenta as altera no lugar)
local function snapshot()
	local snap = { g = {}, deep = {} }
	for k, v in pairs(_G) do
		snap.g[k] = v
		if type(v) == "table" and type(k) == "string" and (k:match("_last_res$") or k == "tensho_cfg") then
			snap.deep[k] = copy1(v)
		end
	end
	return snap
end

local function restore(snap)
	local extra = {}
	for k in pairs(_G) do
		if snap.g[k] == nil then extra[#extra + 1] = k end
	end
	for _, k in ipairs(extra) do _G[k] = nil end
	for k, v in pairs(snap.g) do
		if rawget(_G, k) ~= v then _G[k] = v end
	end
	for k, c in pairs(snap.deep) do
		local t = snap.g[k]
		if type(t) == "table" then
			for kk in pairs(copy1(t)) do t[kk] = nil end
			for kk, vv in pairs(c) do t[kk] = vv end
		end
	end
end

local function noop() end

function ui.make_preview(subs, sel, run)
	return function(values, button)
		local snap = snapshot()
		local saved = {}
		local function patch(tbl, key, val)
			if type(tbl) ~= "table" then return end
			saved[#saved + 1] = { tbl, key, tbl[key] }
			tbl[key] = val
		end
		local a = _G.aegisub
		local sb, holder
		local ok, err = pcall(function()
			-- tensho.ui.sandbox religa parse_karaoke_data/set_undo_point ao arquivo de areia: salva os originais primeiro
			patch(a, "parse_karaoke_data", a and a.parse_karaoke_data)
			patch(a, "set_undo_point", a and a.set_undo_point)
			patch(a, "log", noop)
			patch(a, "cancel", function() error("TENSHO_PREVIEW_CANCEL", 0) end)
			if a and a.dialog then
				patch(a.dialog, "display", function() return false end)
				patch(a.dialog, "open", function() return nil end)
				patch(a.dialog, "save", function() return nil end)
			end
			if a and a.progress then
				for _, f in ipairs({ "set", "task", "title" }) do patch(a.progress, f, noop) end
				patch(a.progress, "is_cancelled", function() return false end)
			end
			patch(_G, "abrir_help", noop)
			local sel2
			sb, holder, sel2 = ui.sandbox(subs, sel, 1)
			-- a ferramenta chama set_undo_point? o arquivo de areia nao permite: vira nada
			if a then a.set_undo_point = noop end
			local first = true
			local function fake_add()
				if first then first = false; return button, values end
				return false, values   -- 2a janela (a ferramenta tentou trocar de modo): so a primeira vale
			end
			run(sb, sel2, fake_add, function() error("TENSHO_PREVIEW_CANCEL", 0) end)
		end)
		for i = #saved, 1, -1 do saved[i][1][saved[i][2]] = saved[i][3] end
		restore(snap)
		if not ok and not tostring(err):find("TENSHO_PREVIEW_CANCEL", 1, true) then
			return nil, tostring(err)
		end
		return sb, holder
	end
end
