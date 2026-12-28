// Tensho Edition: áudio mais lento ou mais rápido sem mudar o tom (WSOLA), para a velocidade do player.
// Só cabeçalho (testado em tests/tests/tensho_stretch.cpp).

#pragma once

#include <libaegisub/audio/provider.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace tensho {

/// Vê o áudio de `source` esticado: a amostra n daqui corresponde à amostra n * rate do original.
/// Os blocos saem em sequência; um pedido fora de ordem (seek) recomeça a costura naquele ponto.
class StretchAudioProvider final : public agi::AudioProvider {
	agi::AudioProvider const *source;
	double rate;
	int64_t hop;      ///< tamanho do bloco de saída (20 ms); a janela tem dois
	int64_t search;   ///< até onde procurar o melhor encaixe, para cada lado (10 ms)

	mutable std::mutex mutex;
	mutable int64_t block = -2;       ///< último bloco montado
	mutable int64_t block_src = 0;    ///< onde ele começou no original
	mutable std::vector<int16_t> out; ///< amostras do bloco montado

	void Read(std::vector<int16_t> &buf, int64_t start, int64_t count) const {
		buf.resize(static_cast<size_t>(count * channels));
		// longe do fim ou antes do início, o GetAudio não pode receber contagem negativa
		if (start >= source->GetNumSamples() || start + count <= 0) {
			std::fill(buf.begin(), buf.end(), int16_t(0));
			return;
		}
		source->GetAudio(buf.data(), start, count);
	}

	int Mono(std::vector<int16_t> const& b, int64_t i) const {
		int s = 0;
		for (int c = 0; c < channels; ++c) s += b[static_cast<size_t>(i * channels + c)];
		return s / channels;
	}

	/// Deslocamento, em volta de `nominal`, cuja onda mais se parece com a continuação natural do bloco anterior.
	int64_t BestOffset(int64_t nominal, int64_t natural) const {
		std::vector<int16_t> ref, area;
		Read(ref, natural, hop);
		Read(area, nominal - search, hop + 2 * search);
		std::vector<float> r, a(static_cast<size_t>(hop + 2 * search));
		for (int64_t i = 0; i < hop; ++i) r.push_back(static_cast<float>(Mono(ref, i)));
		for (size_t i = 0; i < a.size(); ++i) a[i] = static_cast<float>(Mono(area, static_cast<int64_t>(i)));

		auto score = [&](int64_t off, int64_t step) {
			double dot = 0, energy = 1;
			for (int64_t i = 0; i < hop; i += step) {
				double x = a[static_cast<size_t>(off + i)];
				dot += x * r[static_cast<size_t>(i)];
				energy += x * x;
			}
			return dot / std::sqrt(energy);
		};
		// busca grossa e depois fina em volta da melhor
		int64_t best = search;
		double best_score = score(search, 4);
		for (int64_t off = 0; off <= 2 * search; off += 4)
			if (double s = score(off, 4); s > best_score) { best_score = s; best = off; }
		int64_t lo = std::max<int64_t>(0, best - 4), hi = std::min(2 * search, best + 4);
		best_score = score(best, 1);
		for (int64_t off = lo; off <= hi; ++off)
			if (double s = score(off, 1); s > best_score) { best_score = s; best = off; }
		return best - search;
	}

	void Build(int64_t k) const {
		int64_t prev = block == k - 1 ? block_src : std::llround((k - 1) * hop * rate);
		int64_t nominal = std::llround(k * hop * rate);
		int64_t natural = prev + hop;
		int64_t cur = nominal + BestOffset(nominal, natural);

		std::vector<int16_t> fade_out, fade_in;
		Read(fade_out, natural, hop);
		Read(fade_in, cur, hop);
		out.resize(static_cast<size_t>(hop * channels));
		for (int64_t i = 0; i < hop; ++i) {
			double w = 0.5 - 0.5 * std::cos(3.14159265358979323846 * (i + 0.5) / hop);
			for (int c = 0; c < channels; ++c) {
				size_t n = static_cast<size_t>(i * channels + c);
				out[n] = static_cast<int16_t>(std::lround(fade_out[n] * (1 - w) + fade_in[n] * w));
			}
		}
		block = k;
		block_src = cur;
	}

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		std::lock_guard<std::mutex> lock(mutex);
		auto *dst = static_cast<int16_t *>(buf);
		while (count > 0) {
			int64_t k = start / hop, at = start % hop;
			if (k != block) Build(k);
			int64_t n = std::min(count, hop - at);
			memcpy(dst, out.data() + at * channels, static_cast<size_t>(n * channels) * sizeof(int16_t));
			dst += n * channels;
			start += n;
			count -= n;
		}
	}

public:
	/// `source` precisa ser de 16 bits (o que o Aegisub entrega aos players) e viver mais que este objeto.
	StretchAudioProvider(agi::AudioProvider const *source, double rate)
	: source(source), rate(rate)
	{
		channels = source->GetChannels();
		sample_rate = source->GetSampleRate();
		bytes_per_sample = source->GetBytesPerSample();
		float_samples = source->AreSamplesFloat();
		num_samples = static_cast<int64_t>(source->GetNumSamples() / rate);
		decoded_samples = num_samples;
		hop = std::max(16, sample_rate / 50);
		search = std::max(8, sample_rate / 100);
	}

	static bool Supports(agi::AudioProvider const *p) {
		return p && p->GetBytesPerSample() == 2 && !p->AreSamplesFloat() && p->GetChannels() > 0;
	}
};

}
