// Tensho Edition: testes da parte pura da API Lua tensho.ui (src/tensho/lua_ui_core.h, json_tree.h).

#include "../../src/tensho/lua_ui_core.h"
#include "../../src/tensho/preview_box.h"

#include <main.h>

using namespace tensho;
using namespace tensho::luaui;

namespace {
Control Make(const char *cls, const char *name) {
	Control c;
	c.cls = cls;
	c.name = name;
	return c;
}

Model SampleModel() {
	Model m;
	Control title = Make("label", "");
	title.label = "Shake";
	title.w = 4;
	m.controls.push_back(title);

	Control chk = Make("checkbox", "rem");
	chk.label = "Remember";
	chk.flag = true;
	chk.y = 1;
	m.controls.push_back(chk);

	Control i = Make("intedit", "amp");
	i.value = 10;
	i.min = 0;
	i.max = 100;
	i.x = 1;
	i.y = 2;
	ApplyDefaults(i, true, true);
	m.controls.push_back(i);

	Control f = Make("floatedit", "speed");
	f.value = 1.5;
	f.step = 0.5;
	f.x = 2;
	f.y = 2;
	ApplyDefaults(f, false, false);
	m.controls.push_back(f);

	Control d = Make("dropdown", "type");
	d.text = "Both";
	d.items = {"Start", "End", "Both"};
	d.x = 3;
	d.y = 2;
	m.controls.push_back(d);

	Control e = Make("edit", "name");
	e.text = "caf\xC3\xA9 \"x\"";
	e.hint = "dica";
	e.y = 3;
	m.controls.push_back(e);

	Control col = Make("coloralpha", "c1");
	col.text = "&H80FF8040";   // ASS: alfa 0x80, BGR FF 80 40  =>  RGB #4080FF
	col.y = 4;
	m.controls.push_back(col);

	Control col2 = Make("color", "c2");
	col2.text = "#102030";
	col2.y = 5;
	m.controls.push_back(col2);

	m.buttons = {{"Apply", "ok", ""}, {"Back", "", ""}, {"Cancel", "cancel", ""}};
	return m;
}
}

TEST(tensho_ui, json_tree_roundtrip_and_escapes) {
	json::Node n;
	ASSERT_TRUE(json::parse(R"({"a":[1,2.5,"x\n\u00e9"],"b":{"c":true,"d":null},"e":"\ud83d\ude00"})", n));
	EXPECT_EQ(n.Get("a")->items.size(), 3u);
	EXPECT_EQ(n.Get("a")->items[2].str, "x\n\xC3\xA9");
	EXPECT_TRUE(n.Get("b")->Flag("c"));
	EXPECT_EQ(n.Str("e"), "\xF0\x9F\x98\x80");
	json::Node again;
	ASSERT_TRUE(json::parse(json::to_string(n), again));
	EXPECT_EQ(json::to_string(again), json::to_string(n));
	EXPECT_FALSE(json::parse("{\"a\":", n));
	EXPECT_FALSE(json::parse("[1,2] x", n));
}

TEST(tensho_ui, json_numbers_are_integers_when_whole) {
	EXPECT_EQ(json::number(10), "10");
	EXPECT_EQ(json::number(-3), "-3");
	EXPECT_EQ(json::number(1.5), "1.5");
	EXPECT_EQ(json::number(0.1), "0.1");
}

TEST(tensho_ui, dialog_defaults_match_aegisub) {
	Control i = Make("intedit", "x");
	i.value = 7.9;
	ApplyDefaults(i, false, false);
	EXPECT_EQ(i.value, 7.0);
	EXPECT_EQ(i.min, static_cast<double>(INT_MIN));
	EXPECT_EQ(i.max, static_cast<double>(INT_MAX));
	i.min = 5; i.max = 5;                 // min >= max: volta ao padrão
	ApplyDefaults(i, true, true);
	EXPECT_EQ(i.max, static_cast<double>(INT_MAX));

	Control f = Make("floatedit", "y");
	f.step = 0.25;
	ApplyDefaults(f, false, false);       // com step, sem limites: 0..100
	EXPECT_EQ(f.min, 0.0);
	EXPECT_EQ(f.max, 100.0);
	Control g = Make("floatedit", "z");
	ApplyDefaults(g, false, false);       // sem step: sem limites
	EXPECT_EQ(g.min, -DBL_MAX);
	EXPECT_EQ(g.max, DBL_MAX);
}

TEST(tensho_ui, model_to_json_has_every_control_and_button) {
	Model m = SampleModel();
	std::string out = ToJson(m, "Shake");
	json::Node n;
	ASSERT_TRUE(json::parse(out, n));
	EXPECT_EQ(n.Str("title"), "Shake");
	auto const *cs = n.Get("controls");
	ASSERT_NE(cs, nullptr);
	ASSERT_EQ(cs->items.size(), m.controls.size());
	EXPECT_EQ(cs->items[0].Str("cls"), "label");
	EXPECT_EQ(cs->items[0].Num("w"), 4);
	EXPECT_TRUE(cs->items[1].Flag("value"));
	EXPECT_EQ(cs->items[2].Num("value"), 10);
	EXPECT_EQ(cs->items[2].Num("max"), 100);
	EXPECT_EQ(cs->items[3].Num("step"), 0.5);
	EXPECT_EQ(cs->items[3].Get("min")->kind, json::Node::Number);    // com step e sem limites: 0..100
	EXPECT_EQ(cs->items[4].Get("items")->items.size(), 3u);
	EXPECT_EQ(cs->items[5].Str("value"), "caf\xC3\xA9 \"x\"");
	EXPECT_EQ(cs->items[5].Str("hint"), "dica");
	// cores: "#RRGGBB" e alfa cru separado
	EXPECT_EQ(cs->items[6].Str("value"), "#4080FF");
	EXPECT_EQ(cs->items[6].Num("alpha"), 0x80);
	EXPECT_TRUE(cs->items[6].Flag("hasAlpha"));
	EXPECT_EQ(cs->items[7].Str("value"), "#102030");
	auto const *bs = n.Get("buttons");
	ASSERT_EQ(bs->items.size(), 3u);
	EXPECT_EQ(bs->items[0].Str("id"), "ok");
	EXPECT_EQ(bs->items[1].Str("id"), "");
	EXPECT_EQ(bs->items[2].Str("id"), "cancel");
}

TEST(tensho_ui, unbounded_int_and_float_limits_become_null) {
	Control i = Make("intedit", "a");
	ApplyDefaults(i, false, false);
	Control f = Make("floatedit", "b");
	ApplyDefaults(f, false, false);
	Model m;
	m.controls = {i, f};
	json::Node n;
	ASSERT_TRUE(json::parse(ToJson(m, ""), n));
	auto const& c = n.Get("controls")->items;
	EXPECT_EQ(c[0].Get("min")->kind, json::Node::Null);
	EXPECT_EQ(c[0].Get("max")->kind, json::Node::Null);
	EXPECT_EQ(c[1].Get("min")->kind, json::Node::Null);
	EXPECT_EQ(c[1].Get("max")->kind, json::Node::Null);
}

TEST(tensho_ui, result_types_follow_the_auto4_dialog) {
	Model m = SampleModel();
	json::Node msg;
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":0,"values":{
		"rem":false,"amp":42.9,"speed":2.25,"type":"End","name":"novo","c1":"#112233FF","c2":"#A1B2C3"}})", msg));
	Result r = ReadResult(m, msg);
	EXPECT_FALSE(r.cancelled);
	EXPECT_EQ(r.button, 0);
	ASSERT_EQ(r.values.size(), m.controls.size());
	EXPECT_EQ(r.values[0].kind, Out::Nil);                // label = nil
	EXPECT_EQ(r.values[1].kind, Out::Bool);
	EXPECT_FALSE(r.values[1].b);
	EXPECT_EQ(r.values[2].kind, Out::Integer);            // intedit = inteiro (trunca, como o spin)
	EXPECT_EQ(r.values[2].num, 42);
	EXPECT_EQ(r.values[3].kind, Out::Number);
	EXPECT_EQ(r.values[3].num, 2.25);
	EXPECT_EQ(r.values[4].kind, Out::String);
	EXPECT_EQ(r.values[4].str, "End");
	EXPECT_EQ(r.values[5].str, "novo");
	EXPECT_EQ(r.values[6].str, "#112233FF");               // coloralpha = #RRGGBBAA
	EXPECT_EQ(r.values[7].str, "#A1B2C3");                 // color = #RRGGBB
}

TEST(tensho_ui, color_without_alpha_never_returns_alpha_and_bad_values_keep_the_initial_one) {
	Model m = SampleModel();
	json::Node msg;
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":0,"values":{"c2":"#A1B2C3FF","amp":"zzz","c1":"nao"}})", msg));
	Result r = ReadResult(m, msg);
	EXPECT_EQ(r.values[7].str, "#A1B2C3");
	EXPECT_EQ(r.values[2].num, 0);   // texto que não é número num intedit vale 0 (limitado a [0,100])
	EXPECT_EQ(r.values[6].str, "#4080FF80");               // cor inválida: valor inicial
}

TEST(tensho_ui, int_and_float_values_are_clamped_to_min_and_max) {
	Model m = SampleModel();
	json::Node msg;
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":0,"values":{"amp":500,"speed":1e9}})", msg));
	Result r = ReadResult(m, msg);
	EXPECT_EQ(r.values[2].num, 100);
	EXPECT_EQ(r.values[3].num, 100);   // floatedit com step: limite padrão 0..100
}

TEST(tensho_ui, cancel_button_returns_false_and_other_buttons_return_their_label) {
	Model m = SampleModel();
	json::Node msg;
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":2,"values":{}})", msg));
	Result r = ReadResult(m, msg);
	EXPECT_TRUE(r.cancelled);
	EXPECT_EQ(r.button, 2);
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":1,"values":{}})", msg));
	r = ReadResult(m, msg);
	EXPECT_FALSE(r.cancelled);
	EXPECT_EQ(m.buttons[r.button].label, "Back");
	// botão fora da lista = sem botão
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":9,"values":{}})", msg));
	EXPECT_TRUE(ReadResult(m, msg).cancelled);
}

TEST(tensho_ui, closing_the_window_returns_false_with_initial_values) {
	Model m = SampleModel();
	Result r = CancelledResult(m);
	EXPECT_TRUE(r.cancelled);
	EXPECT_EQ(r.button, -1);
	EXPECT_EQ(r.values[2].num, 10);
	EXPECT_EQ(r.values[4].str, "Both");
	json::Node msg;
	ASSERT_TRUE(json::parse(R"({"type":"cancel"})", msg));
	EXPECT_TRUE(ReadResult(m, msg).cancelled);
}

TEST(tensho_ui, default_ok_cancel_buttons_return_empty_label_for_ok) {
	Model m;
	m.controls.push_back(Make("edit", "t"));
	m.buttons = {{"", "ok", "OK"}, {"", "cancel", "Cancel"}};
	json::Node n, msg;
	ASSERT_TRUE(json::parse(ToJson(m, ""), n));
	EXPECT_EQ(n.Get("buttons")->items[0].Str("caption"), "OK");   // texto mostrado
	EXPECT_EQ(n.Get("buttons")->items[0].Str("label"), "");       // texto devolvido ao Lua, como o Aegisub
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":0,"values":{"t":"abc"}})", msg));
	Result r = ReadResult(m, msg);
	EXPECT_FALSE(r.cancelled);
	EXPECT_EQ(m.buttons[r.button].label, "");
}

TEST(tensho_ui, model_to_json_carries_the_layout_id_only_when_given) {
	Model m = SampleModel();
	json::Node a, b;
	ASSERT_TRUE(json::parse(ToJson(m, "Shake", "shake"), a));
	EXPECT_EQ(a.Str("layout"), "shake");
	ASSERT_TRUE(json::parse(ToJson(m, "Shake"), b));
	EXPECT_EQ(b.Get("layout"), nullptr);
	// o id vira texto JSON seguro
	json::Node c;
	ASSERT_TRUE(json::parse(ToJson(m, "", "a\"b"), c));
	EXPECT_EQ(c.Str("layout"), "a\"b");
}

// Etapa 2.8: troca de modo por aba. A janela manda o mesmo submit com `keep`, e o script recebe o botão como em qualquer clique.
TEST(tensho_ui, tab_switch_submit_with_keep_returns_the_button_like_any_click) {
	Model m = SampleModel();
	json::Node msg;
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":1,"keep":true,"values":{}})", msg));
	EXPECT_TRUE(msg.Flag("keep"));
	Result r = ReadResult(m, msg);
	EXPECT_FALSE(r.cancelled);
	EXPECT_EQ(m.buttons[r.button].label, "Back");
	ASSERT_TRUE(json::parse(R"({"type":"submit","button":1,"values":{}})", msg));
	EXPECT_FALSE(msg.Flag("keep"));   // sem o campo, a janela fecha como antes
}

// Etapa 2.9: prévia em loop e membros extras (estilos, rótulo do Voltar) no JSON do diálogo.
TEST(tensho_ui, model_to_json_carries_preview_flag_and_extra_members_only_when_given) {
	Model m = SampleModel();
	json::Node a, b;
	ASSERT_TRUE(json::parse(ToJson(m, "Glitch"), a));
	EXPECT_FALSE(a.Flag("preview"));
	EXPECT_EQ(a.Get("styles"), nullptr);
	ASSERT_TRUE(json::parse(ToJson(m, "Glitch", "glitch", true, "\"styles\":{\"Default\":{\"c1\":\"#ffffff\"}},\"back\":\"Voltar\""), b));
	EXPECT_TRUE(b.Flag("preview"));
	EXPECT_NE(b.Get("styles"), nullptr);
	EXPECT_EQ(b.Str("back"), "Voltar");
	EXPECT_EQ(b.Str("layout"), "glitch");
}

// Etapa 2.10: caixa da prévia só do texto (união dos quadros, margem, escala, sem pixel visível).
TEST(tensho_ui, preview_box_union_margin_scale_and_empty) {
	using namespace tensho::previewbox;
	unsigned char a[10 * 6] = {};
	a[1 * 10 + 2] = 200;   // (2,1)
	a[2 * 10 + 3] = 5;     // abaixo do limiar
	Box b1 = OfAlpha(a, 10, 6, 10, 8);
	EXPECT_EQ(b1.x0, 2); EXPECT_EQ(b1.x1, 2); EXPECT_EQ(b1.y0, 1); EXPECT_EQ(b1.y1, 1);

	unsigned char c[10 * 6] = {};
	c[4 * 10 + 7] = 255;   // (7,4)
	Box b2 = OfAlpha(c, 10, 6, 10, 8);
	Box u = Union(b1, b2);
	EXPECT_EQ(u.x0, 2); EXPECT_EQ(u.y0, 1); EXPECT_EQ(u.x1, 7); EXPECT_EQ(u.y1, 4);
	EXPECT_EQ(u.W(), 6); EXPECT_EQ(u.H(), 4);

	unsigned char z[10 * 6] = {};
	Box e = OfAlpha(z, 10, 6, 10, 8);
	EXPECT_TRUE(e.Empty());
	EXPECT_TRUE(Union(e, e).Empty());
	EXPECT_EQ(Union(e, b2).x0, 7);   // vazia e o elemento neutro
	EXPECT_TRUE(Pad(e, 24, 100, 100).Empty());

	Box p = Pad(u, 24, 100, 50);   // limita ao quadro
	EXPECT_EQ(p.x0, 0); EXPECT_EQ(p.y0, 0); EXPECT_EQ(p.x1, 31); EXPECT_EQ(p.y1, 28);
	Box big = Pad(u, 3, 100, 50);
	EXPECT_EQ(big.x0, 0); EXPECT_EQ(big.x1, 10); EXPECT_EQ(big.y1, 7);

	Box r = Rescale(b2, 4.0, 40, 24);   // pixel (7,4) vira o bloco [28,31]x[16,19]
	EXPECT_EQ(r.x0, 28); EXPECT_EQ(r.x1, 31); EXPECT_EQ(r.y0, 16); EXPECT_EQ(r.y1, 19);

	Fit f = FitInto(1120, 100, 560, 220, 2.0);   // largura manda
	EXPECT_DOUBLE_EQ(f.scale, 0.5); EXPECT_EQ(f.w, 560); EXPECT_EQ(f.h, 50);
	Fit g = FitInto(200, 880, 560, 220, 2.0);   // altura manda
	EXPECT_DOUBLE_EQ(g.scale, 0.25); EXPECT_EQ(g.h, 220); EXPECT_EQ(g.w, 50);
	Fit s = FitInto(40, 20, 560, 220, 2.0);   // texto pequeno: ampliação limitada
	EXPECT_DOUBLE_EQ(s.scale, 2.0); EXPECT_EQ(s.w, 80);
}

// Etapa 2.11: detecção de \k na Onda do Rainbow e prévia "só o que é novo".
TEST(tensho_ui, karaoke_tag_detection) {
	EXPECT_TRUE(HasKaraokeTag("{\\k30}Ta{\\k20}ka"));
	EXPECT_TRUE(HasKaraokeTag("{\\kf45}Ta"));
	EXPECT_TRUE(HasKaraokeTag("{\\ko12}Ta"));
	EXPECT_TRUE(HasKaraokeTag("{\\K50}Ta"));
	EXPECT_TRUE(HasKaraokeTag("{\\an8\\pos(10,10)\\k5}Ta"));          // junto de outras tags
	EXPECT_TRUE(HasKaraokeTag("Oi {\\b1}negrito{\\b0} {\\k10}fim"));   // não no primeiro bloco
	EXPECT_FALSE(HasKaraokeTag("Sem karaoke"));
	EXPECT_FALSE(HasKaraokeTag("{\\an8\\pos(10,10)\\fad(100,100)}Ta"));
	EXPECT_FALSE(HasKaraokeTag("\\k30 fora de chaves"));                 // sem bloco não é tag
	EXPECT_FALSE(HasKaraokeTag("{\\kerning}Ta"));                        // \k sem número
	EXPECT_FALSE(HasKaraokeTag("{\\fn\\k}Ta"));
	EXPECT_FALSE(HasKaraokeTag("{comentario sobre k30}Ta"));
	EXPECT_FALSE(HasKaraokeTag("{\\k"));                                 // bloco aberto, sem número
	EXPECT_FALSE(HasKaraokeTag(""));
}

TEST(tensho_ui, only_new_or_changed_lines) {
	std::vector<std::string> before = {"A", "B"};
	auto r = NewOrChanged(before, {"A", "B", "C", "C2"});
	ASSERT_EQ(r.size(), 4u);
	EXPECT_FALSE(r[0]); EXPECT_FALSE(r[1]); EXPECT_TRUE(r[2]); EXPECT_TRUE(r[3]);
	auto ch = NewOrChanged(before, {"A", "B-alterada"});   // linha alterada conta como nova
	EXPECT_FALSE(ch[0]); EXPECT_TRUE(ch[1]);
	auto dup = NewOrChanged({"A"}, {"A", "A"});             // uma cópia idêntica a mais é nova
	EXPECT_FALSE(dup[0]); EXPECT_TRUE(dup[1]);
	EXPECT_TRUE(NewOrChanged({}, {"X"})[0]);
	EXPECT_TRUE(NewOrChanged(before, {}).empty());
}
