// HOST TEST DOUBLE ONLY (tests/test_mtools_accent_plugin.cpp): the real mtools/include/bmw_plugin.h on top of the
// shared framework stand-in (native/tests/stubs/bmw_list.h). Never on the QNX include path.
#ifndef MTOOLS_HOST_BMW_PLUGIN_H
#define MTOOLS_HOST_BMW_PLUGIN_H
#include "bmw_list.h"
struct PluginAppInfo {
    unsigned abiVersion;
    const char* name;
    const char* vendor;
    unsigned interfaceVersion;
    bmw::PluginApp* (*create)(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&);
    void (*destroy)(bmw::PluginApp*);
};
template <class App>
static bmw::PluginApp* mtools_create(bmw::IDispatcher& d, const char* name, const bmw::Bundle& c, const bmw::Bundle& r) {
    bmw::RHMIInterfaceVersion v = {1};
    return new App(d, bmw::BasicString<char>(name), 1u, 0u, v, c, r);
}
static inline void mtools_destroy(bmw::PluginApp* app) { delete app; }
#endif
