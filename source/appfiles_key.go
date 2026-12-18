package main

// packPublicKey checks the app files the installer downloads (appfiles.go): the public half of the owner's
// signing key, base64. The owner makes the key pair once with `go run ./tools/packkey new KEYFILE`, which prints
// this line; the private key file stays outside git. Empty: app downloads are off.
var packPublicKey = "R86R632J8E7k2lE4xtdQQL0VTQBNv1J+MwReO6pOqrQ="
