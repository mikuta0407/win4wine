package win7

import (
	"encoding/base64"
	"fmt"
	"hash/crc32"
	"os"
	"path/filepath"
	"regexp"
	"strings"

	"win4wine/w4w/internal/shellprefix"
)

// linuxComputer is the computer whose services are systemd's (patch 0643).
const linuxComputer = "Linux"

// consoleVersion: bump when servicesConsole makes another file.
const consoleVersion = "1"

var (
	consoleNode   = regexp.MustCompile(`(?s)[ \t]*<Node ID="(\d+)"[^>]*CLSID="\{58221C66-EA27-11CF-ADCF-00AA00A80033\}"[^>]*>.*?</Node>[ \t]*\r?\n`)
	consoleRoot   = regexp.MustCompile(`<Node ID="(\d+)"`)
	consoleStream = regexp.MustCompile(`<Stream BinaryRefIndex="(\d+)"/>`)
	consoleName   = regexp.MustCompile(`<String Name="Name" ID="(\d+)"/>`)
	consoleNext   = regexp.MustCompile(`NextAvailable="(\d+)"`)
	consoleBinary = regexp.MustCompile(`(?s)<Binary(?: [^>]*)?>(.*?)</Binary>`)
	consoleTop    = regexp.MustCompile(`(<BookMark Name="RootNode" NodeID=")\d+(")`)
	consoleWidth  = regexp.MustCompile(`ScopePaneWidth="\d+"`)
)

// linuxServices adds the services of the computer "Linux" to a Services
// console (services.msc), next to those of the local computer. What it returns
// is what the management console keeps for a user who changed a console: the
// whole console and the checksum of the original.
func linuxServices(original []byte) (string, bool) {
	text := string(original)
	place := consoleNode.FindStringSubmatchIndex(text)
	root := consoleRoot.FindStringSubmatch(text)
	next := consoleNext.FindStringSubmatch(text)
	if place == nil || root == nil || next == nil || strings.Count(text, "</MMC_ConsoleFile>") != 1 ||
		strings.Count(text, "</BinaryStorage>") != 1 {
		return "", false
	}
	node, id := text[place[0]:place[1]], text[place[2]:place[3]]
	stream, name := consoleStream.FindStringSubmatch(node), consoleName.FindStringSubmatch(node)
	if stream == nil || name == nil || root[1] == id {
		return "", false
	}
	binaries := consoleBinary.FindAllStringSubmatch(text, -1)
	var index int
	fmt.Sscan(stream[1], &index)
	if index >= len(binaries) {
		return "", false
	}
	// The snap-in's settings end with the computer's name: its length in bytes and the text.
	settings, err := base64.StdEncoding.DecodeString(strings.Join(strings.Fields(binaries[index][1]), ""))
	if err != nil || !strings.HasSuffix(string(settings), "\x02\x00\x00\x00\x00\x00") {
		return "", false
	}
	computer := utf16Bytes(linuxComputer + "\x00")
	settings = append(settings[:len(settings)-6], byte(len(computer)), 0, 0, 0)
	settings = append(settings, computer...)

	label := regexp.MustCompile(`([ \t]*)<String ID="` + name[1] + `" Refs="\d+">[^<]*</String>\r?\n`)
	labels := label.FindAllStringIndex(text, -1)
	if len(labels) != 1 {
		return "", false
	}
	const otherID = "1000" // no console of Windows has so many nodes
	other := strings.Replace(node, `<Node ID="`+id+`"`, `<Node ID="`+otherID+`"`, 1)
	other = strings.Replace(other, name[0], `<String Name="Name" ID="`+next[1]+`"/>`, 1)
	other = strings.Replace(other, stream[0], fmt.Sprintf(`<Stream BinaryRefIndex="%d"/>`, len(binaries)), 1)

	var number int
	fmt.Sscan(next[1], &number)
	// from the end to the beginning: the places before stay as they are
	text = strings.Replace(text, "</MMC_ConsoleFile>",
		fmt.Sprintf("  <SourceChecksum>%d</SourceChecksum>\n</MMC_ConsoleFile>", crc32.ChecksumIEEE(original)), 1)
	text = strings.Replace(text, "</BinaryStorage>",
		"  <Binary>\n"+base64.StdEncoding.EncodeToString(settings)+"\n    </Binary>\n  </BinaryStorage>", 1)
	text = text[:labels[0][1]] + `        <String ID="` + next[1] + `" Refs="1">Services (` + linuxComputer + ")</String>\n" + text[labels[0][1]:]
	text = strings.Replace(text, next[0], fmt.Sprintf(`NextAvailable="%d"`, number+1), 1)
	text = text[:place[1]] + other + text[place[1]:]
	text = consoleTop.ReplaceAllString(text, "${1}"+root[1]+"${2}")
	return consoleWidth.ReplaceAllString(text, `ScopePaneWidth="190"`), true
}

// servicesConsole gives the user a Services console with two computers: the
// local one, with Wine's services, and Linux, with systemd's. The management
// console looks for a user's own copy of a console by itself; Windows' file
// stays as it is. A copy that the user has changed since is left alone.
func servicesConsole(p *prefix, user string) {
	original := filepath.Join(p.system(), "services.msc")
	if !shellprefix.IsFile(original) || !shellprefix.IsFile(filepath.Join(p.system(), "mmc.exe")) {
		return
	}
	data := readFile(original)
	marker := filepath.Join(p.Path, ".w7-services-console")
	digest := consoleVersion + " " + sha256Hex(data) + "\n"
	if shellprefix.IsFile(marker) && shellprefix.ReadText(marker) == digest {
		return
	}
	if text, ok := linuxServices(data); ok {
		folder := filepath.Join(p.Path, "drive_c/users", user, "AppData/Roaming/Microsoft/MMC")
		shellprefix.Must(os.MkdirAll(folder, 0o777))
		shellprefix.WriteText(filepath.Join(folder, "services"), text)
	}
	shellprefix.WriteText(marker, digest)
}
