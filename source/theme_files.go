package main

// themeFiles are what MTools' theme switch changes or reads (native/mtools/src/theme_tool.c): iDrive's library, the M
// theme's list of car bodies and the normal theme's.
var themeFiles = []struct{ name, path string }{
	{"libhmicoding.so", "/fs/sda0/opt/hmi/ID5/lib/libhmicoding.so"},
	{"bmwm-variantregistry.pbvar", "/fs/sda0/opt/hmi/ID5/data/ro/bmwm/widget/variantregistry.pbvar"},
	{"bmw-variantregistry.pbvar", "/fs/sda0/opt/hmi/ID5/data/ro/bmw/widget/variantregistry.pbvar"},
}

// themeVersions are the iDrive versions MTools can change (kVersions in theme_tool.c), as sha256: BMW's library, the same
// with the M theme on, the M theme's list as MTools writes it, and the normal theme's list. themeMList is BMW's M list,
// the same in every version.
type themeVersion struct{ library, libraryM, longList, normalList string }

var themeMList = "cf50f93b6b0cb201260c0834ec64941a4956e389d47c1eb545c466ce6c82c78f"
var themeVersions = []themeVersion{
	// NBTevo_S19221I
	{"2096b6e9451dc21a1b3a191ef00af6ba617c2ffe0e2200b8b95956b43535a82b",
		"962ce83f88cb63bd87844ccf96032ced65aab2c48d18214f6dd83b8ce291d4a6",
		"deb916f75b46662016c895c400ef65f87fe7ab93de333b1968a2a3e05682c041",
		"4e0d493a5dbde3bd25206f69332333fbd478c43cb428ce199eb48592f273fed2"},
	// NBTevo_V20153I
	{"bb55845bbbbfce1ba5b6cafaf7a626d3a36ac9580b6b553685b409a05caca8d4",
		"9b07bfdf0b9521ae94cfb59ef5360e3aad18d19cdc592b7d0e8d2e2a7b6aa8b2",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b",
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"},
	// NBTevo_X20511I
	{"d1b52567a853d944a2a2ad0a50361c9ab82a0825889d9deed3b9af7739774a4d",
		"f20ea40759ca5a119f942291bb3f847d333d74b465de0ebb73ee3e57554edc3d",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b",
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"},
	// NBTevo_Y21432J
	{"cc6c11d49192739865f70a310ba40f97e9e7d786a97eab76e317171c1b03f16e",
		"62fe2da2665d7dec2d133661f6e8df322df46b052e0c602d0c612a82e6d933a7",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b",
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"},
	// NBTevo_Y22292I
	{"557744b457c20a6d87764ddf7d62e7645f4aad12e94b38fdb0977ec49667c4b9",
		"21ca216fcef7c5fbc4f1d431164798c5d54f8b1ef1c3db714c706eb22015679a",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b",
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"},
	// NBTevo_Y24073J
	{"2bce4ed3f22b87f9eeea9b104d9674d5e13da9ac031a81203215a6254973036b",
		"b2099a40dd49e0bce9f8507777aae4ad9b0a0dd9fcf3a9eadaf3ecd320b8b7a0",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b",
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"},
	// NBTevo_R19144I (NBTevo_W20204I has V20153I's files: its row)
	{"f9a6d68e55b006229792d1b4bb417378dabc503076044fa574a810cd61a45e85",
		"78ca46f796f7ddc9f94af671efbdd3f2cb7bd8e47d3709693036044fc605d3fc",
		"da150cc7b1e24cd1350e8759c95e8838af6010bd7697fd350da59e2af175dc27",
		"06f7f51e9bb336d6e82f9d2ed275219780bee2e6632534d222f375bbed45c080"},
	// NBTevo_S19322I
	{"e9c22db201b03d6efe1e8f946c5dbe550fa0f805d3894cee4a65e09f5bcb7b37",
		"fce157829417f3732432c5513b68012e5510fc1590ee05081bea560a659e094e",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b",
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"},
	// NBTevo_U20083I
	{"1de648a15392fb19bf752b6284774caa1cf7bd3a86e3ffbfc81d219f15f8bcba",
		"7e8e9b302528f37edb93f0706f056eb7ead87e8786e80f42292301d9bb60d6a8",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b",
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"},
	// NBTevo_Y23236I
	{"c277c899eab070f23b2b4448353157def7c2e5e4eaceb27d7ccd10d1a33747c9",
		"0ab04e3af6abe8fe4e80b83b9b5e69876e9a428ee2da934afba67829d7dbe051",
		"dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b",
		"82d6ce11df1a35279d99de7ddd1fb13576ff3c1bf7e8f8880036340e25cab510"},
	// NBTevo_M17345I
	{"4e00308960a8dfc4f22d6d978ec97ac8761a8eb39d2da3390379e1aed089e8ce",
		"709af418db8824d9be5603eb140a213bdf33b23387e9af5d75b9bbf16bcaeafe",
		"c6bc4d94b79ab3c635793841befa24cbae472d406ee1242a434221a5f3106f65",
		"9f9dd014306082a7632a5177ce5fd611a2bfc229cc1e8468e0bab6e46b8e6e7e"},
	// NBTevo_O18184I
	{"c96642dbb95dc974f62a154c821fd3152ac037cfed437f35600634e171ff2544",
		"93ae2f35360a0245fedc46ba4f3359d609968aef9ce7aac5f87819e40aa666ab",
		"3becc4231c24a33279a03233194aa57b0bd727bc869254711550e84523269666",
		"031d0b32df6ebeb8f7cc9fd3f16a549b6b7f4c95c0b2a7e738cc8057896c2169"},
	// NBTevo_P18362I
	{"290a87736622e64593e61da98722b6d8eb8ebb3b5b26c69eab03123f3a51a417",
		"c2c1c1c81f6766ff85045691394052a9ddd61b8e4a432c170a180bba22854da5",
		"ad103cf46568daa79b92ce19fca488a71179e5830d2a28b94230f62e32f40a37",
		"5258a30d54090c40f672dfd8e78b9a4f9cea37efb2c24180d8a8b9b830cd5946"},
}

// themeOldMLists: BMW's M list where it is not themeMList (the 006 versions), by library.
var themeOldMLists = map[string]string{
	"4e00308960a8dfc4f22d6d978ec97ac8761a8eb39d2da3390379e1aed089e8ce": "e01bc2c50ea7df8222daf4074e9125765cf67ee18f9c1ce5f71831ff9b902bec",
	"c96642dbb95dc974f62a154c821fd3152ac037cfed437f35600634e171ff2544": "15468a66818d93ff315cf054615b4f40d41101ba366f2afe7f0d3261d423b9bb",
	"290a87736622e64593e61da98722b6d8eb8ebb3b5b26c69eab03123f3a51a417": "15468a66818d93ff315cf054615b4f40d41101ba366f2afe7f0d3261d423b9bb",
}

// fetchThemeFiles downloads what is needed to add the M theme for this car's iDrive version: nothing (supported) when
// MTools can already change it, else every file whole, the version and what is in the M theme's folder. Read-only.
func fetchThemeFiles(r longRunner) (files map[string][]byte, missing []string, supported bool) {
	files = map[string][]byte{}
	get := func(name, cmd string, limit int) []byte {
		out, err := r.runLong(cmd, nil, limit)
		if err != nil || len(out) == 0 {
			missing = append(missing, name)
			return nil
		}
		files[name] = out
		return out
	}
	var sums []string
	for _, f := range themeFiles {
		sums = append(sums, digest(get(f.name, "cat "+f.path, 8<<20)))
	}
	for _, v := range themeVersions {
		mList := themeMList
		if old := themeOldMLists[v.library]; old != "" {
			mList = old
		}
		supported = supported || (sums[0] == v.library || sums[0] == v.libraryM) &&
			(sums[1] == mList || sums[1] == v.longList) && sums[2] == v.normalList
	}
	if supported {
		return nil, nil, true
	}
	get("nbt_version.txt", "cat /opt/sys/etc/nbt_version.txt", 64<<10)
	get("bmwm-folder.txt", "ls -lR /fs/sda0/opt/hmi/ID5/data/ro/bmwm 2>&1", 8<<20)
	return files, missing, false
}
