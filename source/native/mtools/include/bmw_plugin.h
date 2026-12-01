// Declarations of the parts of BMW's private HMI plugin framework (libAppFramework.A.so /
// libCoreFramework.A.so, NBT Evo ID6) that MTools calls. The method bodies live in the car's libraries;
// only data layouts and vtable order are declared here. Layout facts (PluginApp is 352 bytes, Parcel 20,
// Message 80, BasicString one pointer, the 34-slot vtable order) follow the reverse-engineering published
// by earlier projects; every symbol used was checked against the car's
// own libAppFramework.A.so (sha256 085b7f2a...).
#ifndef MTOOLS_BMW_PLUGIN_H
#define MTOOLS_BMW_PLUGIN_H

#include <stdint.h>
#include <string>

namespace bmw {

class IDispatcher;
class Bundle;
class Runnable;
template <class K, class V> class Map;
class Variant;
namespace ResourceType { enum ResourceTypes { RESOURCE_TYPE_DUMMY = 0 }; }

template <class T>
class BasicString {
    T* m_data;
public:
    BasicString(const T* s);
    BasicString(const BasicString& other);
    ~BasicString();
    // The characters (NUL-terminated); used to read the UTF-16 car-data values (full-screen, 2026-11-27), as
    // native/sdk/bmw_list.h does.
    const T* raw() const { return m_data; }
private:
    BasicString& operator=(const BasicString&);
};

struct RHMIInterfaceVersion { unsigned int value; };

// The real constructor fills all 20 bytes, including a vptr at +12, so nothing virtual is declared here.
class Parcel {
    unsigned int raw_[5];
public:
    Parcel();
    ~Parcel();
    bool readBool(bool& value) const;
    bool readUInt32(unsigned int& value) const;
    void writeUInt32(unsigned int value);
private:
    Parcel(const Parcel&);
    Parcel& operator=(const Parcel&);
};

class Message {
    union {
        uint64_t align_;
        unsigned char storage_[80];
    } opaque_;
public:
    Message(unsigned int id, const Parcel& data);
    Message(const Message& other);
    ~Message();
private:
    Message& operator=(const Message&);
};

// A delegate is {object, static thunk}; the framework calls exec(object, argument).
template <class R, class A1 = void, class A2 = void, class A3 = void, class A4 = void>
class Delegate {
public:
    void* m_obj;
    R (*m_exec)(void*, A1);
    template <class C, R (C::*M)(A1)>
    static R execImpl(void* self, A1 a) { return (static_cast<C*>(self)->*M)(a); }
};

class PluginApp {
    char reserved_[352 - 4];   // the compiler's vptr occupies the first 4 bytes
public:
    PluginApp(IDispatcher& dispatcher, BasicString<char> name, unsigned int major, unsigned int minor,
              RHMIInterfaceVersion rhmi, const Bundle& config, const Bundle& resources);

    void updateModel(unsigned int model, bool value);
    void updateModel(unsigned int model, const BasicString<char>& text);
    void addHandler(unsigned int action, const Delegate<bool, const Parcel&>& handler);
    void addHandler(unsigned int state, unsigned int event, const Delegate<bool, const Parcel&>& handler);
    // Car data (CDS) change notifications (full-screen step-aside rules, 2026-11-27): the same declaration as
    // native/sdk/bmw_list.h (exported by NBTevo_V20153I's libAppFramework; used by MTemps, MBoost, MLaunch...).
    void cdsAddPropertyChangedEventHandler(BasicString<char>& property, unsigned int id,
                                           const Delegate<bool, const BasicString<unsigned short>&>& handler);

    // Primary vtable, in slot order. Only the order and parameter types matter.
    virtual ~PluginApp();
    virtual bool start();
    virtual bool stop();
    virtual bool activate();
    virtual bool deactivate();
    virtual bool init();
    virtual bool finalize();
    virtual void post(const Message& message);
    virtual void post(const Message& message, unsigned int delayMs);
    virtual void post(Runnable* runnable);
    virtual void post(Runnable* runnable, unsigned int delayMs);
    virtual bool getName() const;
    virtual bool getResourceFile(ResourceType::ResourceTypes type) const;
    virtual bool getVersion(unsigned int&, unsigned int&, unsigned int&) const;
    virtual bool getRhmiVersion(RHMIInterfaceVersion&) const;
    virtual bool invokeCommand(unsigned int, const Parcel&);
    virtual bool updateModel(unsigned int, const Parcel&, unsigned char);
    virtual bool handleEvent(unsigned int, unsigned int, const Parcel&);
    virtual bool invokeDataUpdate(unsigned int key, const Parcel& data);
    virtual bool requestDataValue(unsigned int);
    virtual bool onError(unsigned int, const BasicString<char>&);
    virtual bool onInit();
    virtual bool onFinalize();
    virtual bool getCapabilities(const std::string&);
    virtual bool onCheckAppAvailable();
    virtual bool handleMessage(const Message&);
    virtual bool invokeCommandWithMap(unsigned int, const Map<unsigned int, Variant>&);
    virtual bool updateModelWithMap(unsigned int, const Map<unsigned int, Variant>&);
    virtual bool handleEventWithMap(unsigned int, unsigned int, const Map<unsigned int, Variant>&);
    virtual bool invokeCDSUpdate(BasicString<char>&, BasicString<unsigned short>&);
    virtual bool invokeVoiceStateChanged(unsigned short);
    virtual bool invokeAppManagerUpdate(const BasicString<char>&);
    virtual bool invokeSdsEvent(unsigned int, const Map<unsigned int, Variant>&);
};

}  // namespace bmw

// The HMI looks up this exported descriptor when it loads the plugin.
struct PluginAppInfo {
    unsigned abiVersion;
    const char* name;
    const char* vendor;
    unsigned interfaceVersion;
    bmw::PluginApp* (*create)(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&);
    void (*destroy)(bmw::PluginApp*);
};

// A size mismatch here means this header no longer matches the framework the plugin runs against.
typedef char mtools_check_info_size[(sizeof(PluginAppInfo) == 24) ? 1 : -1];
typedef char mtools_check_app_size[(sizeof(bmw::PluginApp) == 352) ? 1 : -1];
typedef char mtools_check_string_size[(sizeof(bmw::BasicString<char>) == 4) ? 1 : -1];
typedef char mtools_check_parcel_size[(sizeof(bmw::Parcel) == 20) ? 1 : -1];
typedef char mtools_check_message_size[(sizeof(bmw::Message) == 80) ? 1 : -1];

template <class App>
static bmw::PluginApp* mtools_create(bmw::IDispatcher& dispatcher, const char* name,
                                     const bmw::Bundle& config, const bmw::Bundle& resources) {
    bmw::RHMIInterfaceVersion version = {1};
    return new App(dispatcher, bmw::BasicString<char>(name), 1u, 0u, version, config, resources);
}

static inline void mtools_destroy(bmw::PluginApp* app) { delete app; }

#endif
