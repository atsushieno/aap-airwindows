#include <aap/android-audio-plugin.h>
#include <aap/ext/parameters.h>
#include <aap/ext/state.h>
#include <aap/ext/presets.h>
#include <aap/ext/plugin-info.h>
#include <aap/ext/midi.h>
#include <aap/ext/offline-rendering.h>
#include "AirwinRegistry.h"
#include "cmidi2.h"

class AAPAirwindowsPluginContext {
public:
    AndroidAudioPluginFactory *pluginFactory;
    std::string pluginUniqueID;
    AndroidAudioPluginHost *host;
    AirwinRegistry::awReg& registry;
    std::map<int32_t,float> parameter_default_values{};
    bool active{false};
    std::unique_ptr<AirwinConsolidatedBase> instance{nullptr};
    std::vector<float*> audioInputs{};
    std::vector<float*> audioOutputs{};

    AAPAirwindowsPluginContext(
        AndroidAudioPluginFactory *pluginFactory,
        const char *pluginUniqueID,
        AndroidAudioPluginHost *host,
        AirwinRegistry::awReg& registry) :
        pluginFactory(pluginFactory),
        pluginUniqueID(pluginUniqueID),
        host(host),
        registry(registry) {
        instance = registry.generator();

        // Store the initial parameter values as defaults, so that we can fill
        // valid default values later at anytime.
        for (size_t i = 0, n = registry.nParams; i < n; i++)
            parameter_default_values[i] = instance->getParameter(i);
    }
};

//----

int32_t aap_airwindows_get_parameter_count(aap_parameters_extension_t* ext, AndroidAudioPlugin *plugin) {
    auto ctx = (AAPAirwindowsPluginContext *) plugin->plugin_specific;
    return ctx->registry.nParams;
}

aap_parameter_info_t aap_airwindows_get_parameter(aap_parameters_extension_t* ext, AndroidAudioPlugin *plugin, int32_t index) {
    auto ctx = (AAPAirwindowsPluginContext *) plugin->plugin_specific;
    aap_parameter_info_t info;
    info.stable_id = index;
    ctx->instance->getParameterName(index, info.display_name);
    info.path[0] = '\0';
    info.min_value = 0;
    info.max_value = 1;
    info.default_value = ctx->parameter_default_values[index];
    info.per_note_enabled = false;
    return info;
}

double aap_airwindows_get_parameter_property(aap_parameters_extension_t* ext, AndroidAudioPlugin *plugin, int32_t parameterId, int32_t propertyId) {
    return 0;
}

int32_t aap_airwindows_get_enumeration_count(aap_parameters_extension_t* ext, AndroidAudioPlugin *plugin, int32_t parameterId) {
    // We cannot support unknown number of display names...
    return 0;
}

aap_parameter_enum_t aap_airwindows_get_enumeration(aap_parameters_extension_t* ext, AndroidAudioPlugin *plugin, int32_t parameterId, int32_t enumIndex) {
    aap_parameter_enum_t empty;
    return empty;
}

aap_parameters_extension_t params_ext{
    nullptr,
    aap_airwindows_get_parameter_count,
    aap_airwindows_get_parameter,
    aap_airwindows_get_parameter_property,
    aap_airwindows_get_enumeration_count,
    aap_airwindows_get_enumeration
};

size_t aap_airwindows_get_state_size(aap_state_extension_t*, AndroidAudioPlugin* plugin) {
    auto ctx = static_cast<AAPAirwindowsPluginContext*>(plugin->plugin_specific);
    return ctx->registry.nParams * sizeof(float);
}

void aap_airwindows_get_state(aap_state_extension_t* ext, AndroidAudioPlugin* plugin, aap_state_t* state) {
    auto ctx = static_cast<AAPAirwindowsPluginContext*>(plugin->plugin_specific);
    auto size = aap_airwindows_get_state_size(ext, plugin);
    if (state->data_size < size || (size && !state->data)) {
        state->data_size = 0;
        return;
    }
    for (int32_t i = 0; i < ctx->registry.nParams; ++i) {
        float value = ctx->instance->getParameter(i);
        memcpy(static_cast<uint8_t*>(state->data) + i * sizeof(float), &value, sizeof(value));
    }
    state->data_size = size;
}

void aap_airwindows_set_state(aap_state_extension_t* ext, AndroidAudioPlugin* plugin, aap_state_t* state) {
    auto ctx = static_cast<AAPAirwindowsPluginContext*>(plugin->plugin_specific);
    auto size = aap_airwindows_get_state_size(ext, plugin);
    if (state->data_size != size || (size && !state->data))
        return;
    for (int32_t i = 0; i < ctx->registry.nParams; ++i) {
        float value;
        memcpy(&value, static_cast<uint8_t*>(state->data) + i * sizeof(float), sizeof(value));
        if (!std::isfinite(value) || value < 0 || value > 1)
            return;
    }
    for (int32_t i = 0; i < ctx->registry.nParams; ++i) {
        float value;
        memcpy(&value, static_cast<uint8_t*>(state->data) + i * sizeof(float), sizeof(value));
        ctx->instance->setParameter(i, value);
    }
}

aap_state_extension_t state_ext{
    nullptr,
    aap_airwindows_get_state_size,
    aap_airwindows_get_state,
    aap_airwindows_set_state
};

aap_offline_rendering_result_t aap_airwindows_set_offline_mode(aap_offline_rendering_extension_t*, AndroidAudioPlugin*, aap_offline_rendering_mode_t) {
    return AAP_OFFLINE_RENDERING_RESULT_OK;
}

bool aap_airwindows_is_realtime_processing_required(aap_offline_rendering_extension_t*, AndroidAudioPlugin*) {
    return false;
}

aap_offline_rendering_extension_t offline_rendering_ext{
    nullptr,
    aap_airwindows_set_offline_mode,
    aap_airwindows_is_realtime_processing_required
};

//----

void aap_airwindows_prepare(
        struct AndroidAudioPlugin *plugin,
        int sampleRate,
        aap_buffer_t* audioBuffer) {
    auto ctx = (AAPAirwindowsPluginContext *) plugin->plugin_specific;
    ctx->instance->setSampleRate((float) sampleRate);
}

void aap_airwindows_activate(struct AndroidAudioPlugin *plugin) {
    auto ctx = (AAPAirwindowsPluginContext *) plugin->plugin_specific;
    ctx->active = true;
}

void aap_airwindows_deactivate(struct AndroidAudioPlugin *plugin) {
    auto ctx = (AAPAirwindowsPluginContext *) plugin->plugin_specific;
    ctx->active = false;
}

void aap_airwindows_process(
        struct AndroidAudioPlugin *plugin,
        aap_buffer_t* audioBuffer,
        int32_t frameCount,
        int64_t timeoutInNanoseconds) {
    auto ctx = (AAPAirwindowsPluginContext *) plugin->plugin_specific;
    auto instance = ctx->instance.get();
    auto info = plugin->get_plugin_info(plugin);
    size_t nPorts = info.get_port_count(&info);
    std::vector<float*>& inputs = ctx->audioInputs;
    std::vector<float*>& outputs = ctx->audioOutputs;
    inputs.clear();
    outputs.clear();
    for (int i = 0; i < nPorts; i++) {
        auto port = info.get_port(&info, i);
        switch (port.content_type(&port)) {
            case AAP_CONTENT_TYPE_AUDIO: {
                auto buf = (float *) audioBuffer->get_buffer(audioBuffer, i);
                if (port.direction(&port) == AAP_PORT_DIRECTION_INPUT) {
                    inputs.emplace_back(buf);
                } else {
                    outputs.emplace_back(buf);
                }
                break;
            }
            case AAP_CONTENT_TYPE_MIDI2: {
                auto mbh = (AAPMidiBufferHeader *) audioBuffer->get_buffer(audioBuffer, i);
                if (port.direction(&port) == AAP_PORT_DIRECTION_INPUT) {

                    CMIDI2_UMP_SEQUENCE_FOREACH((uint8_t*) mbh + sizeof(AAPMidiBufferHeader), mbh->length, iter) {
                        auto ump = (cmidi2_ump*) iter;
                        switch (cmidi2_ump_get_message_type(ump)) {
                            case CMIDI2_MESSAGE_TYPE_MIDI_2_CHANNEL: {
                                switch (cmidi2_ump_get_status_code(ump)) {
                                    case CMIDI2_STATUS_NRPN: {
                                        auto index = cmidi2_ump_get_midi2_nrpn_msb(ump) * 0x100 + cmidi2_ump_get_midi2_nrpn_lsb(ump);
                                        auto data = cmidi2_ump_get_midi2_nrpn_data(ump);
                                        instance->setParameter(index, static_cast<float>(data / (double) UINT32_MAX));
                                        break;
                                    }
                                }
                                break;
                            }
                            case CMIDI2_MESSAGE_TYPE_SYSEX8_MDS: {
                                // FIXME: verify if it is indeed AAP param sysex8

                                uint8_t group{}, channel{}, key{}, extra{};
                                uint16_t index{};
                                uint32_t normalizedValue{};
                                aapReadMidi2ParameterSysex8(&group, &channel, &key, &extra,
                                                            &index, &normalizedValue,
                                                            ump[0], ump[1], ump[2], ump[3]);
                                instance->setParameter(index, static_cast<float>(aapParameterUint32ToNormalized(normalizedValue)));
                            }
                        }
                    }
                }
                break;
            }
            case AAP_CONTENT_TYPE_UNDEFINED:
                break;
        }
    }
    instance->processReplacing(inputs.data(), outputs.data(), frameCount);
}

void* aap_airwindows_get_extension(
        struct AndroidAudioPlugin *plugin,
        const char *uri) {
    if (strcmp(uri, AAP_PARAMETERS_EXTENSION_URI) == 0) {
        return &params_ext;
    }
    if (strcmp(uri, AAP_STATE_EXTENSION_URI) == 0) {
        return &state_ext;
    }
    if (strcmp(uri, AAP_OFFLINE_RENDERING_EXTENSION_URI) == 0) {
        return &offline_rendering_ext;
    }
    return nullptr;
}

aap_plugin_info_t aap_airwindows_get_plugin_info(
        struct AndroidAudioPlugin* plugin) {
    auto ctx = (AAPAirwindowsPluginContext *) plugin->plugin_specific;
    auto hostExt = (aap_host_plugin_info_extension_t*) ctx->host->get_extension(ctx->host, AAP_PLUGIN_INFO_EXTENSION_URI);
    return hostExt->get(hostExt, ctx->host, ctx->pluginUniqueID.c_str());
}

//----

AndroidAudioPlugin *aap_airwindows_plugin_new(
        AndroidAudioPluginFactory *pluginFactory,
        const char *pluginUniqueID,
        AndroidAudioPluginHost *host) {
    const char* urnPrefix = "urn:airwindows:";
    if (!pluginUniqueID || strncmp(pluginUniqueID, urnPrefix, strlen(urnPrefix)) != 0)
        return nullptr;
    const char* urnPart = pluginUniqueID + strlen(urnPrefix);
    auto nameEnd = strchr(urnPart, ':');
    if (!nameEnd || nameEnd == urnPart)
        return nullptr;

    auto entry = AirwinRegistry::nameToIndex.find(std::string(urnPart, nameEnd));
    if (entry == AirwinRegistry::nameToIndex.end())
        return nullptr;
    auto& reg = AirwinRegistry::registry[entry->second];

    auto ctx = new AAPAirwindowsPluginContext(pluginFactory, pluginUniqueID, host, reg);
    auto ret = new AndroidAudioPlugin {
            ctx,
            aap_airwindows_prepare,
            aap_airwindows_activate,
            aap_airwindows_process,
            aap_airwindows_deactivate,
            aap_airwindows_get_extension,
            aap_airwindows_get_plugin_info,
    };
    return ret;
}

void aap_airwindows_plugin_delete(AndroidAudioPluginFactory *, AndroidAudioPlugin *plugin) {
    auto l = (AAPAirwindowsPluginContext *) plugin->plugin_specific;
    delete l;
    delete plugin;
}

AndroidAudioPluginFactory aap_factory{
    aap_airwindows_plugin_new,
    aap_airwindows_plugin_delete,
    nullptr
};

AndroidAudioPluginFactory *GetAndroidAudioPluginFactory() { return &aap_factory; }
