#ifndef PLUGIN_FACTORY_H
#define PLUGIN_FACTORY_H

#include "bmw_list.h"

struct PluginAppInfo {
    unsigned abiVersion;
    const char* name;
    const char* vendor;
    unsigned interfaceVersion;
    bmw::PluginApp* (*create)(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&);
    void (*destroy)(bmw::PluginApp*);
};

#if defined(__arm__)
typedef char plugin_descriptor_size[(sizeof(PluginAppInfo)==24) ? 1 : -1];
typedef char plugin_base_size[(sizeof(bmw::PluginApp)==352) ? 1 : -1];
typedef char plugin_string_size[(sizeof(bmw::BasicString<char>)==4) ? 1 : -1];
#endif

template <class App>
static bmw::PluginApp* create_app(bmw::IDispatcher& dispatcher, const char* name,
                                  const bmw::Bundle& config, const bmw::Bundle& resources) {
    bmw::RHMIInterfaceVersion version = {1};
    return new App(dispatcher, bmw::BasicString<char>(name), 1u, 0u, version, config, resources);
}

static inline void destroy_app(bmw::PluginApp* app) { delete app; }

// A page event's bool (handler types 1 focus / 11 visibility). M Apps (src/mapps.cpp) hands the one page's events to
// the active app itself, so there it can be one the plugin made (mapps_read_bool); everywhere else it is the HMI's.
// An app's own tile ring (MLaunch, MStrobe): in M Apps only while the knob is off the left strip (its own ring).
#ifdef MAPPS_SUB
#define PAGE_BOOL(e, v) mapps_read_bool(e, v)
#define TILE_RING(k, knob) ((k) == (knob) && mapps_ring() < 0)
#define MAPPS_RING_SAVE() (g_mapps_ring_saved = g_mapps_ring)   // around MStrobe's pattern page
#define MAPPS_RING_SET(to) (g_mapps_ring = (to))
#define MAPPS_PROPS_SEQ() mapps_props_seq()   // changes each time M Apps sets every app's buttons (MStrobe re-applies)
#else
#define PAGE_BOOL(e, v) (e).readBool(v)
#define TILE_RING(k, knob) ((k) == (knob))
#define MAPPS_RING_SAVE() ((void)0)
#define MAPPS_RING_SET(to) ((void)0)
#define MAPPS_PROPS_SEQ() 0u
#endif

#endif
