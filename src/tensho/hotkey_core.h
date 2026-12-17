// Tensho Edition: parte pura (sem wxWidgets) das migrações de atalhos da etapa 2.7 (`tensho-3`).
// Testada em tests/tests/tensho_hotkey.cpp.
//
// Causa do bug "Enter na grade fecha as pastas": o hotkey.json padrão do fork (arch1t3cht) traz
// "Subtitle Grid" -> `grid/fold/toggle` = Enter. O contexto "Subtitle Grid" é consultado antes do "Audio" em
// BaseGrid::OnCharHook, e `hotkey::check` devolve true assim que acha o comando; então o Enter nunca chegava
// ao `audio/commit` (Enter no contexto "Audio"), que confirma e vai para a próxima linha. No lugar disso, o Enter
// alternava (fechava) a pasta que contém a linha selecionada.

#pragma once

#include <libaegisub/hotkey.h>

#include <string>
#include <string_view>

namespace tensho::hotkey_migrate {

inline constexpr std::string_view kFoldToggle = "grid/fold/toggle";
inline constexpr std::string_view kGridContext = "Subtitle Grid";
inline constexpr std::string_view kOldCombo = "Enter";
inline constexpr std::string_view kNewCombo = "Ctrl-Enter";

/// `tensho-3`: troca só o par exato (contexto "Subtitle Grid", `grid/fold/toggle`, "Enter") por "Ctrl-Enter".
/// Quem já personalizou (outra tecla) fica como está, e se o Ctrl-Enter já estiver ocupado no contexto o atalho
/// antigo só é removido. Devolve quantos atalhos trocou ou removeu.
inline int MigrateGridEnter(agi::hotkey::Hotkey::HotkeyMap &map) {
	bool new_taken = false;
	for (auto const& [name, combo] : map)
		if (combo.Context() == kGridContext && combo.Str() == kNewCombo) new_taken = true;

	agi::hotkey::Hotkey::HotkeyMap out;
	int changed = 0;
	for (auto const& [name, combo] : map) {
		if (name == kFoldToggle && combo.Context() == kGridContext && combo.Str() == kOldCombo) {
			++changed;
			if (new_taken) continue;
			out.insert(std::make_pair(name, agi::hotkey::Combo(combo.Context(), name, std::string(kNewCombo))));
			new_taken = true;
			continue;
		}
		out.insert(std::make_pair(name, combo));
	}
	if (changed) map = std::move(out);
	return changed;
}


// ---- `tensho-4` (2.14): atalhos das ações de linha do menu de contexto da grade ----
//
// Inserir antes/depois (Ctrl-Q/Ctrl-E), inserir no tempo do vídeo (Ctrl-Shift-Q/Ctrl-Shift-E) e duplicar (Ctrl-D).
// O Ctrl-D era do "dividir antes do quadro atual", que passa para o Alt-D (Ctrl-Shift-D, dividir depois, não muda),
// e o Ctrl-Q era o "app/exit" (Sair continua no menu Arquivo e no Alt-F4 do Windows).
// A migração mexe só no que ainda está no valor padrão e nunca apaga o que o usuário trocou.

struct LineHotkey {
	std::string_view command;
	std::string_view combo;
};

inline constexpr std::string_view kDefaultContext = "Default";

/// Atalhos novos: entram no contexto "Default" se o comando ainda não tem atalho nele e a combinação está livre.
inline constexpr LineHotkey kLineHotkeys[] = {
	{"subtitle/insert/before", "Ctrl-Q"},
	{"subtitle/insert/after", "Ctrl-E"},
	{"subtitle/insert/before/videotime", "Ctrl-Shift-Q"},
	{"subtitle/insert/after/videotime", "Ctrl-Shift-E"},
	{"edit/line/duplicate", "Ctrl-D"},
	{"edit/line/split/before", "Alt-D"},
	{"tensho/ytt/export", "Ctrl-Shift-Y"},   // Exportar YTT (YTSubConverter)
};

inline bool ComboUsed(agi::hotkey::Hotkey::HotkeyMap const& map, std::string_view combo) {
	for (auto const& [name, c] : map)
		if (c.Str() == combo) return true;
	return false;
}

inline bool HasBinding(agi::hotkey::Hotkey::HotkeyMap const& map, std::string_view command, std::string_view ctx) {
	auto range = map.equal_range(std::string(command));
	for (auto it = range.first; it != range.second; ++it)
		if (it->second.Context() == ctx) return true;
	return false;
}

/// `tensho-4`. Devolve quantos atalhos foram trocados, removidos ou acrescentados.
inline int MigrateLineShortcuts(agi::hotkey::Hotkey::HotkeyMap &map) {
	int changed = 0;

	// 1) o par exato (Default, split/before, Ctrl-D) vira Alt-D; Alt-D ocupado: só libera o Ctrl-D
	for (auto it = map.begin(); it != map.end(); ++it) {
		if (it->first == "edit/line/split/before" && it->second.Context() == kDefaultContext && it->second.Str() == "Ctrl-D") {
			bool alt_free = !ComboUsed(map, "Alt-D");
			map.erase(it);
			if (alt_free) map.insert(std::make_pair(std::string("edit/line/split/before"), agi::hotkey::Combo(std::string(kDefaultContext), "edit/line/split/before", "Alt-D")));
			++changed;
			break;
		}
	}

	// 2) Ctrl-Q do app/exit só sai se a ação nova ainda não tem atalho (senão o Ctrl-Q do usuário fica como está)
	if (!HasBinding(map, "subtitle/insert/before", kDefaultContext)) {
		for (auto it = map.begin(); it != map.end(); ++it) {
			if (it->first == "app/exit" && it->second.Context() == kDefaultContext && it->second.Str() == "Ctrl-Q") {
				map.erase(it);
				++changed;
				break;
			}
		}
	}

	// 3) atalhos novos onde o comando não tem nenhum e a combinação está livre em qualquer contexto
	for (auto const& h : kLineHotkeys) {
		if (h.command == "edit/line/split/before") continue;   // tratado no passo 1
		if (HasBinding(map, h.command, kDefaultContext) || ComboUsed(map, h.combo)) continue;
		map.insert(std::make_pair(std::string(h.command), agi::hotkey::Combo(std::string(kDefaultContext), std::string(h.command), std::string(h.combo))));
		++changed;
	}
	return changed;
}

}
