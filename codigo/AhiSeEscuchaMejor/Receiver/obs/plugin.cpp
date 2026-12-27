// Fuente de audio para OBS: AHI SE ESCUCHA MEJOR? Receiver
// SPDX-License-Identifier: GPL-2.0-or-later  (enlaza con libobs)
// No inicia stream ni grabacion, no abre red, camara ni microfono.
#include "../../Core/ReceiveServer.h"
#include <obs-module.h>
#include <memory>
#include <set>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("ahi-se-escucha-mejor", "en-US")

namespace
{
constexpr const char* kCode = "receiver_code";
std::mutex codesLock;
std::set<std::string> codes; // codigos en uso en este OBS: una fuente copiada recibe uno propio

bool validCode(const std::string& c)
{
    return c.size() == 8 && c.find_first_not_of("0123456789ABCDEF") == std::string::npos;
}

struct Source
{
    std::string code;
    std::unique_ptr<asem::ReceiveServer> server;
    ~Source()
    {
        server.reset(); // corta los hilos antes de que OBS libere la fuente
        std::lock_guard g(codesLock);
        codes.erase(code);
    }
};

void* create(obs_data_t* settings, obs_source_t* source)
try
{
    auto s = std::make_unique<Source>();
    {
        // El codigo se guarda en la escena: asi el usuario reconoce al mismo receptor la proxima vez.
        std::string wanted = obs_data_get_string(settings, kCode);
        std::lock_guard g(codesLock);
        while (!validCode(wanted) || codes.count(wanted) != 0) wanted = asem::ReceiveServer::makeCode();
        codes.insert(wanted);
        s->code = wanted;
    }
    obs_data_set_string(settings, kCode, s->code.c_str());
    s->server = std::make_unique<asem::ReceiveServer>(s->code, [source](const float* const* planes, uint32_t frames, uint32_t rate, uint64_t tNs)
    {
        obs_source_audio a = {};
        a.data[0] = reinterpret_cast<const uint8_t*>(planes[0]);
        a.data[1] = reinterpret_cast<const uint8_t*>(planes[1]);
        a.frames = frames;
        a.speakers = SPEAKERS_STEREO;
        a.format = AUDIO_FORMAT_FLOAT_PLANAR;
        a.samples_per_sec = rate; // OBS remuestrea si su mezcla usa otra frecuencia
        a.timestamp = tNs;        // QPC, el mismo reloj que os_gettime_ns
        obs_source_output_audio(source, &a);
    });
    blog(LOG_INFO, "[ahi-se-escucha-mejor] receptor %s listo", s->code.c_str());
    return s.release();
}
catch (const std::exception& e)
{
    blog(LOG_ERROR, "[ahi-se-escucha-mejor] no se pudo crear el receptor: %s", e.what());
    return nullptr;
}

std::string stateText(const Source& s)
{
    const auto r = s.server->snapshot();
    if (!r.listening) return obs_module_text("NotListening");
    if (!r.connected) return obs_module_text("Waiting");
    if (r.status.delayUs == 0) return obs_module_text("ConnectedSilent");
    char extra[128];
    snprintf(extra, sizeof extra, " | %u Hz | %s: %.1f ms | %s: %llu", r.sampleRate, obs_module_text("Delay"), r.status.delayUs / 1000.0,
             obs_module_text("Cuts"), static_cast<unsigned long long>(r.status.underruns));
    return obs_module_text("Receiving") + std::string(extra);
}

obs_properties_t* properties(void* data)
{
    auto* p = obs_properties_create();
    if (auto* s = static_cast<Source*>(data))
    {
        const std::string code = std::string(obs_module_text("Code")) + ": OBS " + s->code.substr(0, 4) + "-" + s->code.substr(4);
        obs_properties_add_text(p, "code_info", code.c_str(), OBS_TEXT_INFO);
        obs_properties_add_text(p, "state_info", stateText(*s).c_str(), OBS_TEXT_INFO);
        obs_properties_add_button2(p, "refresh", obs_module_text("Refresh"), [](obs_properties_t* props, obs_property_t*, void* d)
        {
            obs_property_set_description(obs_properties_get(props, "state_info"), stateText(*static_cast<Source*>(d)).c_str());
            return true;
        }, s);
    }
    obs_properties_add_text(p, "help_info", obs_module_text("Help"), OBS_TEXT_INFO);
    return p;
}
} // namespace

MODULE_EXPORT const char* obs_module_name(void) { return "AHI SE ESCUCHA MEJOR? Receiver"; }
MODULE_EXPORT const char* obs_module_description(void) { return "Recibe audio local del VST3 AHI SE ESCUCHA MEJOR?"; }

bool obs_module_load(void)
{
    static obs_source_info info = {};
    info.id = "ahi_se_escucha_mejor_receiver";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_AUDIO | OBS_SOURCE_DO_NOT_DUPLICATE;
    info.icon_type = OBS_ICON_TYPE_AUDIO_INPUT;
    info.get_name = [](void*) { return obs_module_text("SourceName"); };
    info.create = create;
    info.destroy = [](void* d) { delete static_cast<Source*>(d); };
    info.get_properties = properties;
    obs_register_source(&info);
    return true;
}
