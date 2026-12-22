// Every subscription to iDrive's car data goes through here: like updateModel(), it makes the caller wait for iDrive's
// main thread, so the freeze rescue has to watch it. 2026-12-21: MBoost subscribing to sensors.fuel straight on its
// first open froze iDrive until it restarted. tests/test_plugin_xml.py keeps the apps from calling iDrive directly.
#ifndef CDS_SUBSCRIBE_H
#define CDS_SUBSCRIBE_H
template <typename Page, typename Handler>
static inline void cds_subscribe(Page* instance, const char* app, bmw::BasicString<char>& property, const Handler& handler) {
    char event[80];
    snprintf(event, sizeof event, "cds_subscribe %s", property.raw());   // the last line of a pull if iDrive hangs here
    trace_event(app, event);
#ifdef HMI_RESCUE_H
    rescue_write_begin();
#endif
    instance->cdsAddPropertyChangedEventHandler(property, 0, handler);
#ifdef HMI_RESCUE_H
    rescue_write_end();
#endif
}
#endif
