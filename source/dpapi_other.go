//go:build !windows && !darwin

package main

func dpapiProtect(plain []byte) ([]byte, error) {
	return append([]byte(nil), plain...), nil
}

func dpapiUnprotect(cipher []byte) ([]byte, error) {
	return append([]byte(nil), cipher...), nil
}
