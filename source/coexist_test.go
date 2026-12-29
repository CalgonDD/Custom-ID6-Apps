package main

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Upstream iDriveDeck plugin connector IDs (source of 2026-12-21, v0.8.1; issue 96: SportDeck 244, HUDDeck 249). Our apps must not use any
// of them, or the two sets of apps cannot be on one car (each installer refuses the other's).
var upstreamConnectors = []string{"100", "102", "103", "104", "105", "111", "112", "115", "116", "117", "120", "121", "123",
	"217", "218", "229", "231", "232", "233", "234", "235", "236", "237", "238", "239", "240", "241", "242",
	"243", "244", "246", "247", "248", "249"}

// Other people's iDrive apps seen on cars. NBT Tools uses 230 (GitHub issue 6, 2026-12-10: the 750Li has
// NbtTools in Plugins, and the installer would not put MStrobe, then on 230, next to it).
var otherConnectors = map[string]string{"210": "Android Auto (NBT-AAD)", "230": "NBT Tools"}

func TestConnectorsClearOfOtherApps(t *testing.T) {
	for _, app := range apps {
		if other, clash := otherConnectors[app.connector]; clash {
			t.Errorf("%s uses connector %s, which %s also uses", app.name, app.connector, other)
		}
	}
}

func TestConnectorsClearOfUpstream(t *testing.T) {
	seen := map[string]string{}
	for _, app := range apps {
		for _, u := range upstreamConnectors {
			if app.connector == u {
				t.Errorf("%s uses connector %s, which upstream iDriveDeck also uses", app.name, u)
			}
		}
		if other, dup := seen[app.connector]; dup {
			t.Errorf("%s and %s share connector %s", app.name, other, app.connector)
		}
		seen[app.connector] = app.name
		raw, err := os.ReadFile(filepath.Join("native", "plugin", app.name+".manifest"))
		if err != nil {
			t.Fatal(err)
		}
		if got := regexp.MustCompile(`<id>\s*(\d+)\s*</id>`).FindStringSubmatch(string(raw)); got == nil || got[1] != app.connector {
			t.Errorf("%s.manifest connector %v, installer expects %s", app.name, got, app.connector)
		}
	}
}

type manifestCar map[string]string // path -> manifest text

func (c manifestCar) run(cmd string, _ []byte, _ int) ([]byte, error) {
	if strings.HasPrefix(cmd, "find ") {
		var paths []string
		for p := range c {
			paths = append(paths, p)
		}
		return []byte(strings.Join(paths, "\n")), nil
	}
	return []byte(c[strings.TrimPrefix(cmd, "cat ")]), nil
}

func upstreamManifest(name, connector string) string {
	return "<plugin><name>" + name + "</name><type>App</type><config><dependencies><pluginAppConnector><type>Etch</type><id>" +
		connector + "</id></pluginAppConnector></dependencies></config></plugin>"
}

func appNamed(t *testing.T, name string) plugin {
	for _, app := range apps {
		if app.name == name {
			return app
		}
	}
	t.Fatalf("no app %s", name)
	return plugin{}
}

// Another plugin using the connector of an app we are NOT installing must not stop the install.
func TestCheckConnectorsOnlySelected(t *testing.T) {
	mboost := appNamed(t, "MBoost")
	car := manifestCar{root + "/Plugins/Other/Other.manifest": upstreamManifest("Other", mboost.connector)}
	if err := checkConnectors(car, []plugin{appNamed(t, "MCodes")}); err != nil {
		t.Fatalf("MCodes alone refused: %v", err)
	}
	if err := checkConnectors(car, []plugin{mboost}); err == nil || !strings.Contains(err.Error(), "already uses its iDrive slot") {
		t.Fatalf("MBoost next to a plugin with its connector: %v", err)
	}
}

// An app that moves to a new slot (here DPF, once on the slot Tyres has) is no clash when the same install replaces it;
// left on the car as it is, it still is one.
func TestCheckConnectorsAppThatMoves(t *testing.T) {
	mtyres, mdpf := appNamed(t, "MTyres"), appNamed(t, "MDPF")
	car := manifestCar{root + "/Plugins/MDPF/MDPF.manifest": upstreamManifest("MDPF", mtyres.connector)}
	if err := checkConnectors(car, []plugin{mtyres, mdpf}); err != nil {
		t.Fatalf("both installed together refused: %v", err)
	}
	if err := checkConnectors(car, []plugin{mtyres}); err == nil {
		t.Fatal("Tyres alone next to the old MDPF: allowed")
	}
}

// Every upstream app installed: installing all of ours is still allowed.
func TestCheckConnectorsNextToUpstream(t *testing.T) {
	car := manifestCar{}
	for _, c := range upstreamConnectors {
		name := "Up" + c
		car[root+"/Plugins/"+name+"/"+name+".manifest"] = upstreamManifest(name, c)
	}
	if err := checkConnectors(car, apps); err != nil {
		t.Fatalf("refused next to upstream: %v", err)
	}
}
