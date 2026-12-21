package main

import (
	"errors"
	"net"
	"net/netip"
	"slices"
	"sync"
	"testing"
	"time"
)

// carPorts answers Find car's connections: "host:port" to what that port says first. The gateways answer the search.
func carPorts(t *testing.T, gateways []string, open map[string]string) *[]string {
	t.Helper()
	oldDial, oldAsk := dialCar, askCar
	t.Cleanup(func() { dialCar, askCar = oldDial, oldAsk })
	askCar = func(enetLink) (_, _, _ []string) { return gateways, nil, nil }
	var lock sync.Mutex
	tried := new([]string)
	dialCar = func(_, host, port string, _ time.Duration) (net.Conn, error) {
		lock.Lock()
		defer lock.Unlock()
		*tried = append(*tried, host+":"+port)
		says, ok := open[host+":"+port]
		if !ok {
			return nil, errors.New("refused")
		}
		ours, theirs := net.Pipe()
		go func() { _, _ = theirs.Write([]byte(says)); theirs.Close() }()
		return ours, nil
	}
	return tried
}

const carSSH, homeSSH = "SSH-2.0-OpenSSH_5.2\r\n", "SSH-2.0-OpenSSH_9.6\r\n"

// No car has ever told Find car its head unit address (0 of 166 saved results), so its SSH port is tried.
func TestFindCarFindsTheHeadUnitBySSH(t *testing.T) {
	for _, c := range []struct {
		name, on string
		gateways []string
		open     map[string]string
		want     []endpoint
	}{
		{"cable", "169.254.1.2/16", []string{"169.254.78.76"}, map[string]string{"169.254.199.119:22": carSSH},
			[]endpoint{{"169.254.78.76", "169.254.199.119", "169.254.1.2", false}}},
		{"cable, SSH still locked", "169.254.1.2/16", []string{"169.254.78.76"}, nil,
			[]endpoint{{"169.254.78.76", "", "169.254.1.2", true}}},
		{"cable, no gateway", "169.254.1.2/16", nil, map[string]string{"169.254.199.119:22": carSSH},
			[]endpoint{{"", "169.254.199.119", "169.254.1.2", false}}},
		{"tethering: the J5 has port 6801 too, the main processor hasn't", "10.202.56.5/24", nil,
			map[string]string{"10.202.56.20:22": carSSH, "10.202.56.20:6801": "", "10.202.56.116:22": carSSH},
			[]endpoint{{"", "10.202.56.116", "10.202.56.5", false}}},
		{"home network without a car", "192.168.1.5/24", nil, map[string]string{"192.168.1.9:22": homeSSH}, nil},
		{"the gateway answered, so any SSH there is the car's", "192.168.16.50/24", []string{"192.168.16.100"},
			map[string]string{"192.168.16.101:22": homeSSH},
			[]endpoint{{"192.168.16.100", "192.168.16.101", "192.168.16.50", false}}},
	} {
		onNetworks(t, c.on)
		carPorts(t, c.gateways, c.open)
		got, err := discover()
		if !slices.Equal(got, c.want) || (err == nil) != (c.want != nil) {
			t.Errorf("%s: got %v, %v; want %v", c.name, got, err, c.want)
		}
	}
}

func TestBigNetworksAreNotScanned(t *testing.T) {
	tried := carPorts(t, nil, nil)
	if head := sshHead(enetLink{netip.MustParseAddr("10.0.0.5"), netip.MustParsePrefix("10.0.0.0/8")}, nil, true); head != "" || len(*tried) != 0 {
		t.Fatal(head, len(*tried))
	}
}

// Someone who knows the head unit address from their SSH tool can connect and install when Find car found no gateway.
func TestGatewayAddressIsOptional(t *testing.T) {
	in, code := buildVehicleInput(actionInput{Head: "10.202.56.116"})
	if code != "" || in.Head != "10.202.56.116" {
		t.Fatal(code)
	}
	if _, code := buildVehicleInput(actionInput{Gateway: "169.254.78.76"}); code != "err_need_ips" {
		t.Fatal("no head unit address: " + code)
	}
	fixture := compatibilityFixture{app: []byte("n18 app"), core: []byte("n18 core"), display: "- resolution: x=1280, y=480\n"}
	fixture.identifyOnly = identifyOnly{"NBTevo_N18092I", t}
	defer func(saved frameworkPair) { profiles["NBTevo_N18092I"] = saved }(profiles["NBTevo_N18092I"])
	profiles["NBTevo_N18092I"] = frameworkPair{digest(fixture.app), digest(fixture.core)}
	in.Version, in.DisplayResolution = "NBTevo_N18092I", "1280x480"
	if got := inspect(fixture, in, func(_, _ string) (string, error) { return "", errors.New("asked an empty gateway") }); !got.Ready {
		t.Fatal(got.Result)
	}
	// On the phone's or an adapter's network the gateway can name the J5's address; uname tells the two apart.
	in.Gateway = "10.202.56.30"
	if got := inspect(fixture, in, func(_, _ string) (string, error) { return "10.202.56.20", nil }); !got.Ready {
		t.Fatal(got.Result)
	}
}
