package main

import (
	"fmt"
	"regexp"
	"strconv"
	"strings"
)

type panel struct{ width, height int }

var (
	touchCoding  = regexp.MustCompile(`(?im)^#Coded is:[^\r\n]*\btouch_screen\b`)
	position     = regexp.MustCompile(`<property id="(9|10|20|21)" value="([0-9]+)"`)
	previewState = regexp.MustCompile(`modelType="StatePreview"[^>]*\bpreviewState="([0-9]+)"`)
	hmiState     = regexp.MustCompile(`(?s)<hmiState id="([0-9]+)"[^>]*>.*?</hmiState>`)
	originalSize = regexp.MustCompile(`original size:\s*x=([0-9]{3,4}),\s*y=([0-9]{3,4})\b`)
)

// screenCommand asks for the layer iDrive draws on. LayerManagerControl does not start without the library path (every
// saved report until 2026-12-21: "Could not load library libilmClient.cpp-ne.so.1"). Not "get screen": the owner's car
// calls its screen 800x480 while iDrive draws at 1280x480.
const screenCommand = "LD_LIBRARY_PATH=/opt/sys/lib:/fs/sda0/opt/sys/lib:/lib:/fs/sda0/lib:/usr/lib " +
	"/opt/sys/bin/LayerManagerControl get layer 0x80000000 2>&1"

// readPanel: the layer's size ("original size: x=1440, y=540"); only a size the installer supports counts.
func readPanel(output []byte) panel {
	match := originalSize.FindSubmatch(output)
	if match == nil {
		return panel{}
	}
	width, _ := strconv.Atoi(string(match[1]))
	height, _ := strconv.Atoi(string(match[2]))
	if p := (panel{width, height}); p.supported() {
		return p
	}
	return panel{}
}

func (p panel) String() string {
	if p.width == 0 || p.height == 0 {
		return "Unknown"
	}
	return fmt.Sprintf("%d × %d", p.width, p.height)
}

func (p panel) automatic() bool {
	return p == (panel{1280, 480}) || p == (panel{1440, 540}) || p == (panel{800, 480})
}

func (p panel) supported() bool {
	return p.width >= 800 && p.width <= 1920 && p.height >= 480 && p.height <= 720 &&
		p.width*3 >= p.height*5 && p.width <= p.height*3
}

func manualPanel(value string) panel {
	w, h, _ := strings.Cut(value, "x")
	width, widthErr := strconv.Atoi(w)
	height, heightErr := strconv.Atoi(h)
	if widthErr != nil || heightErr != nil {
		return panel{}
	}
	return panel{width, height}
}

// The bundled XML uses a 1280×480 canvas. Scale only explicit geometry,
// preserving the native menu controls, text sizing, model IDs and actions.
func scaleLayout(xml []byte, name string, p panel) []byte {
	xScale, yScale := p.width, p.height
	if name != "Airplay" {
		// Every app's screen program puts its picture as large as fits, never stretched, centred (screen_layer.h
		// sl_fit_region); the pages' touch areas must sit on it. Stretched instead (all but four apps until
		// 2026-12-23), touch pressed the wrong button on a screen that is not 8:3. Airplay has neither.
		xScale = min(xScale, p.height*1280/480)
		yScale = min(yScale, p.width*480/1280)
	}
	// The iDrive list's hover preview card (the hmiState a StatePreview model names) is not scaled with the pages.
	// On every screen it is 0.69 of its size (549x484 -> 379x334): on Josh's 1440x540 750Li about 364 px are left
	// (GitHub issue 6), on a 440i NBTevo_Y at 1280x480 about 390 px (GitHub issue 19, "STROBE" was cut).
	keep := map[string]bool{}
	for _, m := range previewState.FindAllSubmatch(xml, -1) {
		keep[string(m[1])] = true
	}
	var out []byte
	rest := xml
	for _, span := range hmiState.FindAllSubmatchIndex(xml, -1) {
		if !keep[string(xml[span[2]:span[3]])] {
			continue
		}
		done := len(xml) - len(rest)
		out = append(out, scaleProperties(xml[done:span[0]], p, xScale, yScale)...)
		out = append(out, previewCard(xml[span[0]:span[1]], p)...)
		rest = xml[span[1]:]
	}
	return append(out, scaleProperties(rest, p, xScale, yScale)...)
}

// previewCard: the preview card's geometry, 0.69 of its size on every screen.
func previewCard(xml []byte, p panel) []byte {
	return position.ReplaceAllFunc(xml, func(property []byte) []byte {
		match := position.FindSubmatch(property)
		value, _ := strconv.Atoi(string(match[2]))
		return fmt.Appendf(nil, `<property id="%s" value="%d"`, match[1], (value*69+50)/100)
	})
}

func scaleProperties(xml []byte, p panel, xScale, yScale int) []byte {
	if p == (panel{1280, 480}) { // the bundled canvas: unchanged
		return xml
	}
	return position.ReplaceAllFunc(xml, func(property []byte) []byte {
		match := position.FindSubmatch(property)
		id := string(match[1])
		value, _ := strconv.Atoi(string(match[2]))
		switch id {
		case "9", "20":
			value = (value*xScale + 640) / 1280
			if id == "20" {
				value += (p.width - xScale) / 2
			}
		case "10", "21":
			value = (value*yScale + 240) / 480
			if id == "21" {
				value += (p.height - yScale) / 2
			}
		}
		return fmt.Appendf(nil, `<property id="%s" value="%d"`, id, value)
	})
}
