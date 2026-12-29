package main

import (
	"crypto/aes"
	"crypto/cipher"
	"crypto/rand"
	"encoding/json"
	"errors"
	"fmt"
	"reflect"
	"strings"
	"unicode/utf16"
)

// bindings are the functions the page calls as window.goX (web/app.js). Windows binds them to the WebView2
// window (main.go); the Android app reaches them through callBinding.
func bindings(a *app) map[string]interface{} {
	return map[string]interface{}{
		"goBootstrap":       a.bootstrap,
		"goSetTheme":        a.setTheme,
		"goSetLanguage":     a.setLanguage,
		"goClearRemembered": a.clearRemembered,
		"goFindCar":         a.findCar,
		"goDoAction":        a.doAction,
		"goPullDiagnostics": a.pullDiagnostics,
		"goShowDiagnostics": a.showDiagnostics,
		"goCheckApps":       a.checkApps,
		"goAppVersions":     a.appVersions,
		"goUseAppVersion":   a.useAppVersion,
	}
}

func callError(err error) string {
	out, _ := json.Marshal(map[string]string{"error": err.Error()})
	return string(out)
}

// callBinding runs one bound function with its arguments given as a JSON array, the way WebView2's Bind does, and
// answers {"result": ...} or {"error": "..."}. A bad name or bad arguments is an error answer, never a panic.
func callBinding(b map[string]interface{}, name, argsJSON string) string {
	f, ok := b[name]
	if !ok {
		return callError(fmt.Errorf("unknown function %q", name))
	}
	var raw []json.RawMessage
	if err := json.Unmarshal([]byte(argsJSON), &raw); err != nil {
		return callError(fmt.Errorf("arguments for %s: %w", name, err))
	}
	v := reflect.ValueOf(f)
	ft := v.Type()
	if len(raw) != ft.NumIn() {
		return callError(fmt.Errorf("%s takes %d arguments, got %d", name, ft.NumIn(), len(raw)))
	}
	args := make([]reflect.Value, len(raw))
	for i := range raw {
		arg := reflect.New(ft.In(i))
		if err := json.Unmarshal(raw[i], arg.Interface()); err != nil {
			return callError(fmt.Errorf("argument %d for %s: %w", i+1, name, err))
		}
		args[i] = arg.Elem()
	}
	var result interface{}
	for _, out := range v.Call(args) {
		if err, isErr := out.Interface().(error); isErr || (out.Type() == reflect.TypeOf((*error)(nil)).Elem()) {
			if err != nil {
				return callError(err)
			}
			continue
		}
		result = out.Interface()
	}
	answer, err := json.Marshal(map[string]interface{}{"result": result})
	if err != nil {
		return callError(err)
	}
	return string(answer)
}

// protectPassword / unprotectPassword encrypt the remembered root password at rest. Each platform sets them
// (dpapi.go on Windows, android.go on Android); where nothing is set, no password is saved.
var (
	errNoPasswordStore = errors.New("saving the password is not available")
	protectPassword    = func([]byte) ([]byte, error) { return nil, errNoPasswordStore }
	unprotectPassword  = func([]byte) ([]byte, error) { return nil, errNoPasswordStore }
	clearPasswordStore = func() {}
)

// sealWithKey is AES-256-GCM with a random 12-byte nonce in front; openWithKey undoes it.
func sealWithKey(key, plain []byte) ([]byte, error) {
	block, err := aes.NewCipher(key)
	if err != nil {
		return nil, err
	}
	gcm, err := cipher.NewGCM(block)
	if err != nil {
		return nil, err
	}
	nonce := make([]byte, gcm.NonceSize())
	if _, err := rand.Read(nonce); err != nil {
		return nil, err
	}
	return gcm.Seal(nonce, nonce, plain, nil), nil
}

func openWithKey(key, sealed []byte) ([]byte, error) {
	block, err := aes.NewCipher(key)
	if err != nil {
		return nil, err
	}
	gcm, err := cipher.NewGCM(block)
	if err != nil {
		return nil, err
	}
	if len(sealed) < gcm.NonceSize() {
		return nil, errors.New("saved password is damaged")
	}
	return gcm.Open(nil, sealed[:gcm.NonceSize()], sealed[gcm.NonceSize():], nil)
}

// asciiJSON escapes every non-ASCII character as \uXXXX (surrogate pairs above U+FFFF). JNI's NewStringUTF wants
// "modified UTF-8", which mangles emoji and other 4-byte characters; plain ASCII JSON passes through unchanged.
// Non-ASCII can only appear inside JSON strings, where \u escapes are valid.
func asciiJSON(s string) string {
	var b strings.Builder
	for _, r := range s {
		switch {
		case r < 0x80:
			b.WriteRune(r)
		case r > 0xffff:
			hi, lo := utf16.EncodeRune(r)
			fmt.Fprintf(&b, `\u%04x\u%04x`, hi, lo)
		default:
			fmt.Fprintf(&b, `\u%04x`, r)
		}
	}
	return b.String()
}
