// Tensho Edition: botão da velocidade de reprodução na barra do vídeo ("1x"), com um menu de 0.25x a 2x.

#pragma once

namespace agi { struct Context; }
class wxWindow;

namespace tensho {

/// Velocidades oferecidas, em porcentagem.
inline constexpr int kSpeeds[] = {25, 50, 75, 100, 125, 150, 175, 200};

/// A velocidade vizinha de `percent` em kSpeeds (dir < 0: mais lenta; dir > 0: mais rápida); nas pontas, fica onde está.
inline int NextSpeed(int percent, int dir) {
	int best = percent;
	if (dir > 0) { for (int s : kSpeeds) if (s > percent) { best = s; break; } }
	else { for (int s : kSpeeds) if (s < percent) best = s; }
	return best;
}

wxWindow *CreateSpeedButton(wxWindow *parent, agi::Context *context);

}
