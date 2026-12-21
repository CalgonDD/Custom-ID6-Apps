package main

import (
	"errors"
	"net"
	"net/netip"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// onNetworks gives this machine the listed addresses (CIDR) and stops every car socket before it sends anything;
// it returns how many sockets got that far.
func onNetworks(t *testing.T, cidrs ...string) *int {
	t.Helper()
	shortWaits(t)
	oldAddrs, oldControl, oldDial := localAddrs, socketControl, dialCar
	oldReady, oldWaiting, oldNoInternet := addressReady, waitingForAddress, noInternet
	t.Cleanup(func() {
		localAddrs, socketControl, dialCar = oldAddrs, oldControl, oldDial
		addressReady, waitingForAddress, noInternet = oldReady, oldWaiting, oldNoInternet
	})
	addressReady = func(netip.Addr) bool { return true }
	waitingForAddress = func() bool { return false }
	noInternet = func(netip.Addr) bool { return false }
	dialCar = func(_, _, _ string, _ time.Duration) (net.Conn, error) { return nil, errors.New("no car") }
	localAddrs = func() ([]net.Addr, error) {
		var list []net.Addr
		for _, c := range cidrs {
			ip, n, err := net.ParseCIDR(c)
			if err != nil {
				t.Fatal(err)
			}
			list = append(list, &net.IPNet{IP: ip, Mask: n.Mask})
		}
		return list, nil
	}
	sockets := new(int)
	socketControl = func(uintptr, netip.Addr) error { *sockets++; return errors.New("stop here") }
	return sockets
}

// Issue 66: a Wi-Fi ENET adapter can put the car on 192.168.16.x.
func TestDialLeavesOnlyOnANetworkThisDeviceIsOn(t *testing.T) {
	for _, c := range []struct {
		name, on, local, host string
		dials                 bool
	}{
		{"adapter's network", "192.168.16.50/24", "", "192.168.16.100", true},
		{"adapter's network, bound", "192.168.16.50/24", "192.168.16.50", "192.168.16.100", true},
		{"phone with Ethernet tethering on", "10.202.56.5/24", "10.202.56.5", "10.202.56.116", true},
		{"link-local as before", "192.168.1.5/24", "", "169.254.199.119", true},
		{"another private network", "192.168.1.5/24", "", "192.168.16.100", false},
		{"public address", "192.168.16.50/24", "", "8.8.8.8", false},
		{"public address on this device's own network", "25.25.86.174/8", "", "25.1.1.1", false},
		{"this device itself", "192.168.16.50/24", "", "192.168.16.50", false},
		{"the broadcast address", "192.168.16.50/24", "", "192.168.16.255", false},
		{"the network address", "192.168.16.50/24", "", "192.168.16.0", false},
		{"cable address to the adapter's network", "192.168.16.50/24", "169.254.1.2", "192.168.16.100", false},
		{"adapter's address to the cable", "192.168.16.50/24", "192.168.16.50", "169.254.199.119", false},
	} {
		sockets := onNetworks(t, c.on)
		_, err := enetDial(c.local, c.host, "22", time.Second)
		if err == nil || (*sockets == 1) != c.dials || strings.Contains(err.Error(), "stop here") != c.dials {
			t.Errorf("%s: %d sockets, %v", c.name, *sockets, err)
		}
	}
}

func TestFindCarTriesTheCableBeforeOtherNetworks(t *testing.T) {
	sockets := onNetworks(t, "169.254.1.2/16", "192.168.16.50/24", "25.25.86.174/8", "127.0.0.1/8")
	if _, err := discover(); err != errNoReply {
		t.Fatal(err)
	}
	if *sockets != 2 { // the cable, then the private network; never the public address or loopback
		t.Fatalf("%d sockets", *sockets)
	}
}

func TestCarLinkRange(t *testing.T) {
	link := enetLink{netip.MustParseAddr("192.168.16.50"), netip.MustParsePrefix("192.168.16.0/24")}
	if got := link.broadcast().String(); got != "192.168.16.255" {
		t.Fatal(got)
	}
	// An adapter that translates addresses: the car reports its own 169.254 address, which is no use on this side.
	if link.has(netip.MustParseAddr("169.254.199.119")) || !link.has(netip.MustParseAddr("192.168.16.101")) {
		t.Fatal("wrong range")
	}
	cable := enetLink{netip.MustParseAddr("169.254.1.2"), linkLocalNet}
	if got := cable.broadcast().String(); got != "169.254.255.255" {
		t.Fatal(got)
	}
}

// The car's own apps only know the 169.254 network: an adapter's address must never be saved for them. They find the
// gateway themselves when the saved address is empty (diagnostic_worker.h).
func TestInstallNeverSavesAnAdapterAddress(t *testing.T) {
	dir := t.TempDir()
	saved := func() string {
		got, err := os.ReadFile(filepath.Join(dir, "Plugins", "MBoost", "gateway-ip.txt"))
		if err != nil {
			t.Fatal(err)
		}
		return string(got)
	}
	for _, c := range []struct{ gateway, want string }{
		{"192.168.16.100", "\n"},
		{"", "\n"}, // Find car found no gateway; the head unit address was typed
		{"169.254.21.3", "169.254.21.3\n"},
		{"192.168.16.100", "169.254.21.3\n"}, // an address saved over the cable is kept
		{"169.254.199.99", "169.254.21.3\n"}, // the J5 co-processor is never the gateway (issue 66)
	} {
		if _, err := install(shellFixture{dir: dir}, c.gateway, panel{1280, 480}, false, appsNamed(t, "MBoost")); err != nil {
			t.Fatal(err)
		}
		if got := saved(); got != c.want {
			t.Fatalf("gateway %s saved as %q, want %q", c.gateway, got, c.want)
		}
	}
	if _, err := install(noCarCommands{t}, "8.8.8.8", panel{1280, 480}, false, appsNamed(t, "MBoost")); err == nil {
		t.Fatal("public gateway accepted")
	}
}

func TestHeadUnitAdviceFitsTheNetwork(t *testing.T) {
	err := errors.New("could not reach head unit SSH: i/o timeout")
	if hint := sshRetryHint(err, "192.168.16.101"); strings.Contains(hint, "169.254") {
		t.Fatal(hint)
	}
	if hint := sshRetryHint(err, "169.254.199.99"); !strings.Contains(hint, "169.254.199.119") {
		t.Fatal(hint)
	}
}
