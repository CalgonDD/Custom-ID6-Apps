package main

// themeFiles are what MTools' theme switch changes or reads (native/mtools/src/theme_tool.c). known: the versions it
// works with; the two lists and the library must all be known ones, else it refuses (exit 30 or 43).
var themeFiles = []struct {
	name, path string
	known      []string
}{
	{"libhmicoding.so", "/fs/sda0/opt/hmi/ID5/lib/libhmicoding.so", []string{
		"bb55845bbbbfce1ba5b6cafaf7a626d3a36ac9580b6b553685b409a05caca8d4",   // BMW's
		"9b07bfdf0b9521ae94cfb59ef5360e3aad18d19cdc592b7d0e8d2e2a7b6aa8b2"}}, // with the M theme on
	{"bmwm-variantregistry.pbvar", "/fs/sda0/opt/hmi/ID5/data/ro/bmwm/widget/variantregistry.pbvar", []string{
		"cf50f93b6b0cb201260c0834ec64941a4956e389d47c1eb545c466ce6c82c78f",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b"}},
	// The normal theme's list: this one gives the M list above.
	{"bmw-variantregistry.pbvar", "/fs/sda0/opt/hmi/ID5/data/ro/bmw/widget/variantregistry.pbvar", []string{
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"}},
}

// fetchThemeFiles downloads what is needed to add the M theme for this car's iDrive version: nothing (supported) when
// MTools can already change it, else every file whole, the version and what is in the M theme's folder. Read-only.
func fetchThemeFiles(r longRunner) (files map[string][]byte, missing []string, supported bool) {
	files = map[string][]byte{}
	supported = true
	get := func(name, cmd string, limit int) []byte {
		out, err := r.runLong(cmd, nil, limit)
		if err != nil || len(out) == 0 {
			missing = append(missing, name)
			return nil
		}
		files[name] = out
		return out
	}
	for _, f := range themeFiles {
		sum, ok := digest(get(f.name, "cat "+f.path, 8<<20)), false
		for _, k := range f.known {
			ok = ok || sum == k
		}
		supported = supported && ok
	}
	if supported {
		return nil, nil, true
	}
	get("nbt_version.txt", "cat /opt/sys/etc/nbt_version.txt", 64<<10)
	get("bmwm-folder.txt", "ls -lR /fs/sda0/opt/hmi/ID5/data/ro/bmwm 2>&1", 8<<20)
	return files, missing, false
}
