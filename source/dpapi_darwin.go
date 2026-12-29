//go:build darwin

package main

import (
	"encoding/base64"
	"errors"
	"os/exec"
)

const (
	keychainAccount = "ID6AppInstaller-password"
	keychainService = "ID6AppInstaller"
)

func init() {
	protectPassword, unprotectPassword = dpapiProtect, dpapiUnprotect
	clearPasswordStore = dpapiClear
}

func dpapiProtect(plain []byte) ([]byte, error) {
	if len(plain) == 0 {
		return nil, nil
	}
	encoded := base64.StdEncoding.EncodeToString(plain)
	cmd := exec.Command("security", "add-generic-password",
		"-a", keychainAccount, "-s", keychainService, "-w", encoded, "-U")
	if err := cmd.Run(); err != nil {
		return nil, err
	}
	return []byte(keychainAccount), nil
}

func dpapiUnprotect(cipher []byte) ([]byte, error) {
	account := string(cipher)
	if account == "" {
		return nil, errors.New("empty macOS Keychain reference")
	}
	if account != keychainAccount {
		return nil, errors.New("unknown macOS Keychain reference")
	}
	cmd := exec.Command("security", "find-generic-password",
		"-a", keychainAccount, "-s", keychainService, "-w")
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

func dpapiClear() {
	_ = exec.Command("security", "delete-generic-password",
		"-a", keychainAccount, "-s", keychainService).Run()
}
