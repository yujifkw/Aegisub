// Tensho Edition: serviço de conversão ASS para YTT (ver preview_service.h).

#include "preview_service.h"

#include "json_lite.h"

#include <libaegisub/log.h>

#include <wx/app.h>

#include <chrono>
#include <deque>
#include <map>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace tensho {

namespace {
using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point t) {
	return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

struct ConvReq {
	uint64_t id = 0;
	std::string ass;
	std::function<void(PreviewService::ConvertResult const&)> cb;
	Clock::time_point sent;
	int retries = 0;
};

struct ProxyReq {
	uint64_t id = 0;
	std::string video;
	int height = 0;
	std::function<void(PreviewService::ProxyResult const&)> cb;
	bool sent = false;
};

struct ProbeReq {
	uint64_t id = 0;
	std::string video;
	std::function<void(PreviewService::ProbeResult const&)> cb;
	bool sent = false;
};
}

struct PreviewService::Impl {
	std::function<agi::fs::path()> exe_provider;

	std::mutex m;
	std::condition_variable cv;
	bool quit = false;

	std::optional<ConvReq> pending_convert;   ///< ainda não enviada (só a mais nova)
	std::optional<ConvReq> inflight_convert;  ///< enviada, esperando resposta
	std::deque<ProxyReq> proxies;             ///< enviados ou não
	std::deque<ProbeReq> probes;              ///< enviados ou não
	std::vector<uint64_t> cancels;            ///< proxies a cancelar (ainda não enviados ao serviço)
	uint64_t next_id = 1;
	uint64_t latest_convert_id = 0;

	HANDLE proc = nullptr, in_w = nullptr, out_r = nullptr, job = nullptr;
	bool proc_alive = false;
	int quick_deaths = 0;         ///< mortes seguidas sem nenhuma resposta
	bool got_reply = false;
	std::string last_error;

	std::thread pump, reader;
	std::shared_ptr<std::atomic_bool> alive = std::make_shared<std::atomic_bool>(true);

	/// Entrega `fn` na thread da interface, a menos que o serviço já tenha sido destruído.
	void Post(std::function<void()> fn) {
		auto flag = alive;
		if (!wxTheApp) return;
		wxTheApp->CallAfter([flag, fn = std::move(fn)] { if (flag->load()) fn(); });
	}

	void DeliverConvert(ConvReq req, PreviewService::ConvertResult res) {
		Post([cb = std::move(req.cb), res = std::move(res)] { cb(res); });
	}

	void FailConvert(ConvReq req, std::string msg) {
		PreviewService::ConvertResult r;
		r.error = std::move(msg);
		DeliverConvert(std::move(req), std::move(r));
	}

	void FailProxies(std::string const& msg) {
		for (auto &p : proxies) {
			PreviewService::ProxyResult r;
			r.error = msg;
			r.done = true;
			Post([cb = p.cb, r] { cb(r); });
		}
		proxies.clear();
		for (auto &p : probes) {
			PreviewService::ProbeResult r;
			r.error = msg;
			Post([cb = p.cb, r] { cb(r); });
		}
		probes.clear();
	}

	void CloseHandles() {
		if (in_w) { CloseHandle(in_w); in_w = nullptr; }
		if (out_r) { CloseHandle(out_r); out_r = nullptr; }
		if (proc) {
			if (WaitForSingleObject(proc, 1500) == WAIT_TIMEOUT) TerminateProcess(proc, 1);
			CloseHandle(proc);
			proc = nullptr;
		}
	}

	bool Spawn(std::string &err);
	void ReaderLoop(HANDLE out, uint64_t gen);
	void PumpLoop();
	void HandleLine(std::string const& line);
	void OnDeath();
	uint64_t gen = 0;
};

bool PreviewService::Impl::Spawn(std::string &err) {
	// o leitor anterior já terminou (EOF) ou vai terminar ao fechar o pipe
	CloseHandles();
	if (reader.joinable()) reader.join();

	agi::fs::path exe = exe_provider();
	std::error_code ec;
	if (exe.empty() || !std::filesystem::exists(exe, ec)) {
		err = "TenshoPreview.exe não encontrado" + (exe.empty() ? std::string() : ": " + exe.string());
		return false;
	}

	SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
	HANDLE child_in_r = nullptr, child_in_w = nullptr, child_out_r = nullptr, child_out_w = nullptr;
	if (!CreatePipe(&child_in_r, &child_in_w, &sa, 0) || !CreatePipe(&child_out_r, &child_out_w, &sa, 0)) {
		err = "CreatePipe falhou";
		return false;
	}
	SetHandleInformation(child_in_w, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(child_out_r, HANDLE_FLAG_INHERIT, 0);
	HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = child_in_r;
	si.hStdOutput = child_out_w;
	si.hStdError = nul != INVALID_HANDLE_VALUE ? nul : child_out_w;

	std::wstring cmd = L"\"" + exe.wstring() + L"\" --serve";
	std::wstring cwd = exe.parent_path().wstring();
	PROCESS_INFORMATION pi{};
	BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
	                         CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, nullptr, cwd.c_str(), &si, &pi);
	DWORD gle = GetLastError();
	CloseHandle(child_in_r);
	CloseHandle(child_out_w);
	if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
	if (!ok) {
		CloseHandle(child_in_w);
		CloseHandle(child_out_r);
		err = "não foi possível iniciar " + exe.string() + " (erro " + std::to_string(gle) + ")";
		return false;
	}

	// o job mata o serviço se o Aegisub cair sem fechar o pipe (o stdin fechado já o encerra no caso normal)
	if (!job) {
		job = CreateJobObjectW(nullptr, nullptr);
		if (job) {
			JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
			info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
			SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
		}
	}
	if (job) AssignProcessToJobObject(job, pi.hProcess);
	ResumeThread(pi.hThread);
	CloseHandle(pi.hThread);

	proc = pi.hProcess;
	in_w = child_in_w;
	out_r = child_out_r;
	proc_alive = true;
	got_reply = false;
	++gen;
	reader = std::thread([this, out = out_r, g = gen] { ReaderLoop(out, g); });
	return true;
}

void PreviewService::Impl::ReaderLoop(HANDLE out, uint64_t g) {
	std::string buf;
	char chunk[65536];
	for (;;) {
		DWORD n = 0;
		if (!ReadFile(out, chunk, sizeof(chunk), &n, nullptr) || n == 0) break;
		buf.append(chunk, n);
		size_t pos;
		while ((pos = buf.find('\n')) != std::string::npos) {
			std::string line = buf.substr(0, pos);
			buf.erase(0, pos + 1);
			if (!line.empty()) HandleLine(line);
		}
	}
	std::lock_guard lk(m);
	if (g == gen && !quit) OnDeath();
}

// chamar com `m` travado
void PreviewService::Impl::OnDeath() {
	proc_alive = false;
	if (!got_reply) ++quick_deaths; else quick_deaths = 0;
	last_error = "o serviço de conversão encerrou";
	LOG_W("tensho/preview") << last_error;
	if (inflight_convert) {
		ConvReq req = std::move(*inflight_convert);
		inflight_convert.reset();
		if (req.id == latest_convert_id) {
			if (req.retries < 2 && quick_deaths < 3 && !pending_convert) {
				++req.retries;
				pending_convert = std::move(req);   // reinicia o processo e tenta de novo
			}
			else if (!pending_convert) FailConvert(std::move(req), "o serviço de conversão caiu repetidamente");
		}
	}
	FailProxies("o serviço de conversão encerrou");
	cv.notify_all();
}

void PreviewService::Impl::HandleLine(std::string const& line) {
	json::Object o;
	if (!json::parse_object(line, o)) return;
	auto id_it = o.find("id");
	if (id_it == o.end()) return;
	uint64_t id = static_cast<uint64_t>(id_it->second.num);

	std::lock_guard lk(m);
	got_reply = true;
	quick_deaths = 0;
	last_error.clear();

	if (inflight_convert && inflight_convert->id == id) {
		ConvReq req = std::move(*inflight_convert);
		inflight_convert.reset();
		if (id != latest_convert_id) return;   // resultado velho: só a última requisição importa
		PreviewService::ConvertResult r;
		r.round_trip_ms = ms_since(req.sent);
		if (auto it = o.find("ytt"); it != o.end()) {
			r.ok = true;
			r.ytt = std::move(it->second.str);
			if (auto ms = o.find("ms"); ms != o.end()) r.service_ms = ms->second.num;
		}
		else if (auto e = o.find("error"); e != o.end()) r.error = e->second.str;
		else r.error = "resposta sem ytt";
		DeliverConvert(std::move(req), std::move(r));
		return;
	}

	for (auto it = probes.begin(); it != probes.end(); ++it) {
		if (it->id != id) continue;
		PreviewService::ProbeResult r;
		if (auto c = o.find("codec"); c != o.end()) {
			r.ok = true;
			r.codec = c->second.str;
			if (auto w = o.find("width"); w != o.end()) r.width = static_cast<int>(w->second.num);
			if (auto hh = o.find("height"); hh != o.end()) r.height = static_cast<int>(hh->second.num);
		}
		else if (auto e = o.find("error"); e != o.end()) r.error = e->second.str;
		else r.error = "resposta sem codec";
		Post([cb = it->cb, r] { cb(r); });
		probes.erase(it);
		return;
	}

	for (auto it = proxies.begin(); it != proxies.end(); ++it) {
		if (it->id != id) continue;
		PreviewService::ProxyResult r;
		if (o.find("cancel") != o.end() && o.find("cancelled") == o.end()) return;   // confirmação do pedido de cancelar (a resposta de verdade é "cancelled")
		if (auto p = o.find("progress"); p != o.end()) r.progress = p->second.num;
		else if (o.find("cancelled") != o.end()) { r.done = true; r.cancelled = true; }
		else {
			r.done = true;
			if (auto path = o.find("path"); path != o.end()) { r.ok = true; r.path = path->second.str; }
			else if (auto e = o.find("error"); e != o.end()) r.error = e->second.str;
		}
		Post([cb = it->cb, r] { cb(r); });
		if (r.done) proxies.erase(it);
		return;
	}
}

void PreviewService::Impl::PumpLoop() {
	std::unique_lock lk(m);
	while (!quit) {
		cv.wait(lk, [&] {
			return quit || pending_convert || !cancels.empty()
				|| std::any_of(proxies.begin(), proxies.end(), [](ProxyReq const& p) { return !p.sent; })
				|| std::any_of(probes.begin(), probes.end(), [](ProbeReq const& p) { return !p.sent; });
		});
		if (quit) break;

		if (!proc_alive) {
			std::string err;
			lk.unlock();
			bool ok = Spawn(err);
			lk.lock();
			if (!ok) {
				last_error = err;
				LOG_E("tensho/preview") << err;
				if (pending_convert) { ConvReq r = std::move(*pending_convert); pending_convert.reset(); FailConvert(std::move(r), err); }
				FailProxies(err);
				continue;
			}
		}

		std::string out;
		if (pending_convert) {
			ConvReq req = std::move(*pending_convert);
			pending_convert.reset();
			out += "{\"id\":" + std::to_string(req.id) + ",\"op\":\"convert\",\"ass\":" + json::quote(req.ass) + "}\n";
			req.sent = Clock::now();
			inflight_convert = std::move(req);
			inflight_convert->ass.clear();   // o texto já foi serializado; não guardar duas cópias
			inflight_convert->ass.shrink_to_fit();
		}
		for (auto &p : proxies) {
			if (p.sent) continue;
			p.sent = true;
			out += "{\"id\":" + std::to_string(p.id) + ",\"op\":\"proxy\",\"video\":" + json::quote(p.video) +
			       (p.height > 0 ? ",\"height\":" + std::to_string(p.height) : std::string()) + "}\n";
		}
		for (auto &p : probes) {
			if (p.sent) continue;
			p.sent = true;
			out += "{\"id\":" + std::to_string(p.id) + ",\"op\":\"probe\",\"video\":" + json::quote(p.video) + "}\n";
		}
		for (uint64_t target : cancels)
			out += "{\"id\":" + std::to_string(next_id++) + ",\"op\":\"cancel\",\"target\":" + std::to_string(target) + "}\n";
		cancels.clear();

		HANDLE w = in_w;
		lk.unlock();
		bool wrote = true;
		size_t off = 0;
		while (off < out.size()) {
			DWORD n = 0;
			if (!WriteFile(w, out.data() + off, static_cast<DWORD>(std::min<size_t>(out.size() - off, 1 << 20)), &n, nullptr) || n == 0) { wrote = false; break; }
			off += n;
		}
		lk.lock();
		if (!wrote && proc_alive && w == in_w) {
			// pipe quebrado: o processo morreu; o leitor vai ver o EOF e chamar OnDeath. Garante que ele veja.
			if (proc) TerminateProcess(proc, 1);
		}
	}
}

PreviewService::PreviewService(std::function<agi::fs::path()> exe_provider)
: impl(std::make_shared<Impl>()) {
	impl->exe_provider = std::move(exe_provider);
	impl->pump = std::thread([im = impl] { im->PumpLoop(); });
}

PreviewService::~PreviewService() {
	impl->alive->store(false);
	{
		std::lock_guard lk(impl->m);
		impl->quit = true;
	}
	impl->cv.notify_all();
	if (impl->pump.joinable()) impl->pump.join();
	impl->CloseHandles();   // fecha o stdin: o serviço encerra sozinho; senão é terminado
	if (impl->reader.joinable()) impl->reader.join();
	if (impl->job) { CloseHandle(impl->job); impl->job = nullptr; }
}

void PreviewService::Convert(std::string ass, std::function<void(ConvertResult const&)> on_result) {
	{
		std::lock_guard lk(impl->m);
		ConvReq req;
		req.id = impl->next_id++;
		req.ass = std::move(ass);
		req.cb = std::move(on_result);
		impl->latest_convert_id = req.id;
		// a anterior ainda não enviada é descartada; a já enviada tem o resultado ignorado ao chegar
		impl->pending_convert = std::move(req);
		if (!impl->proc_alive) impl->quick_deaths = std::min(impl->quick_deaths, 2);   // uma edição nova sempre tenta de novo
	}
	impl->cv.notify_all();
}

uint64_t PreviewService::Proxy(std::string video, std::function<void(ProxyResult const&)> on_result, int height) {
	uint64_t id;
	{
		std::lock_guard lk(impl->m);
		ProxyReq req;
		req.id = id = impl->next_id++;
		req.video = std::move(video);
		req.height = height;
		req.cb = std::move(on_result);
		impl->proxies.push_back(std::move(req));
	}
	impl->cv.notify_all();
	return id;
}

void PreviewService::CancelProxy(uint64_t id) {
	{
		std::lock_guard lk(impl->m);
		impl->cancels.push_back(id);
	}
	impl->cv.notify_all();
}

void PreviewService::Probe(std::string video, std::function<void(ProbeResult const&)> on_result) {
	{
		std::lock_guard lk(impl->m);
		ProbeReq req;
		req.id = impl->next_id++;
		req.video = std::move(video);
		req.cb = std::move(on_result);
		impl->probes.push_back(std::move(req));
	}
	impl->cv.notify_all();
}

std::string PreviewService::LastProcessError() const {
	std::lock_guard lk(impl->m);
	return impl->last_error;
}

}
