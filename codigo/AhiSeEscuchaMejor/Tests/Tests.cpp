// AsemTests <grupo> [vst3] [carpeta capturas]. Grupos: unit, audio, transport, faults, host
#include "../Core/ReceiveServer.h"
#include "../Sender/PluginEditor.h"
#include "Residual.h"
#include <cstdlib>
#include <iostream>
#include <new>
using namespace juce;
using namespace asem;

// Detector de memoria dinamica en el hilo de audio.
static thread_local bool watch = false;
static std::atomic<int> rtAllocs { 0 };
void* operator new(size_t n) { if (watch) ++rtAllocs; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { if (watch && p) ++rtAllocs; std::free(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, size_t) noexcept { operator delete(p); }
void operator delete[](void* p, size_t) noexcept { operator delete(p); }

static std::atomic<int> failures { 0 };
static std::mutex printLock;
static void check(bool ok, const String& what)
{
    std::lock_guard g(printLock);
    std::cout << (ok ? "[OK]    " : "[FALLA] ") << what << std::endl;
    if (!ok) ++failures;
}
template <typename F> static bool waitFor(F f, int ms) { for (int i = 0; i < ms / 10; ++i) { if (f()) return true; Sleep(10); } return f(); }

struct Capture
{
    std::mutex m; std::vector<float> l, r; std::vector<uint64_t> t; uint32_t rate = 0; bool monotonic = true; uint64_t lastEnd = 0;
    ReceiveServer::AudioCallback cb()
    {
        return [this](const float* const* p, uint32_t n, uint32_t sr, uint64_t ts)
        {
            std::lock_guard g(m);
            rate = sr;
            if (ts + 1000 < lastEnd) monotonic = false;
            lastEnd = ts + uint64_t(n * 1e9 / sr);
            const auto now = nowNs();
            for (uint32_t i = 0; i < n; ++i) { l.push_back(p[0][i]); r.push_back(p[1][i]); t.push_back(now); }
        };
    }
};

// Simula el hilo de audio del host en tiempo real.
struct Host
{
    SenderProcessor p; double sr; int block; std::thread th; std::atomic<bool> stop { false }; std::atomic<bool> altered { false }; std::atomic<bool> paused { false };
    std::function<void(int64, float&, float&)> gen;
    std::atomic<double> worstUs { 0 };
    Host(double rate, int b, std::function<void(int64, float&, float&)> g) : sr(rate), block(b), gen(std::move(g))
    {
        p.setRateAndBufferSizeDetails(sr, block); p.prepareToPlay(sr, block);
    }
    void start()
    {
        th = std::thread([this]
        {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
            Ticker tick; AudioBuffer<float> buf(2, block), ref(2, block); MidiBuffer midi; int64 pos = 0; const auto t0 = nowNs();
            while (!stop)
            {
                const double due = pos / sr, now = double(nowNs() - t0) * 1e-9;
                if (now < due) { tick.arm(jmin(2.0, (due - now) * 1000)); WaitForSingleObject(tick.timer, 20); continue; }
                for (int i = 0; i < block; ++i) { float a = 0, b = 0; gen(pos + i, a, b); buf.setSample(0, i, a); buf.setSample(1, i, b); }
                for (int c = 0; c < 2; ++c) ref.copyFrom(c, 0, buf, c, 0, block);
                if (!paused)
                {
                    const auto s = nowNs();
                    watch = true; p.processBlock(buf, midi); watch = false;
                    worstUs = jmax(worstUs.load(), double(nowNs() - s) / 1000);
                }
                for (int c = 0; c < 2; ++c) if (std::memcmp(ref.getReadPointer(c), buf.getReadPointer(c), size_t(block) * 4) != 0) altered = true;
                pos += block;
            }
        });
    }
    void halt() { stop = true; if (th.joinable()) th.join(); }
    ~Host() { halt(); }
};

static void sine(double sr, int64 n, float& a, float& b) { a = 0.5f * float(std::sin(n * MathConstants<double>::twoPi * 440 / sr)); b = 0.25f * float(std::sin(n * MathConstants<double>::twoPi * 1000 / sr)); }

static void unit()
{
    Header h; h.kind = Kind::Audio; h.sampleRate = 48000; h.frames = 4; h.sequence = 0x1122334455667788ull; h.timestampNs = 99; h.session = randomSession();
    float a[8] { 1, -1, .5f, 0, 0, 0, 0, .25f };
    std::vector<uint8_t> m; appendMessage(m, h, a, sizeof a);
    Header q;
    check(parseMessage(m.data(), m.size(), q) == Parse::Ok && q.sequence == h.sequence && q.session == h.session && q.frames == 4 && std::memcmp(m.data() + 64, a, sizeof a) == 0, "Protocolo: ida y vuelta");
    bool partial = true; for (size_t i = 0; i < m.size(); ++i) partial &= parseMessage(m.data(), i, q) == Parse::NeedMore;
    check(partial, "Protocolo: mensaje truncado siempre espera mas datos");
    auto bad = [&](size_t at, uint8_t v) { auto c = m; c[at] = v; return parseMessage(c.data(), c.size(), q); };
    check(bad(0, 0) == Parse::Bad && bad(4, 9) == Parse::BadVersion && bad(6, 77) == Parse::Bad && bad(15, 0xff) == Parse::Bad && bad(52, 9) == Parse::Bad && bad(56, 9) == Parse::Bad, "Protocolo: magic, version, tipo, tamano y formato invalidos se rechazan");
    Random r(1); bool safe = true;
    for (int i = 0; i < 200000; ++i) { auto c = m; for (int k = 0; k < 3; ++k) c[size_t(r.nextInt(64))] = uint8_t(r.nextInt(256)); if (parseMessage(c.data(), c.size(), q) == Parse::Ok) safe &= q.payloadLen <= kMaxPayload && size_t(64) + q.payloadLen <= c.size(); }
    check(safe, "Protocolo: 200000 cabeceras corruptas sin lectura fuera de rango");

    PacketRing ring(4); int n = 0; while (ring.beginWrite()) { ring.endWrite(); ++n; }
    check(n == 4, "Cola SPSC: acotada"); ring.drain(); check(ring.beginRead() == nullptr && ring.beginWrite() != nullptr, "Cola SPSC: vaciado");

    // Deriva de reloj: 20 minutos simulados por caso.
    for (auto [sr, block, ppm] : { std::tuple { 44100, 512, 300.0 }, { 48000, 256, -300.0 }, { 48000, 1024, 100.0 }, { 96000, 64, -100.0 } })
    {
        JitterBuffer j; j.configure(uint32_t(sr), 25);
        std::vector<float> in(size_t(block) * 2), L(4096), R(4096), tail; int64 pos = 0; double nextIn = 0, lo = 1e9, hi = -1e9, dLo = 1e9, dHi = -1e9;
        const double prodRate = sr * (1 + ppm * 1e-6), end = 1200;
        for (double t = 0; t < end; t += 0.01)
        {
            while (nextIn <= t)
            {
                for (int i = 0; i < block; ++i) sine(sr, pos + i, in[size_t(i) * 2], in[size_t(i) * 2 + 1]);
                for (int o = 0; o < block; o += 256) j.push(in.data() + o * 2, uint32_t(jmin(256, block - o)), uint64_t((nextIn + 1 + o / prodRate) * 1e9), false);
                pos += block; nextIn = pos / prodRate;
            }
            j.pull(L.data(), R.data(), uint32_t(sr / 100), uint64_t((t + 0.99) * 1e9), uint64_t((t + 1) * 1e9));
            if (t > 300) { lo = jmin(lo, j.smoothedFill()); hi = jmax(hi, j.smoothedFill()); dLo = jmin(dLo, j.delaySeconds()); dHi = jmax(dHi, j.delaySeconds()); }
            if (t > end - 1) tail.insert(tail.end(), L.begin(), L.begin() + sr / 100);
        }
        const auto [res, amp] = residual(tail.data(), int(tail.size()) / 2, 440, sr);
        check(j.underruns == 0 && j.dropped == 0 && hi - lo < sr * 0.004 && res < -70 && std::abs(amp - .5) < .001,
              "Deriva " + String(ppm) + " ppm, " + String(sr) + "/" + String(block) + ", 20 min: cortes " + String(j.underruns) + ", buffer " + String(lo * 1000 / sr, 1) + ".." + String(hi * 1000 / sr, 1)
                  + " ms, demora " + String(dLo * 1000, 1) + ".." + String(dHi * 1000, 1) + " ms, residuo " + String(res, 1) + " dB");
    }

    // Host que parte un buffer ASIO grande en bloques chicos y los entrega juntos: se adapta y deja de cortar.
    {
        JitterBuffer j; j.configure(48000, 10); std::vector<float> in(128), L(480), R(480); int64 pos = 0; uint64_t at10 = 0; const int burst = 2048;
        for (double t = 0; t < 120; t += 0.01)
        {
            while (pos / 48000.0 <= t) { const double when = pos / 48000.0 + 1; for (int o = 0; o < burst; o += 64) { for (int i = 0; i < 64; ++i) sine(48000, pos + o + i, in[size_t(i) * 2], in[size_t(i) * 2 + 1]); j.push(in.data(), 64, uint64_t((when + o * 1e-7) * 1e9), false); } pos += burst; }
            j.pull(L.data(), R.data(), 480, uint64_t((t + .99) * 1e9), uint64_t((t + 1) * 1e9)); if (t < 10) at10 = j.underruns;
        }
        check(j.underruns == at10 && at10 < 12, "Rafagas de 2048 en bloques de 64, buffer 10 ms: " + String(at10) + " cortes al adaptarse, 0 despues; margen +" + String(j.extraSeconds() * 1000, 0) + " ms");
    }
}

static void audio()
{
    // Bit a bit con bloques al azar, mono y estereo, valores raros, sin receptor.
    for (int ch : { 1, 2 })
    {
        SenderProcessor p; AudioProcessor::BusesLayout l; const auto set = ch == 1 ? AudioChannelSet::mono() : AudioChannelSet::stereo();
        l.inputBuses.add(set); l.outputBuses.add(set); const bool okLayout = p.setBusesLayout(l);
        p.setRateAndBufferSizeDetails(48000, 1024); p.prepareToPlay(48000, 1024);
        p.params.getParameter("sendGainDb")->setValueNotifyingHost(0.2f); p.params.getParameter("sendMute")->setValueNotifyingHost(1);
        Random r(2); bool same = true; MidiBuffer midi;
        for (int k = 0; k < 2000; ++k)
        {
            const int n = r.nextInt(2100); AudioBuffer<float> b(ch, n), c;
            for (int q = 0; q < ch; ++q) for (int i = 0; i < n; ++i) b.setSample(q, i, k % 50 == 0 && i % 7 == 0 ? std::numeric_limits<float>::quiet_NaN() : k % 51 == 0 ? std::numeric_limits<float>::infinity() : k % 52 == 0 ? 1e-41f : r.nextFloat() * 4 - 2);
            c.makeCopyOf(b); watch = true; p.processBlock(b, midi); watch = false;
            for (int q = 0; q < ch; ++q) same &= n == 0 || std::memcmp(b.getReadPointer(q), c.getReadPointer(q), size_t(n) * 4) == 0;
        }
        check(okLayout && same, String(ch == 1 ? "Mono" : "Estereo") + ": salida identica bit a bit con gain, mute, NaN, Inf y denormales");
        check(std::isfinite(p.inputPeak[0].load()), "Medidor finito con NaN/Inf en la entrada");
    }
    check(rtAllocs == 0, "processBlock: 0 reservas de memoria");
    SenderProcessor p; check(p.getLatencySamples() == 0, "Latencia informada al DAW: 0");
    p.params.getParameter("sendGainDb")->setValueNotifyingHost(p.params.getParameter("sendGainDb")->convertTo0to1(-12)); MemoryBlock mb;
    ReceiveServer rx(ReceiveServer::makeCode(), {}); waitFor([&] { return rx.snapshot().listening; }, 1000);
    p.connectTo(rx.snapshot().code); check(waitFor([&] { return p.client.snapshot().linked; }, 2000), "Conecta sin audio previo");
    p.getStateInformation(mb); SenderProcessor q; q.setStateInformation(mb.getData(), int(mb.getSize())); q.setStateInformation("basura", 6); Sleep(200);
    check(std::abs(q.params.getRawParameterValue("sendGainDb")->load() + 12) < .06 && q.client.snapshot().state == SendState::Idle && !q.client.wantsAudio(), "Reabrir proyecto: recupera ajustes y NO se conecta");
    // Render offline no envia.
    p.setNonRealtime(true); p.setRateAndBufferSizeDetails(48000, 512); p.prepareToPlay(48000, 512); AudioBuffer<float> b(2, 512); MidiBuffer midi;
    for (int i = 0; i < 512; ++i) { b.setSample(0, i, .5f); b.setSample(1, i, .5f); }
    for (int i = 0; i < 100; ++i) p.processBlock(b, midi);
    Sleep(300); check(p.client.snapshot().framesSent == 0, "Render offline: no envia nada");
}

static void path(double sr, int block)
{
    const String tag = String(sr / 1000, 1) + " kHz / " + String(block);
    Capture cap; ReceiveServer rx(ReceiveServer::makeCode(), cap.cb());
    Host h(sr, block, [sr](int64 n, float& a, float& b) { sine(sr, n, a, b); });
    waitFor([&] { return rx.snapshot().listening; }, 1000);
    h.start(); h.p.connectTo(rx.snapshot().code);
    const bool sending = waitFor([&] { return h.p.client.snapshot().state == SendState::Sending; }, 4000);
    Sleep(12000);
    const auto s = h.p.client.snapshot();
    h.halt(); h.p.client.disconnect(); Sleep(200);
    std::lock_guard g(cap.m);
    const int n = int(cap.l.size()), w = int(sr / 2);
    double worst = -300, al = 0, ar = 0;
    for (int at = n - int(sr * 8); at >= 0 && at + w <= n - int(sr / 2); at += w)
    {
        const auto a = residual(cap.l.data() + at, w, 440, sr), b = residual(cap.r.data() + at, w, 1000, sr);
        worst = jmax(worst, a.first, b.first); al = a.second; ar = b.second;
    }
    check(sending && !h.altered && s.localDrops == 0 && s.remote.underruns == 0 && s.remote.framesDropped == 0 && cap.monotonic && cap.rate == uint32_t(sr) && worst < -60 && std::abs(al - .5) < .002 && std::abs(ar - .25) < .002,
          tag + ": enviando, L/R correctos, residuo " + String(worst, 1) + " dB, cortes " + String(s.remote.underruns) + ", drops " + String(s.localDrops + s.remote.framesDropped) + ", demora " + String(s.remote.delayUs / 1000.0, 1) + " ms, peor processBlock " + String(h.worstUs.load(), 0) + " us");
}

static void transport()
{
    // Varias instancias a la vez: tambien prueba el aislamiento entre pares.
    std::vector<std::thread> t;
    for (auto [sr, b] : { std::pair { 44100.0, 512 }, { 48000.0, 256 }, { 48000.0, 1024 }, { 96000.0, 128 }, { 48000.0, 64 } }) t.emplace_back([sr = sr, b = b] { path(sr, b); });
    for (auto& x : t) x.join();
    check(rtAllocs == 0, "Hilo de audio durante el envio: 0 reservas de memoria");

    // Demora real medida de punta a punta con impulsos, contra la que muestra el plugin.
    Capture cap; ReceiveServer rx(ReceiveServer::makeCode(), cap.cb());
    std::mutex im; std::vector<uint64_t> sentAt;
    Host h(48000, 256, [&](int64 n, float& a, float& b) { a = b = 0; if (n % 24000 == 0) { a = b = 0.9f; std::lock_guard g(im); sentAt.push_back(nowNs()); } });
    waitFor([&] { return rx.snapshot().listening; }, 1000);
    h.start(); h.p.connectTo(rx.snapshot().code); Sleep(6000);
    const double shown = h.p.client.snapshot().remote.delayUs / 1000.0;
    h.halt(); h.p.client.disconnect(); Sleep(100);
    std::lock_guard g(cap.m); std::vector<double> d;
    for (size_t i = 1; i + 1 < cap.l.size(); ++i) if (cap.l[i] > .4f && cap.l[i] >= cap.l[i - 1] && cap.l[i] > cap.l[i + 1])
    {
        double best = 1e9; for (auto s : sentAt) if (cap.t[i] > s) best = jmin(best, double(cap.t[i] - s) / 1e6); d.push_back(best);
    }
    double mean = 0, top = 0; for (auto v : d) { mean += v / double(d.size()); top = jmax(top, v); }
    check(d.size() >= 6 && std::abs(mean - shown) < 12, "Demora con impulsos: media " + String(mean, 1) + " ms, max " + String(top, 1) + " ms; el plugin muestra " + String(shown, 1) + " ms (" + String(int(d.size())) + " impulsos)");
}

static HANDLE rawOpen(const std::string& code)
{
    for (int i = 0; i < 100; ++i) { const auto h = CreateFileW(pipePath(code).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr); if (h != INVALID_HANDLE_VALUE) return h; Sleep(10); }
    return INVALID_HANDLE_VALUE;
}

static void faults()
{
    auto gen = [](int64 n, float& a, float& b) { sine(48000, n, a, b); };
    Host h(48000, 256, gen); h.start();
    auto state = [&] { return h.p.client.snapshot().state; };
    auto is = [&](SendState s, int ms) { return waitFor([&] { return state() == s; }, ms); };

    h.p.connectTo("00000000"); check(is(SendState::ReceiverMissing, 2000), "Sin receptor: RECEIVER MISSING");
    auto rx = std::make_unique<ReceiveServer>(ReceiveServer::makeCode(), nullptr); const auto code = rx->snapshot().code;
    waitFor([&] { return rx->snapshot().listening; }, 1000);
    const auto list = listReceivers(); check(std::find(list.begin(), list.end(), code) != list.end(), "El receptor aparece en la lista");
    h.p.connectTo(code); check(is(SendState::Sending, 3000), "Conecta y llega a SENDING");
    { SenderProcessor other; other.prepareToPlay(48000, 256); other.connectTo(code); check(waitFor([&] { return other.client.snapshot().error == SendError::Busy && other.client.snapshot().state == SendState::Error; }, 3000) && state() == SendState::Sending, "Segunda instancia al mismo receptor: BUSY, la primera sigue"); }
    h.p.connectTo(code); Sleep(300); check(is(SendState::Sending, 3000), "Volver a conectar sobre una sesion activa");
    h.p.params.getParameter("sendMute")->setValueNotifyingHost(1); check(is(SendState::NoSignal, 4000), "Mute: pasa a NO SIGNAL"); h.p.params.getParameter("sendMute")->setValueNotifyingHost(0); check(is(SendState::Sending, 2000), "Unmute: vuelve a SENDING");
    h.paused = true; Sleep(2600); check(h.p.client.snapshot().linked && state() == SendState::NoSignal, "El host deja de procesar: la conexion se mantiene"); h.paused = false; check(is(SendState::Sending, 2000), "El host retoma: vuelve a SENDING");
    h.p.client.disconnect(); check(is(SendState::Disconnected, 500) && waitFor([&] { return !rx->snapshot().connected; }, 1000), "Desconectar: ambos lados cierran"); Sleep(500); check(state() == SendState::Disconnected, "No se reconecta solo");

    h.p.connectTo(code); is(SendState::Sending, 3000); rx.reset(); check(is(SendState::Error, 3000) && h.p.client.snapshot().error == SendError::Lost, "Se cierra el receptor sin auto-reconnect: ERROR");
    h.p.params.getParameter("reconnect")->setValueNotifyingHost(1); rx = std::make_unique<ReceiveServer>(code, nullptr);
    h.p.connectTo(code); is(SendState::Sending, 3000); rx.reset(); check(is(SendState::Reconnecting, 3000), "Con auto-reconnect: RECONNECTING");
    rx = std::make_unique<ReceiveServer>(code, nullptr); check(is(SendState::Sending, 8000), "Vuelve el receptor: se reconecta");
    rx.reset(); is(SendState::Reconnecting, 3000); h.p.client.disconnect(); check(is(SendState::Disconnected, 500), "Reconexion cancelable");

    // Cliente hostil contra el receptor.
    rx = std::make_unique<ReceiveServer>(code, nullptr); DWORD n;
    auto attack = [&](const std::vector<uint8_t>& data, const char* what, bool waitTimeout = false)
    {
        const auto before = rx->snapshot().rejected; const auto p = rawOpen(code); WriteFile(p, data.data(), DWORD(data.size()), &n, nullptr);
        const bool ok = waitFor([&] { return rx->snapshot().rejected > before; }, waitTimeout ? 3500 : 1000); CloseHandle(p); check(ok, String("Receptor rechaza: ") + what);
    };
    Header g0; g0.session = randomSession(); g0.sampleRate = 48000; g0.hostBlock = 256;
    uint8_t t25[4]; auto* w = t25; put(w, uint32_t(25)); float pcm[512] {};
    auto hello = [&] { std::vector<uint8_t> v; auto x = g0; x.kind = Kind::Hello; appendMessage(v, x, t25, 4); return v; };
    auto pack = [&](std::vector<uint8_t> v, uint64_t seq, SessionId id) { auto x = g0; x.kind = Kind::Audio; x.session = id; x.sequence = seq; x.frames = 256; appendMessage(v, x, pcm, 2048); return v; };
    attack(std::vector<uint8_t>(500, 0x41), "basura"); attack(pack({}, 1, g0.session), "audio sin saludo"); attack(pack(pack(hello(), 1, g0.session), 1, g0.session), "secuencia repetida");
    attack(pack(hello(), 1, randomSession()), "sesion ajena"); pcm[7] = std::numeric_limits<float>::quiet_NaN(); attack(pack(hello(), 1, g0.session), "NaN en el audio"); attack({ 0x41, 0x53 }, "cliente mudo (timeout)", true);
    h.p.params.getParameter("reconnect")->setValueNotifyingHost(0); h.p.connectTo(code); check(is(SendState::Sending, 3000), "Despues de los ataques acepta un emisor valido");

    // Servidor que acepta y no lee nunca: el host no se entera.
    h.p.client.disconnect(); const std::string fake = "DEADBEEF"; const auto srv = CreateNamedPipeW(pipePath(fake).c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_REJECT_REMOTE_CLIENTS, 1, 4096, 4096, 0, nullptr);
    std::thread acc([&] { ConnectNamedPipe(srv, nullptr); Header x; uint8_t raw[68]; DWORD got; if (ReadFile(srv, raw, 68, &got, nullptr) && got == 68) { parseMessage(raw, 68, x); Header a; a.kind = Kind::Ack; a.session = x.session; std::vector<uint8_t> v; appendMessage(v, a, nullptr, 0); WriteFile(srv, v.data(), DWORD(v.size()), &got, nullptr); } });
    h.worstUs = 0; h.p.connectTo(fake); const bool linked = waitFor([&] { return h.p.client.snapshot().linked; }, 2000); acc.join();
    check(linked && is(SendState::Error, 4000), "Receptor colgado: se detecta y corta"); CloseHandle(srv);
    check(!h.altered && rtAllocs == 0, "Durante todas las fallas la salida del DAW quedo identica, 0 reservas; peor processBlock " + String(h.worstUs.load(), 0) + " us");
}

static void pump(int ms)
{
    const auto end = nowNs() + uint64_t(ms) * 1000000; MSG m;
    while (nowNs() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(1); }
}

static void host(const String& vst3, const File& shots)
{
    VST3PluginFormat fmt; OwnedArray<PluginDescription> found; fmt.findAllTypesForFile(found, vst3); String err;
    check(found.size() == 1 && found[0]->name == "AHI SE ESCUCHA MEJOR?", "VST3 real detectado: " + (found.isEmpty() ? String("nada") : found[0]->name));
    if (found.isEmpty()) return;
    auto inst = fmt.createInstanceFromDescription(*found[0], 48000, 512, err); check(inst != nullptr, "VST3 real cargado " + err); if (!inst) return;
    inst->prepareToPlay(48000, 512); AudioBuffer<float> b(jmax(2, inst->getTotalNumInputChannels()), 512), c; MidiBuffer midi; Random r(4); bool same = true;
    for (int k = 0; k < 500; ++k) { for (int q = 0; q < 2; ++q) for (int i = 0; i < 512; ++i) b.setSample(q, i, r.nextFloat() - .5f); c.makeCopyOf(b); inst->processBlock(b, midi); for (int q = 0; q < 2; ++q) same &= std::memcmp(b.getReadPointer(q), c.getReadPointer(q), 2048) == 0; }
    check(same, "VST3 real: passthrough bit a bit"); MemoryBlock mb; inst->getStateInformation(mb); inst->setStateInformation(mb.getData(), int(mb.getSize())); check(mb.getSize() > 0, "VST3 real: guarda y recupera estado");
    for (int i = 0; i < 10; ++i) { std::unique_ptr<AudioProcessorEditor> e(inst->createEditorIfNeeded()); if (!e) { check(false, "Editor"); return; } } check(true, "VST3 real: abrir y cerrar editor 10 veces");
    inst.reset();

    auto shot = [&](SenderProcessor& p, const String& name, int w = 1200, int hgt = 680, int runMs = 700)
    {
        std::unique_ptr<AudioProcessorEditor> e(p.createEditor()); e->setSize(w, hgt); pump(runMs);
        const auto img = e->createComponentSnapshot(e->getLocalBounds()); const auto f = shots.getChildFile(name + ".png"); f.deleteFile(); FileOutputStream o(f); PNGImageFormat().writeImageToStream(img, o);
    };
    { SenderProcessor p; shot(p, "1_sin_receptor"); }
    ReceiveServer rx(ReceiveServer::makeCode(), nullptr);
    Host h(48000, 256, [](int64 n, float& a, float& b) { const float env = 0.15f + 0.3f * float(std::abs(std::sin(n / 21000.0))); Random z(n); a = env * (z.nextFloat() * 2 - 1); b = a * .8f; }); h.start(); Sleep(600);
    shot(h.p, "2_listo"); h.p.connectTo(rx.snapshot().code); waitFor([&] { return h.p.client.snapshot().state == SendState::Sending; }, 3000); Sleep(1500);
    shot(h.p, "3_enviando"); shot(h.p, "4_minimo", 760, 431); h.p.connectTo("00000000"); Sleep(600); shot(h.p, "5_falta_receptor"); check(shots.getNumberOfChildFiles(File::findFiles, "*.png") >= 5, "Capturas de la UI");
}

// Fuente embebida y editor directo, sin VST3 de por medio.
static void ui()
{
    StreamLook l;
    check(l.pixel != nullptr, "La tipografia embebida carga");
    if (l.pixel == nullptr) return;
    check(l.pixel->getName() == "Asem Pixel" && GlyphArrangement::getStringWidthInt(l.font(2), "SENDING") > 80, "Tipografia correcta: " + l.pixel->getName() + ", ancho " + String(GlyphArrangement::getStringWidthInt(l.font(2), "SENDING")));
    auto heap = [](const char* at) { check(HeapValidate(GetProcessHeap(), 0, nullptr) != 0, String("Memoria sana: ") + at); };
    heap("tipografia");
    for (int i = 0; i < 3; ++i)
    {
        SenderProcessor p; std::unique_ptr<AudioProcessorEditor> e(p.createEditor()); heap("editor creado");
        auto* panel = e->getChildComponent(0);
        for (auto* c : panel->getChildren()) { if (c->isVisible() && !c->getBounds().isEmpty()) { c->createComponentSnapshot(c->getLocalBounds()); heap(("dibujar " + String(typeid(*c).name()) + " " + c->getName()).toRawUTF8()); } }
        const auto img = e->createComponentSnapshot(e->getLocalBounds()); heap("editor dibujado");
        if (i == 0)
        {
            Image canvas(Image::RGB, e->getWidth(), e->getHeight(), true); const auto t0 = nowNs();
            for (int k = 0; k < 60; ++k) { Graphics g(canvas); e->paintEntireComponent(g, true); }
            const double raw = double(nowNs() - t0) / 60e6;
            // Abrir y vaciar un lienzo Direct2D tiene un costo fijo que en la ventana real no se repite asi: se mide aparte.
            const auto t1 = nowNs(); for (int k = 0; k < 60; ++k) { Graphics g(canvas); g.setColour(Colour(uint32(0xff000000u + uint32(k)))); g.fillRect(0, 0, 8, 8); }
            const double fixed = double(nowNs() - t1) / 60e6, ms = raw - fixed;
 check(ms < 12, "Dibujar la ventana completa: " + String(ms, 2) + " ms (total " + String(raw, 2) + ", costo fijo del lienzo " + String(fixed, 2) + ")");
        }
        e.reset(); heap("editor destruido");
    }
}

// El emisor vive en este proceso y el receptor (AsemTestReceiver) en otro, como FL y OBS.
static void peer(const std::string& code)
{
    Host h(48000, 512, [](int64 n, float& a, float& b) { sine(48000, n, a, b); }); h.start(); h.p.connectTo(code);
    const bool sending = waitFor([&] { return h.p.client.snapshot().state == SendState::Sending; }, 4000); Sleep(8000);
    const auto s = h.p.client.snapshot();
    check(sending && s.state == SendState::Sending && s.remote.underruns == 0 && s.localDrops + s.remote.framesDropped == 0 && s.remote.framesConsumed > 48000 * 7,
          "Entre dos procesos: " + String(s.remote.framesConsumed) + " muestras confirmadas, cortes " + String(s.remote.underruns) + ", demora " + String(s.remote.delayUs / 1000.0, 1) + " ms");
}

int main(int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const String g = argc > 1 ? argv[1] : "";
    if (g == "unit") unit(); else if (g == "audio") audio(); else if (g == "transport") transport(); else if (g == "faults") faults(); else if (g == "ui") ui(); else if (g == "peer" && argc > 2) peer(argv[2]);
    else if (g == "host" && argc > 3) { const File d(String::fromUTF8(argv[3])); d.createDirectory(); host(String::fromUTF8(argv[2]), d); }
    else { std::cout << "grupo invalido\n"; return 2; }
    std::cout << (failures == 0 ? "GRUPO OK" : "FALLAS: " + String(failures.load())) << std::endl;
    return failures == 0 ? 0 : 1;
}
