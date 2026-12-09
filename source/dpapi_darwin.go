//go:build darwin

package main

import (
	"crypto/rand"
	"encoding/base64"
	"errors"
	"os/exec"
)

func dpapiProtect(plain []byte) ([]byte, error) {
	if len(plain) == 0 {
		return nil, nil
	}
	encoded := base64.StdEncoding.EncodeToString(plain)
	nonce := make([]byte, 16)
	if _, err := rand.Read(nonce); err != nil {
		return nil, err
	}
	account := base64.RawURLEncoding.EncodeToString(nonce)
	cmd := exec.Command("security", "add-generic-password",
		"-a", account, "-s", "ID6AppInstaller", "-w", encoded, "-U")
	if err := cmd.Run(); err != nil {
		return nil, err
	}
	return []byte(account), nil
}

func dpapiUnprotect(cipher []byte) ([]byte, error) {
	account := string(cipher)
	if account == "" {
		return nil, errors.New("empty macOS Keychain reference")
	}
	cmd := exec.Command("security", "find-generic-password",
		"-a", account, "-s", "ID6AppInstaller", "-w")
	encoded, err := cmd.Output()
	if err != nil {
		return nil, err
	}
	encoded = []byte(string(encoded))
	if n := len(encoded); n > 0 && encoded[n-1] == '\n' {
		encoded = encoded[:n-1]
	}
	return base64.StdEncoding.DecodeString(string(encoded))
}
