// Tensho Edition: áudio esticado da velocidade do player (src/tensho/time_stretch.h) e a escolha da velocidade vizinha.

#include "../../src/tensho/speed_button.h"
#include "../../src/tensho/time_stretch.h"

#include <main.h>

#include <cmath>

namespace {
constexpr int kRate = 44100;

struct Tone final : agi::AudioProvider {
	double freq;
	Tone(double freq, int ch) : freq(freq) {
		channels = ch; num_samples = kRate * 4; decoded_samples = num_samples; sample_rate = kRate; bytes_per_sample = 2;
	}
	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		auto *o = static_cast<int16_t *>(buf);
		for (int64_t i = 0; i < count; ++i)
			for (int c = 0; c < channels; ++c)
				*o++ = static_cast<int16_t>(12000 * std::sin(2 * 3.14159265358979 * freq * (start + i) / kRate));
	}
};

/// Frequência pelo número de subidas que cruzam o zero.
double Frequency(std::vector<int16_t> const& v, int ch) {
	int n = 0; size_t frames = v.size() / ch;
	for (size_t i = 1; i < frames; ++i) if (v[(i - 1) * ch] < 0 && v[i * ch] >= 0) ++n;
	return n * double(kRate) / frames;
}
}

TEST(tensho_stretch, keeps_pitch_and_changes_length) {
	for (int ch : {1, 2}) {
		Tone src(440, ch);
		for (double rate : {0.25, 0.5, 0.75, 1.25, 1.5, 2.0}) {
			tensho::StretchAudioProvider s(&src, rate);
			EXPECT_NEAR(src.GetNumSamples() / rate, s.GetNumSamples(), 1);
			std::vector<int16_t> v(kRate * ch);
			for (int64_t at = 0; at < kRate; at += 1050)
				s.GetAudio(v.data() + at * ch, at + 2000, std::min<int64_t>(1050, kRate - at));
			EXPECT_NEAR(440, Frequency(v, ch), 6) << "rate " << rate;
			// sem estalos nem buracos: o salto entre amostras não passa muito do que um seno de 440 Hz faz
			int jump = 0;
			for (size_t i = 1; i < v.size() / ch; ++i) jump = std::max(jump, std::abs(v[i * ch] - v[(i - 1) * ch]));
			EXPECT_LT(jump, 1500) << "rate " << rate;
		}
	}
}

TEST(tensho_stretch, seek_and_ends_are_safe) {
	Tone src(440, 2);
	tensho::StretchAudioProvider s(&src, 0.5);
	std::vector<int16_t> v(4096 * 2);
	for (int64_t at : {int64_t(-2000), int64_t(0), s.GetNumSamples() - 100, int64_t(90000), int64_t(10), s.GetNumSamples() + 5000})
		s.GetAudio(v.data(), at, 4096);
	EXPECT_EQ(0, v[0]);
}

TEST(tensho_speed, neighbours) {
	EXPECT_EQ(125, tensho::NextSpeed(100, 1));
	EXPECT_EQ(75, tensho::NextSpeed(100, -1));
	EXPECT_EQ(200, tensho::NextSpeed(200, 1));
	EXPECT_EQ(25, tensho::NextSpeed(25, -1));
}
