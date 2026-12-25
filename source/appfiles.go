package main

// App downloads (owner 2026-12-14, docs/superpowers/specs/2026-12-14-app-downloads-design.md): the installer
// fetches the app files of the latest GitHub release, so an app fix reaches users without a new installer.
// A release carries ID6-App-Files.zip (payload/ and third-party/), ID6-App-Files.json (the file list with
// SHA-256s) and ID6-App-Files.json.sig (Ed25519 over the exact JSON bytes, made with the owner's private key by
// tools/packkey). Nothing is used unless the signature, the zip hash and every file hash check out; any failure
// keeps the files already in use. Shared by Windows and (later) Android; the platform part is pickApps.

import (
	"archive/zip"
	"bytes"
	"crypto/ed25519"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"net"
	"net/http"
	"os"
	"path"
	"path/filepath"
	"regexp"
	"runtime"
	"sort"
	"strconv"
	"strings"
	"syscall"
	"time"
)

// releasesURL is where the releases' files are: <releasesURL>latest/download/<file> for the latest full release
// (GitHub's "latest" skips pre-releases, so betas never download), <releasesURL>download/<tag>/<file> for an
// older one the user goes back to. releasesAPI lists the releases. Set at link time only: test builds may point
// them at a pack served from the owner's PC.
var (
	releasesURL = "https://github.com/CalgonDD/Custom-ID6-Apps/releases/"
	releasesAPI = "https://api.github.com/repos/CalgonDD/Custom-ID6-Apps/releases?per_page=100"
)

func latestPackBase() string         { return releasesURL + "latest/download/" }
func packBase(version string) string { return releasesURL + "download/" + version + "/" }

// installerVersion is the release tag this installer was built for (link time, tools/build_release.py). Empty
// or a pre-release tag (a beta build): downloads are off and the built-in apps are used.
var installerVersion = ""

const (
	packFormat   = 1
	packZipName  = "ID6-App-Files.zip"
	packJSONName = "ID6-App-Files.json"
	packSigName  = "ID6-App-Files.json.sig"
	packMaxZip   = 1 << 30 // far above a real pack (27 MB in v1.9.0)
	packMaxJSON  = 1 << 20
)

var (
	errPackOff                 = errors.New("app downloads are not available in this installer")
	errPackSignature           = errors.New("the app files are not signed by the owner")
	errPackNeedsNewerInstaller = errors.New("these apps need a newer installer")
	errPackDoesNotFit          = errors.New("these apps do not fit this installer")
	errPackDamaged             = errors.New("the app files are damaged or incomplete")
)

type appPack struct {
	Format    int               `json:"format"`
	Version   string            `json:"version"`
	ZipSHA256 string            `json:"zip_sha256"`
	ZipSize   int64             `json:"zip_size"`
	Files     map[string]string `json:"files"`
	Apps      []appEntry        `json:"apps"` // that release's apps.json (applist.go)
}

var packVersionName = regexp.MustCompile(`^v\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?$`)

// expectedPackFiles is every file the built-in apps read from the app files, and the file helper.
func expectedPackFiles() []string {
	var files []string
	for _, a := range builtInApps {
		files = append(files, requiredAppFiles(a)...)
	}
	return append(files, "payload/tools/"+fileOpsName)
}

// packAppList is the app list that goes with app files: a pack's own (checked again, entry by entry), or the
// built-in list for the built-in apps.
func packAppList(fsys fs.FS) []plugin {
	data, err := fs.ReadFile(fsys, packJSONName)
	if err != nil {
		return builtInApps
	}
	var info appPack
	if json.Unmarshal(data, &info) != nil {
		return nil
	}
	return checkAppList(info.Apps, info.Files)
}

func get(c *http.Client, url string, limit int64) ([]byte, error) {
	resp, err := c.Get(url)
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("%s: %w", url, httpStatus(resp.StatusCode))
	}
	data, err := io.ReadAll(io.LimitReader(resp.Body, limit+1))
	if err == nil && int64(len(data)) > limit {
		err = errPackDamaged
	}
	return data, err
}

// verifyPackInfo checks the signature first, then reads the list and checks it fits this installer.
func verifyPackInfo(js, sig []byte) (appPack, error) {
	if err := checkSignature(js, sig); err != nil {
		return appPack{}, err
	}
	var info appPack
	if err := json.Unmarshal(js, &info); err != nil {
		return appPack{}, errPackDamaged
	}
	if info.Format != packFormat {
		return info, errPackNeedsNewerInstaller
	}
	if !packVersionName.MatchString(info.Version) || info.ZipSize <= 0 || info.ZipSize > packMaxZip {
		return info, errPackDamaged
	}
	for name := range info.Files {
		if !safePackPath(name) {
			return info, errPackDamaged
		}
	}
	// The pack must have the file helper and at least one app this installer can use.
	if _, ok := info.Files["payload/tools/"+fileOpsName]; !ok || len(checkAppList(info.Apps, info.Files)) == 0 {
		return info, errPackDoesNotFit
	}
	return info, nil
}

// checkSignature: js is signed with the owner's key (the app files and the language downloads alike).
func checkSignature(js, sig []byte) error {
	key, err := base64.StdEncoding.DecodeString(packPublicKey)
	if packPublicKey == "" || err != nil || len(key) != ed25519.PublicKeySize {
		return errPackOff
	}
	if !ed25519.Verify(ed25519.PublicKey(key), js, sig) {
		return errPackSignature
	}
	return nil
}

// safePackPath: a plain relative path under payload/ or third-party/ (no "..", no absolute or Windows paths).
func safePackPath(name string) bool {
	return (strings.HasPrefix(name, "payload/") || strings.HasPrefix(name, "third-party/")) &&
		fs.ValidPath(name) && !strings.ContainsAny(name, `\:`) && path.Clean(name) == name
}

// checkPack reads the latest release's file list and signature (small; the zip is fetched only by storePack).
func checkPack(c *http.Client, base string) (appPack, []byte, []byte, error) {
	if packPublicKey == "" {
		return appPack{}, nil, nil, errPackOff
	}
	js, err := get(c, base+packJSONName, packMaxJSON)
	if err != nil {
		return appPack{}, nil, nil, err
	}
	sig, err := get(c, base+packSigName, ed25519.SignatureSize)
	if err != nil {
		return appPack{}, nil, nil, err
	}
	info, err := verifyPackInfo(js, sig)
	return info, js, sig, err
}

// storePack downloads the zip, checks it, unpacks the listed files into a temp folder in dir, checks each one,
// then makes it dir/<version> and the current pack; the old version is deleted only after that. progress gets
// the bytes read so far (may be nil). On any error nothing in use changes.
func storePack(c *http.Client, base string, info appPack, js, sig []byte, dir string, progress func(done int64)) (string, error) {
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return "", err
	}
	tmp, err := fetchZip(c, base, packZipName, info.ZipSize, info.ZipSHA256, info.Files, safePackPath, dir, progress)
	if err != nil {
		return "", err
	}
	done := false
	defer func() {
		if !done {
			os.RemoveAll(tmp)
		}
	}()
	if err := os.WriteFile(filepath.Join(tmp, packJSONName), js, 0o600); err != nil {
		return "", err
	}
	if err := os.WriteFile(filepath.Join(tmp, packSigName), sig, 0o600); err != nil {
		return "", err
	}
	old, _ := os.ReadFile(filepath.Join(dir, "current"))
	final := filepath.Join(dir, info.Version)
	if string(old) == info.Version {
		if _, _, err := loadStoredPack(dir); err == nil {
			return info.Version, nil // already the current pack
		}
		old = nil // the stored copy is damaged: the fresh one replaces it, and is not deleted below as "the old version"
	}
	os.RemoveAll(final) // a leftover from an interrupted earlier try of this version
	if err := os.Rename(tmp, final); err != nil {
		return "", err
	}
	done = true
	if err := writeFileAtomic(filepath.Join(dir, "current"), []byte(info.Version)); err != nil {
		os.RemoveAll(final)
		return "", err
	}
	if len(old) > 0 && packVersionName.Match(old) {
		os.RemoveAll(filepath.Join(dir, string(old)))
	}
	return info.Version, nil
}

// fetchZip downloads base+name, checks its signed size and hash, and unpacks exactly the listed files (each checked
// against its hash) into a new temp folder in dir, which it returns. On any error nothing is left behind.
func fetchZip(c *http.Client, base, name string, size int64, sha string, files map[string]string, safe func(string) bool,
	dir string, progress func(done int64)) (string, error) {
	resp, err := c.Get(base + name)
	if err != nil {
		return "", err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return "", fmt.Errorf("%s: %w", name, httpStatus(resp.StatusCode))
	}
	var zbuf bytes.Buffer
	h := sha256.New()
	// Read no more than the signed size (and one byte to notice a longer file), so a swapped zip can't fill memory.
	reader := io.TeeReader(io.LimitReader(resp.Body, size+1), h)
	buf := make([]byte, 256*1024)
	for {
		n, rerr := reader.Read(buf)
		zbuf.Write(buf[:n])
		if progress != nil && n > 0 {
			progress(int64(zbuf.Len()))
		}
		if rerr == io.EOF {
			break
		}
		if rerr != nil {
			return "", rerr
		}
	}
	if int64(zbuf.Len()) != size || hex.EncodeToString(h.Sum(nil)) != sha {
		return "", errPackDamaged
	}
	zr, err := zip.NewReader(bytes.NewReader(zbuf.Bytes()), int64(zbuf.Len()))
	if err != nil {
		return "", errPackDamaged
	}
	tmp, err := os.MkdirTemp(dir, "tmp")
	if err != nil {
		return "", err
	}
	seen := map[string]bool{}
	for _, f := range zr.File {
		want, listed := files[f.Name]
		if !listed || seen[f.Name] || !safe(f.Name) {
			os.RemoveAll(tmp)
			return "", errPackDamaged
		}
		seen[f.Name] = true
		if err := unpackFile(f, filepath.Join(tmp, filepath.FromSlash(f.Name)), want); err != nil {
			os.RemoveAll(tmp)
			return "", err
		}
	}
	if len(seen) != len(files) {
		os.RemoveAll(tmp)
		return "", errPackDamaged
	}
	return tmp, nil
}

func unpackFile(f *zip.File, dest, want string) error {
	rc, err := f.Open()
	if err != nil {
		return errPackDamaged
	}
	defer rc.Close()
	if err := os.MkdirAll(filepath.Dir(dest), 0o700); err != nil {
		return err
	}
	out, err := os.OpenFile(dest, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0o600)
	if err != nil {
		return err
	}
	h := sha256.New()
	_, err = io.Copy(io.MultiWriter(out, h), io.LimitReader(rc, packMaxZip))
	if cerr := out.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		return errPackDamaged
	}
	if hex.EncodeToString(h.Sum(nil)) != want {
		return errPackDamaged
	}
	return nil
}

func writeFileAtomic(name string, data []byte) error {
	tmp := name + ".new"
	if err := os.WriteFile(tmp, data, 0o600); err != nil {
		return err
	}
	return os.Rename(tmp, name)
}

// loadStoredPack is the current downloaded pack, checked again (signature, then every file's hash) so a file
// changed on disk since the download is never sent to a car.
func loadStoredPack(dir string) (fs.FS, string, error) {
	fsys, info, err := openStoredPack(dir)
	if err != nil {
		return nil, "", err
	}
	for name, want := range info.Files {
		data, err := fs.ReadFile(fsys, name)
		if err != nil || sum256(data) != want {
			return nil, "", errPackDamaged
		}
	}
	return fsys, info.Version, nil
}

// openStoredPack is the check at start: the signed list and its version, not the files. v2.1.1 read all 3098 of
// them (1.3 GB) before the window drew anything: blank and "not responding" for a minute on a slow disk. The files
// are read by the check before an install (recheckApps, loadStoredPack).
func openStoredPack(dir string) (fs.FS, appPack, error) {
	version, err := os.ReadFile(filepath.Join(dir, "current"))
	if err != nil || !packVersionName.Match(version) {
		return nil, appPack{}, errPackOff
	}
	folder := filepath.Join(dir, string(version))
	js, err1 := os.ReadFile(filepath.Join(folder, packJSONName))
	sig, err2 := os.ReadFile(filepath.Join(folder, packSigName))
	if err1 != nil || err2 != nil {
		return nil, appPack{}, errPackDamaged
	}
	info, err := verifyPackInfo(js, sig)
	if err != nil {
		return nil, appPack{}, err
	}
	if info.Version != string(version) {
		return nil, appPack{}, errPackDamaged
	}
	return os.DirFS(folder), info, nil
}

func sum256(b []byte) string { h := sha256.Sum256(b); return hex.EncodeToString(h[:]) }

// pickApps (Windows): the downloaded pack if it is newer than the apps built into this installer, or if the user
// picked it with this installer (going back to an older version), else the built-in ones. A beta or unstamped
// installer always uses its own.
func pickApps(builtIn fs.FS, installer, dir string) (fs.FS, string) {
	if !carriesApps { // Android: the downloaded apps, whatever their version, or none yet ("")
		if fsys, info, err := openStoredPack(dir); err == nil && downloadsAllowed(installer) {
			return fsys, info.Version
		}
		return builtIn, ""
	}
	if !downloadsAllowed(installer) {
		return builtIn, installer
	}
	pinned, _ := os.ReadFile(filepath.Join(dir, "pinned"))
	if fsys, info, err := openStoredPack(dir); err == nil && (newerVersion(info.Version, installer) || string(pinned) == installer) {
		return fsys, info.Version
	}
	return builtIn, installer
}

// useBuiltInApps removes the downloaded apps, so the installer's own are used again.
func useBuiltInApps(dir string) error { return os.RemoveAll(dir) }

// listAppVersions is every full release with app files, newest first (GitHub's release list).
func listAppVersions(c *http.Client, api string) ([]string, error) {
	data, err := get(c, api, 8<<20)
	if err != nil {
		return nil, err
	}
	var releases []struct {
		Tag        string `json:"tag_name"`
		Draft      bool   `json:"draft"`
		Prerelease bool   `json:"prerelease"`
		Assets     []struct {
			Name string `json:"name"`
		} `json:"assets"`
	}
	if err := json.Unmarshal(data, &releases); err != nil {
		return nil, errPackDamaged
	}
	var tags []string
	for _, r := range releases {
		if r.Draft || r.Prerelease || !packVersionName.MatchString(r.Tag) || strings.Contains(r.Tag, "-") {
			continue
		}
		for _, a := range r.Assets {
			if a.Name == packSigName {
				tags = append(tags, r.Tag)
				break
			}
		}
	}
	sort.Slice(tags, func(i, j int) bool { return newerVersion(tags[i], tags[j]) })
	return tags, nil
}

// releaseNotes is what GitHub shows for release tag: the text of the "What's new" box. Empty when the release is not
// published, has no text, or GitHub cannot be reached: then there is no box.
func releaseNotes(c *http.Client, api, tag string) string {
	data, err := get(c, api, 8<<20)
	if err != nil || tag == "" {
		return ""
	}
	var releases []struct {
		Tag   string `json:"tag_name"`
		Draft bool   `json:"draft"`
		Body  string `json:"body"`
	}
	if json.Unmarshal(data, &releases) != nil {
		return ""
	}
	for _, r := range releases {
		if r.Tag == tag && !r.Draft {
			return r.Body
		}
	}
	return ""
}

func myReleaseNotes() string {
	return releaseNotes(&http.Client{Timeout: 15 * time.Second}, releasesAPI, installerVersion)
}

// carriesApps is false in the Android app, which carries no apps and installs only downloaded ones.
var carriesApps = true

func downloadsAllowed(installer string) bool {
	return packPublicKey != "" && packVersionName.MatchString(installer) && !strings.Contains(installer, "-")
}

// newerVersion: release tags compare as semver (v1.10.0 > v1.9.9); a pre-release is older than its release.
// Anything that isn't a tag is never newer; any tag is newer than "".
func newerVersion(a, b string) bool {
	pa, oka := parseVersion(a)
	pb, okb := parseVersion(b)
	if !oka {
		return false
	}
	if !okb {
		return b == ""
	}
	for i := 0; i < 3; i++ {
		if pa.n[i] != pb.n[i] {
			return pa.n[i] > pb.n[i]
		}
	}
	switch {
	case pa.pre == pb.pre:
		return false
	case pa.pre == "":
		return true
	case pb.pre == "":
		return false
	}
	return comparePre(pa.pre, pb.pre) > 0
}

type version struct {
	n   [3]int
	pre string
}

func parseVersion(s string) (version, bool) {
	if !packVersionName.MatchString(s) {
		return version{}, false
	}
	var v version
	core, pre, _ := strings.Cut(s[1:], "-")
	v.pre = pre
	for i, part := range strings.Split(core, ".") {
		v.n[i], _ = strconv.Atoi(part)
	}
	return v, true
}

// comparePre compares dot-separated pre-release parts, numbers as numbers (beta.10 > beta.9).
func comparePre(a, b string) int {
	pa, pb := strings.Split(a, "."), strings.Split(b, ".")
	for i := 0; i < len(pa) && i < len(pb); i++ {
		na, ea := strconv.Atoi(pa[i])
		nb, eb := strconv.Atoi(pb[i])
		switch {
		case ea == nil && eb == nil && na != nb:
			if na > nb {
				return 1
			}
			return -1
		case (ea != nil || eb != nil) && pa[i] != pb[i]:
			if pa[i] > pb[i] {
				return 1
			}
			return -1
		}
	}
	return len(pa) - len(pb)
}

// appsStatus is what the page shows after a check. State: "off" (no downloads in this installer), "current",
// "available" (Latest, SizeMB), "newerinstaller" (the latest apps need a newer installer) or "error" (Error is a
// code the page translates: "offline", "signature", "damaged").
type appsStatus struct {
	State, Using, Latest, Error string
	SizeMB                      int64
}

func checkApps(c *http.Client, base, using string) appsStatus {
	s := appsStatus{Using: using}
	if !downloadsAllowed(using) && !(using == "" && !carriesApps && downloadsAllowed(installerVersion)) {
		s.State = "off"
		return s
	}
	info, _, _, err := checkPack(c, base)
	switch {
	case errors.Is(err, errPackNeedsNewerInstaller), errors.Is(err, errPackDoesNotFit):
		s.State = "newerinstaller"
	case err != nil:
		s.State, s.Error = "error", packErrorCode(err)
	case newerVersion(info.Version, using):
		s.State, s.Latest, s.SizeMB = "available", info.Version, (info.ZipSize+(1<<20)-1)>>20
	default:
		s.State, s.Latest = "current", info.Version
	}
	return s
}

// downloadApps fetches, checks and stores the pack at base (want: the version picked, "" for the latest) and
// returns it for use, kept for this installer even if older than its own apps; on failure the code says why
// ("offline", "signature", "damaged", "newerinstaller", "nofit") and nothing in use changes.
func downloadApps(c *http.Client, base, want, dir, installer string, progress func(done int64)) (fs.FS, string, string) {
	info, js, sig, err := checkPack(c, base)
	if err == nil && want != "" && info.Version != want {
		err = errPackDamaged
	}
	if err == nil {
		_, err = storePack(c, base, info, js, sig, dir, progress)
	}
	if err == nil {
		err = writeFileAtomic(filepath.Join(dir, "pinned"), []byte(installer))
	}
	if err != nil {
		return nil, "", packErrorCode(err)
	}
	fsys, v, err := loadStoredPack(dir)
	if err != nil {
		return nil, "", packErrorCode(err)
	}
	return fsys, v, ""
}

func packErrorCode(err error) string {
	var status httpStatus
	var file *fs.PathError
	var link *os.LinkError
	var netErr net.Error
	switch {
	case errors.Is(err, errPackSignature):
		return "signature"
	case errors.Is(err, errPackDamaged):
		return "damaged"
	case errors.Is(err, errPackNeedsNewerInstaller):
		return "newerinstaller"
	case errors.Is(err, errPackDoesNotFit):
		return "nofit"
	case errors.Is(err, errPackOff):
		return "off"
	}
	logAction("apps download: %v", err)
	switch {
	case errors.As(err, &status) && (status == http.StatusForbidden || status == http.StatusTooManyRequests):
		return "limit"
	case errors.As(err, &status):
		return "github"
	case hasErrno(err, syscall.ENOSPC) || runtime.GOOS == "windows" && hasErrno(err, 112, 39): // ERROR_DISK_FULL, ERROR_HANDLE_DISK_FULL
		return "diskfull"
	case errors.As(err, &file) || errors.As(err, &link):
		return "cantsave"
	case errors.As(err, &netErr) && netErr.Timeout():
		return "timeout"
	case errors.Is(err, io.ErrUnexpectedEOF) || errors.Is(err, io.EOF):
		return "cutoff"
	}
	return "offline"
}

// httpStatus is an answer from GitHub other than the file asked for.
type httpStatus int

func (s httpStatus) Error() string { return strconv.Itoa(int(s)) + " " + http.StatusText(int(s)) }
