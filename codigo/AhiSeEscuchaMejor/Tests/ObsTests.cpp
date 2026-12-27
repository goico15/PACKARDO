// Arranca el libobs instalado (sin la ventana de OBS), carga la DLL real y mide a la salida del mixer.
// Uso: AsemObsTests <plugin.dll> <carpeta data> <frecuencia OBS> <frecuencia host> <bloque>
#include "../Core/SendClient.h"
#include "Residual.h"
#include <obs.h>
#include <cstdio>
#include <cstdlib>

static int failures = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "[OK]   " : "[FALLA]", what); std::fflush(stdout); if (!ok) ++failures; }

struct Mix { std::mutex m; std::vector<float> l, r; std::vector<uint64_t> at; };

int main(int argc, char** argv)
{
    if (argc < 6) return 2;
    const uint32_t obsRate = uint32_t(std::atoi(argv[3])), rate = uint32_t(std::atoi(argv[4])), block = uint32_t(std::atoi(argv[5]));
    char text[512];
    base_set_log_handler([](int level, const char* f, va_list a, void*) { if (level <= LOG_WARNING) { std::printf("  obs: "); std::vprintf(f, a); std::printf("\n"); } }, nullptr);
    std::printf("libobs %s, OBS %u Hz, host %u Hz / %u\n", obs_get_version_string(), obsRate, rate, block);
    check(obs_startup("es-ES", nullptr, nullptr), "libobs real arranca");
    obs_audio_info ai { obsRate, SPEAKERS_STEREO };
    check(obs_reset_audio(&ai), "Motor de audio de OBS activo");
    // libobs mezcla el audio recorriendo las mezclas de video: sin video no hay mixer.
    obs_video_info vi = {};
    
    char dll[MAX_PATH] {}; GetModuleFileNameA(GetModuleHandleA("obs.dll"), dll, MAX_PATH); // el ejecutable no vive junto a OBS
    std::string graphics = dll; graphics.resize(graphics.find_last_of('\\') + 1); graphics += "libobs-d3d11.dll";
    vi.graphics_module = graphics.c_str(); vi.fps_num = 30; vi.fps_den = 1;
    vi.base_width = vi.output_width = 320; vi.base_height = vi.output_height = 240;
    vi.output_format = VIDEO_FORMAT_NV12; vi.gpu_conversion = true;
    vi.colorspace = VIDEO_CS_709; vi.range = VIDEO_RANGE_PARTIAL; vi.scale_type = OBS_SCALE_BILINEAR;
    const int video = obs_reset_video(&vi);
    std::snprintf(text, sizeof text, "Motor de video de OBS activo (codigo %d)", video);
    check(video == OBS_VIDEO_SUCCESS, text);
    if (video != OBS_VIDEO_SUCCESS) return 1; // sin mixer el resto no mide nada

    obs_module_t* module = nullptr;
    const int opened = obs_open_module(&module, argv[1], argv[2]);
    check(opened == MODULE_SUCCESS && obs_init_module(module), "OBS acepta y carga la DLL");
    if (opened != MODULE_SUCCESS) return 1;

    auto* set = obs_data_create();
    auto* src = obs_source_create("ahi_se_escucha_mejor_receiver", "prueba", set, nullptr);
    check(src != nullptr, "Fuente creada");
    if (src == nullptr) return 1;
    const std::string code = obs_data_get_string(set, "receiver_code");
    auto* copy = obs_source_create("ahi_se_escucha_mejor_receiver", "copia", set, nullptr);
    auto* copySet = obs_source_get_settings(copy);
    check(code.size() == 8 && code != obs_data_get_string(copySet, "receiver_code"), "Dos fuentes con el mismo ajuste reciben codigos distintos");
    obs_data_release(copySet); obs_source_release(copy); obs_data_release(set);

    std::snprintf(text, sizeof text, "Nombre visible: %s", obs_source_get_display_name("ahi_se_escucha_mejor_receiver"));
    check(std::string(text).find("AHI SE ESCUCHA MEJOR? Receiver") != std::string::npos, text);

    obs_set_output_source(0, src);
    Mix mix;
    audio_convert_info conv { obsRate, AUDIO_FORMAT_FLOAT_PLANAR, SPEAKERS_STEREO };
    obs_add_raw_audio_callback(0, &conv, [](void* p, size_t, audio_data* d)
    {
        auto& x = *static_cast<Mix*>(p); const auto now = asem::nowNs(); std::lock_guard g(x.m);
        auto *l = reinterpret_cast<float*>(d->data[0]), *r = reinterpret_cast<float*>(d->data[1]);
        for (uint32_t i = 0; i < d->frames; ++i) { x.l.push_back(l[i]); x.r.push_back(r[i]); x.at.push_back(now); }
    }, &mix);

    asem::SendClient tx; tx.setHostFormat(rate, block);
    std::atomic<bool> stop { false }, impulses { false }; std::mutex im; std::vector<uint64_t> sentAt;
    std::thread host([&]
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        asem::Ticker tick; std::vector<float> b(size_t(block) * 2); const auto t0 = asem::nowNs(); uint64_t pos = 0;
        while (!stop)
        {
            const double wait = double(pos) / rate - double(asem::nowNs() - t0) * 1e-9;
            if (wait > 0) { tick.arm(std::min(2.0, wait * 1000)); WaitForSingleObject(tick.timer, 20); continue; }
            const auto now = asem::nowNs();
            for (uint32_t i = 0; i < block; ++i)
            {
                const double n = double(pos + i);
                float l = 0.5f * float(std::sin(n * kTau * 440 / rate)), r = 0.25f * float(std::sin(n * kTau * 1000 / rate));
                if (impulses) { l = r = 0; if ((pos + i) % (rate / 2) == 0) { l = r = 0.9f; std::lock_guard g(im); sentAt.push_back(now + uint64_t(i * 1e9 / rate)); } }
                b[i * 2] = l; b[i * 2 + 1] = r;
            }
            tx.push(b.data(), block, rate, block, now, 0.5f);
            pos += block;
        }
    });

    tx.connect(code, 25, false);
    for (int i = 0; i < 300 && tx.snapshot().state != asem::SendState::Sending; ++i) Sleep(10);
    check(tx.snapshot().state == asem::SendState::Sending, "El emisor llega a SENDING contra OBS");
    Sleep(12000);
    {
        std::lock_guard g(mix.m);
        double worst = -300, al = 0, ar = 0; const int w = int(obsRate / 2), n = int(mix.l.size());
        for (int at = n - int(obsRate * 8); at >= 0 && at + w <= n; at += w)
        {
            const auto a = residual(mix.l.data() + at, w, 440, obsRate), c = residual(mix.r.data() + at, w, 1000, obsRate);
            worst = std::max({ worst, a.first, c.first }); al = a.second; ar = c.second;
        }
        const auto s = tx.snapshot();
        std::snprintf(text, sizeof text, "Mixer de OBS: L 440 Hz %.3f, R 1000 Hz %.3f, residuo %.1f dB, cortes %llu, drops %llu, demora hasta OBS %.1f ms", al, ar, worst,
                      (unsigned long long) s.remote.underruns, (unsigned long long) (s.localDrops + s.remote.framesDropped), s.remote.delayUs / 1000.0);
        check(n > int(obsRate * 8) && worst < -60 && std::abs(al - .5) < .005 && std::abs(ar - .25) < .005 && s.remote.underruns == 0 && s.localDrops + s.remote.framesDropped == 0, text);
    }

    impulses = true; Sleep(1000);
    { std::lock_guard g(mix.m); mix.l.clear(); mix.r.clear(); mix.at.clear(); }
    Sleep(5000);
    {
        std::lock_guard g(mix.m); double sum = 0, top = 0; int count = 0;
        for (size_t i = 1; i + 1 < mix.l.size(); ++i)
            if (mix.l[i] > .4f && mix.l[i] >= mix.l[i - 1] && mix.l[i] > mix.l[i + 1])
            {
                double best = 1e9; std::lock_guard k(im);
                for (auto t : sentAt) if (mix.at[i] > t) best = std::min(best, double(mix.at[i] - t) / 1e6);
                sum += best; top = std::max(top, best); ++count;
            }
        std::snprintf(text, sizeof text, "Demora total VST -> salida del mixer de OBS: media %.1f ms, max %.1f ms (%d impulsos)", count ? sum / count : 0, top, count);
        check(count >= 7 && top < 250, text);
    }

    auto* props = obs_source_properties(src);
    std::snprintf(text, sizeof text, "Propiedades: %s / %s", obs_property_description(obs_properties_get(props, "code_info")), obs_property_description(obs_properties_get(props, "state_info")));
    check(std::string(text).find("Recibiendo") != std::string::npos, text);
    obs_properties_destroy(props);

    // Quitar la fuente mientras recibe: no debe colgar ni romper.
    const auto before = asem::nowNs();
    obs_set_output_source(0, nullptr); obs_source_release(src);
    for (int i = 0; i < 300 && tx.snapshot().state != asem::SendState::Error; ++i) Sleep(10);
    check(tx.snapshot().state == asem::SendState::Error && asem::nowNs() - before < 3000000000ull, "Borrar la fuente en pleno envio: cierra limpio y el VST lo informa");
    stop = true; host.join(); tx.disconnect();
    obs_shutdown();
    const long leaks = bnum_allocs();
    std::snprintf(text, sizeof text, "Cierre de libobs, memoria sin liberar: %ld", leaks);
    check(leaks == 0, text);
    std::printf(failures ? "FALLAS: %d\n" : "GRUPO OK\n", failures);
    return failures != 0;
}
