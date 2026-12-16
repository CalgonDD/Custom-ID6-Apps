package main

import (
	"bytes"
	"context"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"net"
	"net/netip"
	"regexp"
	"sort"
	"strings"
	"sync"
	"syscall"
	"time"
)

type endpoint struct {
	Gateway string
	Head    string
	Local   string
}

func usableIP(text string) (netip.Addr, error) {
	ip, err := netip.ParseAddr(text)
	if err != nil || !ip.Is4() || !ip.IsLinkLocalUnicast() {
		return netip.Addr{}, errors.New("use an ENET IPv4 address in 169.254.x.x")
	}
	b := ip.As4()
	if b[2] == 0 || b[2] == 255 {
		return netip.Addr{}, errors.New("use a usable ENET link-local address")
	}
	return ip, nil
}

var linkLocalNet = netip.MustParsePrefix("169.254.0.0/16")

// carAddr accepts an address the car can have: 169.254.x.x on a cable, or a private one when a Wi-Fi ENET adapter
// runs its own network (issue 66: 192.168.16.x). Never a public address.
func carAddr(text string) (netip.Addr, error) {
	if ip, err := netip.ParseAddr(text); err == nil && ip.Is4() && ip.IsPrivate() {
		return ip, nil
	}
	ip, err := usableIP(text)
	if err != nil {
		return netip.Addr{}, errors.New("use the car's ENET IPv4 address: 169.254.x.x, or the private address a Wi-Fi ENET adapter gives it")
	}
	return ip, nil
}

// enetLink is this device's side of a network the car can be on. ip is empty when no adapter was looked up.
type enetLink struct {
	ip  netip.Addr
	net netip.Prefix
}

// has reports whether ip can be another device on the link.
func (l enetLink) has(ip netip.Addr) bool {
	if l.net == linkLocalNet {
		_, err := usableIP(ip.String())
		return err == nil && ip != l.ip
	}
	return l.net.Contains(ip) && ip != l.ip && ip != l.net.Masked().Addr() && ip != l.broadcast()
}

func (l enetLink) broadcast() netip.Addr {
	b := l.net.Addr().As4()
	binary.BigEndian.PutUint32(b[:], binary.BigEndian.Uint32(b[:])|uint32(uint64(1)<<(32-l.net.Bits())-1))
	return netip.AddrFrom4(b)
}

// enetLinks lists the networks this device is on that a car can be on too: 169.254 ones, and private ones.
func enetLinks() (cable, private []enetLink, err error) {
	addrs, err := localAddrs()
	if err != nil {
		return nil, nil, err
	}
	seen := map[netip.Addr]bool{}
	for _, addr := range addrs {
		prefix, e := netip.ParsePrefix(addr.String())
		if e != nil {
			continue
		}
		ip, e := carAddr(prefix.Addr().String())
		if e != nil || seen[ip] {
			continue
		}
		seen[ip] = true
		if ip.IsLinkLocalUnicast() {
			cable = append(cable, enetLink{ip, linkLocalNet})
		} else {
			private = append(private, enetLink{ip, prefix})
		}
	}
	return cable, private, nil
}

// linkTo finds the link host is on. A private address counts only on a network this device is itself on, so nothing
// for the car is ever routed further.
func linkTo(host string) (enetLink, error) {
	ip, err := carAddr(host)
	if err != nil {
		return enetLink{}, err
	}
	if ip.IsLinkLocalUnicast() {
		return enetLink{net: linkLocalNet}, nil
	}
	_, private, err := enetLinks()
	if err != nil {
		return enetLink{}, err
	}
	for _, l := range private {
		if l.has(ip) {
			return l, nil
		}
	}
	return enetLink{}, errors.New(host + " is not on a network this device is connected to; check the ENET cable or join the Wi-Fi adapter's network")
}

// localAddrs lists this machine's addresses; the Android app sets it, as Android refuses the interface list to apps.
var localAddrs = net.InterfaceAddrs

// socketControl, when set, runs on every car socket before it connects. The Android app sets it to tie the socket
// to the car link (cable or Wi-Fi adapter): Go makes its own sockets, so Android's per-app network choice doesn't
// reach them.
var socketControl func(fd uintptr) error

func carSocket(fd uintptr) error {
	if socketControl == nil {
		return nil
	}
	return socketControl(fd)
}

func discover() ([]endpoint, error) {
	cable, private, err := enetLinks()
	if err != nil {
		return nil, err
	}
	results := discoverOn(cable)
	if len(results) == 0 {
		// Issue 66: a Wi-Fi ENET adapter can have its own range. Only a car answers this broadcast, so asking on
		// home Wi-Fi too finds nothing there.
		results = discoverOn(private)
	}
	if len(results) == 0 {
		if len(cable) == 0 {
			return nil, errors.New("no 169.254.x.x network adapter found, and no car answered on this device's other networks; check the ENET cable or join the Wi-Fi ENET adapter's network")
		}
		return nil, errors.New("no ENET gateway replied; use manual IPs or check your cable or Wi-Fi adapter, ignition and firewall")
	}
	return results, nil
}

func discoverOn(links []enetLink) []endpoint {
	var wg sync.WaitGroup
	var lock sync.Mutex
	var results []endpoint
	for _, link := range links {
		wg.Go(func() {
			local := link.ip.String()
			gateways, heads := broadcast(link)
			for _, gateway := range gateways {
				head := headIP(local, gateway)
				if head == "" && len(gateways) == 1 && len(heads) == 1 {
					head = heads[0]
				}
				lock.Lock()
				results = append(results, endpoint{gateway, head, local})
				lock.Unlock()
			}
		})
	}
	wg.Wait()
	sort.Slice(results, func(i, j int) bool {
		if results[i].Gateway == results[j].Gateway {
			return results[i].Local < results[j].Local
		}
		return results[i].Gateway < results[j].Gateway
	})
	return results
}

var addressTag = regexp.MustCompile(`DIAGADR(10|62|63)`)

func broadcast(link enetLink) (gateways, heads []string) {
	lc := net.ListenConfig{Control: func(_, _ string, c syscall.RawConn) error {
		var err error
		if e := c.Control(func(fd uintptr) {
			if err = carSocket(fd); err == nil {
				err = enableBroadcast(fd)
			}
		}); e != nil {
			return e
		}
		return err
	}}
	conn, err := lc.ListenPacket(context.Background(), "udp4", link.ip.String()+":0")
	if err != nil {
		return
	}
	defer conn.Close()
	_ = conn.SetDeadline(time.Now().Add(1800 * time.Millisecond))
	dest := &net.UDPAddr{IP: link.broadcast().AsSlice(), Port: 6811}
	if _, err := conn.WriteTo([]byte{0, 0, 0, 0, 0, 0x11}, dest); err != nil {
		return
	}
	seen := map[string]bool{}
	buf := make([]byte, 4096)
	for {
		n, remote, err := conn.ReadFrom(buf)
		if err != nil {
			break
		}
		if n < 6 || buf[4] != 0 || buf[5] != 0x11 {
			continue
		}
		ip := remote.(*net.UDPAddr).AddrPort().Addr().Unmap()
		if !link.has(ip) {
			continue
		}
		tag := addressTag.FindSubmatch(buf[6:n])
		if len(tag) != 2 || seen[ip.String()] {
			continue
		}
		seen[ip.String()] = true
		if string(tag[1]) == "10" {
			gateways = append(gateways, ip.String())
		} else {
			heads = append(heads, ip.String())
		}
	}
	return
}

func enetDial(local, host, port string, limit time.Duration) (net.Conn, error) {
	link, err := linkTo(host)
	if err != nil {
		return nil, err
	}
	sameLink := func(text string) error {
		ip, err := carAddr(text)
		if err != nil {
			return err
		}
		if ip != link.ip && !link.has(ip) {
			return errors.New(host + " and this device's address " + text + " are on different networks; choose Find car again or correct the IP")
		}
		return nil
	}
	d := net.Dialer{Timeout: limit, Control: func(_, _ string, c syscall.RawConn) error {
		var err error
		if e := c.Control(func(fd uintptr) { err = carSocket(fd) }); e != nil {
			return e
		}
		return err
	}}
	if local != "" {
		if err := sameLink(local); err != nil {
			return nil, err
		}
		d.LocalAddr = &net.TCPAddr{IP: net.ParseIP(local)}
	}
	c, err := d.Dial("tcp4", net.JoinHostPort(host, port))
	if err != nil {
		return nil, err
	}
	// Limit legacy SSH and diagnostic operations to a directly attached ENET link.
	if err := sameLink(c.LocalAddr().(*net.TCPAddr).IP.String()); err != nil {
		c.Close()
		return nil, err
	}
	return c, nil
}

func readDID(local, gateway string, did uint16) ([]byte, error) {
	conn, err := enetDial(local, gateway, "6801", 2*time.Second)
	if err != nil {
		return nil, err
	}
	defer conn.Close()
	_ = conn.SetDeadline(time.Now().Add(2500 * time.Millisecond))
	hi, lo := byte(did>>8), byte(did)
	if _, err = conn.Write([]byte{0, 0, 0, 5, 0, 1, 0xf4, 0x63, 0x22, hi, lo}); err != nil {
		return nil, err
	}
	var header [6]byte
	for i := 0; i < 32; i++ {
		if _, err = io.ReadFull(conn, header[:]); err != nil {
			return nil, err
		}
		n := binary.BigEndian.Uint32(header[:4])
		if n > 4096 {
			return nil, errors.New("oversized ENET identification response")
		}
		body := make([]byte, n)
		if _, err = io.ReadFull(conn, body); err != nil {
			return nil, err
		}
		switch binary.BigEndian.Uint16(header[4:]) {
		case 0x12:
			if _, err = conn.Write([]byte{0, 0, 0, 2, 0, 0x13, 0, 0xf4}); err != nil {
				return nil, err
			}
		case 1:
			if bytes.HasPrefix(body, []byte{0x63, 0xf4, 0x62, hi, lo}) {
				return body[5:], nil
			}
			if len(body) == 5 && bytes.HasPrefix(body, []byte{0x63, 0xf4, 0x7f, 0x22}) && body[4] != 0x78 {
				return nil, fmt.Errorf("DME gateway did not return head unit identification (NRC %02X)", body[4])
			}
		}
	}
	return nil, errors.New("no matching head unit identification response")
}

func headIP(local, gateway string) string {
	value, err := readDID(local, gateway, 0x172a)
	if err != nil {
		return ""
	}
	result := strings.Trim(string(value), "\x00 \r\n")
	if len(value) == 4 {
		result = net.IP(value).String()
	}
	// An adapter that translates addresses: the car then reports its own 169.254 address, which is not the one to use
	// from this side, so it doesn't count.
	link, err := linkTo(gateway)
	if err != nil {
		return ""
	}
	if ip, e := netip.ParseAddr(result); e == nil && link.has(ip) && ip.String() != gateway && ip.String() != local {
		return ip.String()
	}
	return ""
}

func checkGateway(local, gateway string) (string, error) {
	if head := headIP(local, gateway); head != "" {
		return head, nil
	}
	// Some units do not answer the head-unit-IP DID. Still require the
	// diagnostic TCP endpoint that the installed workers will use.
	conn, err := enetDial(local, gateway, "6801", 2*time.Second)
	if err != nil {
		return "", err
	}
	_ = conn.Close()
	return "", nil
}
