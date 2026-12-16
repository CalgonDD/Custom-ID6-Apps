//go:build android

package main

/*
#cgo LDFLAGS: -landroid
#include <stdlib.h>
#include <errno.h>
#include <android/multinetwork.h>

static int set_sock_network(long long handle, int fd) {
    return android_setsocknetwork((net_handle_t)handle, fd) == 0 ? 0 : errno;
}
*/
import "C"

import (
	"embed"
	"encoding/hex"
	"encoding/json"
	"net"
	"os"
	"strings"
	"sync"
	"syscall"
	"unsafe"
)

// The Android app (android/) loads this as libid6installer.so; bridge_android.c is its JNI side.

// The Android app carries no apps; it installs the ones it downloads (appfiles.go).
var embeddedPayload embed.FS

func init() { carriesApps, phoneDiagnosticsInDownloads = false, true }

var (
	androidHost = newQueueHost()
	androidApp  = &app{w: androidHost}
	addrsMu     sync.Mutex
	addrs       []net.Addr
)

//export ID6Init
func ID6Init(filesDir, keyHex *C.char) {
	dir := C.GoString(filesDir)
	// Settings, the action log and diagnostics all go in the app's own folder.
	_ = os.Setenv("HOME", dir)
	_ = os.Setenv("XDG_CONFIG_HOME", dir)
	if key, err := hex.DecodeString(C.GoString(keyHex)); err == nil && len(key) == 32 {
		protectPassword = func(p []byte) ([]byte, error) { return sealWithKey(key, p) }
		unprotectPassword = func(p []byte) ([]byte, error) { return openWithKey(key, p) }
	}
	localAddrs = func() ([]net.Addr, error) {
		addrsMu.Lock()
		defer addrsMu.Unlock()
		return append([]net.Addr(nil), addrs...), nil
	}
	androidApp.useStartupApps() // needs XDG_CONFIG_HOME: the downloaded apps live in <filesDir>/ID6AppInstaller/apps
}

// ID6SetLocalAddrs takes the car link's IPv4 addresses (USB Ethernet or Wi-Fi adapter) as address/prefix length,
// comma-separated (Android
// refuses apps the interface list).
//
//export ID6SetLocalAddrs
func ID6SetLocalAddrs(csv *C.char) {
	var list []net.Addr
	for _, text := range strings.Split(C.GoString(csv), ",") {
		if ip, n, err := net.ParseCIDR(strings.TrimSpace(text)); err == nil {
			list = append(list, &net.IPNet{IP: ip, Mask: n.Mask})
		}
	}
	addrsMu.Lock()
	addrs = list
	addrsMu.Unlock()
}

// ID6SetNetwork ties every car socket to the car link (Network.getNetworkHandle); 0 unties them.
//
//export ID6SetNetwork
func ID6SetNetwork(handle C.longlong) {
	if handle == 0 {
		socketControl = nil
		return
	}
	socketControl = func(fd uintptr) error {
		if e := C.set_sock_network(handle, C.int(fd)); e != 0 {
			return syscall.Errno(e)
		}
		return nil
	}
}

//export ID6Call
func ID6Call(name, argsJSON *C.char) *C.char {
	return C.CString(asciiJSON(callBinding(bindings(androidApp), C.GoString(name), C.GoString(argsJSON))))
}

// ID6NextEvent blocks until the next event.
//
//export ID6NextEvent
func ID6NextEvent() *C.char {
	out, _ := json.Marshal(androidHost.next())
	return C.CString(asciiJSON(string(out)))
}

//export ID6Free
func ID6Free(p *C.char) { C.free(unsafe.Pointer(p)) }

func main() {}
