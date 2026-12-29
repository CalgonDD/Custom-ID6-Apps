package main

import (
	"archive/zip"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"net"
	"net/http"
	"net/http/httptest"
	"net/url"
	"os"
	"path/filepath"
	"syscall"
	"testing"

	"golang.org/x/crypto/ssh"
)

func TestTheOutermostReasonWinsAndDetailsAddUp(t *testing.T) {
	err := fmt.Errorf("install: %w", because("", because("space", errors.New("full"), "free", "3"), "app", "MCodes"))
	code, details := problemOf(err)
	if code != "space" || details["free"] != "3" || details["app"] != "MCodes" || err.Error() != "install: full" {
		t.Fatal(code, details, err)
	}
	for want, err := range map[string]error{
		"dropped":   fmt.Errorf("mkdir: %w", io.EOF),
		"lost":      because("", fmt.Errorf("could not copy: %w", &ssh.ExitMissingError{}), "app", "MCodes"),
		"fullwhile": because("", errors.New("write: No space left on device"), "app", "MCodes"),
		"unknown":   errors.New("something new"),
	} {
		if code, _ := problemOf(err); code != want {
			t.Errorf("%v: %s, want %s", err, code, want)
		}
	}
}

// A step the car refused and undid is not "the connection dropped".
func TestOnlyALostConnectionIsCalledOne(t *testing.T) {
	if code := whenLost("removelost", &ssh.ExitError{}); code != "" {
		t.Fatal(code)
	}
	if code := whenLost("removelost", errLostCar); code != "removelost" {
		t.Fatal(code)
	}
}

func TestWhyTheCarCouldNotBeReached(t *testing.T) {
	// A refused connection as this system really reports it.
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	l.Close()
	_, refused := net.Dial("tcp", l.Addr().String())
	noAnswer := &net.OpError{Op: "dial", Err: os.ErrDeadlineExceeded}
	for _, c := range []struct {
		want string
		err  error
	}{
		{"locked", fmt.Errorf("could not reach head unit SSH: %w (4 tries over 9 s: nothing answered)", refused)},
		{"noreply", fmt.Errorf("could not reach head unit SSH: %w", noAnswer)},
		{"nolink", fmt.Errorf("could not reach head unit SSH: %w", because("nolink", errors.New("not on a network")))},
		{"badaddress", fmt.Errorf("could not reach head unit SSH: %w", because("badaddress", errors.New("8.8.8.8")))},
		{"slow", fmt.Errorf("ssh: handshake failed: %w", noAnswer)},
		{"slow", errors.New("ssh: handshake failed: EOF")},
		{"password", errors.New("ssh: handshake failed: ssh: unable to authenticate, attempted methods [none password], no supported methods remain")},
		{"unknown", errors.New("ssh: no common algorithm")},
	} {
		if code, _ := connectProblem(c.err); code != c.want {
			t.Errorf("%v: %s, want %s", c.err, code, c.want)
		}
	}
	// Go's own dial to an address no car has.
	_, _, _, err = sshConnectOnce(vehicleInput{Head: "8.8.8.8"})
	if code, _ := connectProblem(err); code != "badaddress" {
		t.Errorf("%v: %s", err, code)
	}
}

func TestWhyADownloadFailed(t *testing.T) {
	for _, status := range []struct {
		code int
		want string
	}{{403, "limit"}, {429, "limit"}, {404, "github"}, {503, "github"}} {
		s := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, _ *http.Request) { w.WriteHeader(status.code) }))
		_, err := get(s.Client(), s.URL, 10)
		s.Close()
		if got := packErrorCode(err); got != status.want {
			t.Errorf("%d: %s, want %s", status.code, got, status.want)
		}
	}
	cut := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, _ *http.Request) {
		w.Header().Set("Content-Length", "100")
		_, _ = w.Write([]byte("half"))
	}))
	defer cut.Close()
	_, err := get(cut.Client(), cut.URL, 1000)
	if got := packErrorCode(err); got != "cutoff" {
		t.Errorf("%v: %s", err, got)
	}
	_, missing := os.Create(filepath.Join(t.TempDir(), "no", "file"))
	for want, err := range map[string]error{
		"diskfull": &fs.PathError{Op: "write", Path: "x", Err: syscall.ENOSPC},
		"cantsave": missing,
		"timeout":  &url.Error{Op: "Get", URL: "x", Err: os.ErrDeadlineExceeded},
		"offline":  &url.Error{Op: "Get", URL: "x", Err: &net.DNSError{Err: "no such host", Name: "github.com"}},
	} {
		if got := packErrorCode(err); got != want {
			t.Errorf("%v: %s, want %s", err, got, want)
		}
	}
}

func TestTheReportIsOneZip(t *testing.T) {
	dir := filepath.Join(t.TempDir(), "report")
	_ = os.MkdirAll(filepath.Join(dir, "watchdog"), 0o755)
	_ = os.WriteFile(filepath.Join(dir, "watchdog", "a.txt"), []byte("log"), 0o644)
	name, err := zipFolder(dir)
	if err != nil {
		t.Fatal(err)
	}
	z, err := zip.OpenReader(name)
	if err != nil {
		t.Fatal(err)
	}
	defer z.Close()
	f, err := z.Open("watchdog/a.txt")
	if err != nil {
		t.Fatal(err)
	}
	if data, _ := io.ReadAll(f); string(data) != "log" {
		t.Fatalf("%q", data)
	}
	if _, err := os.Stat(dir); !os.IsNotExist(err) {
		t.Fatal("the folder is still there", err)
	}
	// No half zip is left.
	if _, err := zipFolder(dir + "-missing"); err == nil {
		t.Fatal("no error")
	}
	if _, err := os.Stat(dir + "-missing.zip"); !os.IsNotExist(err) {
		t.Fatal(err)
	}
}

// goneCar drops the connection at the first command.
type goneCar struct{}

func (goneCar) run(string, []byte, int) ([]byte, error)     { return nil, io.EOF }
func (goneCar) runLong(string, []byte, int) ([]byte, error) { return nil, io.EOF }
func (goneCar) close()                                      {}

func TestAReportWithoutTheCarIsNotCalledSaved(t *testing.T) {
	home := t.TempDir()
	t.Setenv("USERPROFILE", home)
	t.Setenv("HOME", home)
	t.Setenv("AppData", t.TempDir())
	link := &carLink{current: goneCar{}, progress: func(string) {}, dial: func() (linkConn, bool) { return nil, false }}
	_, _, err := gatherDiagnostics(link, diagChoice{sections: map[string]bool{"system": true}, crashDump: true}, func(string) {})
	if err == nil {
		t.Fatal("no error")
	}
	if code, _ := problemOf(err); code != "diaglost" {
		t.Fatal(code, err)
	}
}

func TestShowTheReport(t *testing.T) {
	q := newQueueHost()
	a := &app{w: q}
	if ok, _ := a.showDiagnostics(); ok {
		t.Fatal("nothing was saved yet")
	}
	a.report.Store("x.zip")
	if ok, _ := a.showDiagnostics(); !ok || q.next().Kind != "share" {
		t.Fatal("not shown")
	}
}
