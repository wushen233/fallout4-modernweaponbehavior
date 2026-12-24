#include "FusionBridge.h"

extern "C" __declspec(dllexport) bool MWB_BindFusionHUD_v1(const mwbui::HostV1* api)
{
    if (!api || api->size != sizeof(*api) || !api->active || !api->weapon || !api->check ||
        !api->open || !api->poll || !api->close)
        return false;
    const mwbui::HostV1* expected = nullptr;
    return mwbui::host.compare_exchange_strong(expected, api) || expected == api;
}

extern "C" __declspec(dllexport) bool MWB_BindFusionHUD_v2(const mwbui::HostV2* api)
{
    if (!api || api->size != sizeof(*api) || !api->active || !api->weapon || !api->check ||
        !api->open || !api->poll || !api->close || !api->update)
        return false;
    const mwbui::HostV1* expected = nullptr;
    return mwbui::host.compare_exchange_strong(expected, api) || expected == api;
}
