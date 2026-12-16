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

}
