package win7

import (
	"bytes"
	"compress/zlib"
	"encoding/binary"
	"encoding/xml"
	"hash/crc32"
	"os"
	"path/filepath"
	"strings"

	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

// The first tiles of Windows 8.1's Start screen. Its shell keeps the tiles in
// appsFolder.itemdata-ms; while there is none it takes those of
// appsFolderLayout.bin, which Windows' setup makes from the edition's layout:
// compressed XML after a header of 16 bytes.

const (
	tileMedium = "square150x150"
	tileWide   = "wide310x150"
	tileSmall  = "square70x70"
	// tilesUser is the user's security ID in Wine: a layout with another is not taken.
	tilesUser = "S-1-5-21-0-0-0-1000"
)

type startTile struct {
	App   string `xml:"AppID,attr"`
	Size  string `xml:"size,attr"`
	Fence int    `xml:"FencePost,attr"`
}

type startGroup struct {
	Name  string      `xml:"name,attr,omitempty"`
	Tiles []startTile `xml:"tile"`
}

// startLayout is the file with GROUPS.
func startLayout(groups ...startGroup) []byte {
	type view struct {
		Name   string       `xml:"name,attr"`
		Groups []startGroup `xml:"group"`
	}
	text, err := xml.Marshal(struct {
		XMLName xml.Name `xml:"launcher"`
		Version int      `xml:"version,attr"`
		SID     string   `xml:"SID,attr"`
		View    view     `xml:"view"`
	}{Version: 2, SID: tilesUser, View: view{"Start", groups}})
	shellprefix.Must(err)
	plain := utf16Bytes(string(text) + "\x00")
	var packed bytes.Buffer
	w := zlib.NewWriter(&packed)
	_, err = w.Write(plain)
	shellprefix.Must(err)
	shellprefix.Must(w.Close())
	data := append([]byte(nil), "LMXL"...)
	data = binary.LittleEndian.AppendUint32(data, uint32(packed.Len()))
	data = binary.LittleEndian.AppendUint32(data, uint32(len(plain)))
	data = binary.LittleEndian.AppendUint32(data, crc32.ChecksumIEEE(packed.Bytes()))
	return append(data, packed.Bytes()...)
}

// firstTiles gives a Start screen without tiles of its own the desktop's, the
// file manager's and those of Windows' apps.
func firstTiles(p *prefix, assets string) bool {
	folder := filepath.Join(p.driveC(), "users", winerun.LoginName(), "AppData/Local/Microsoft/Windows")
	target := filepath.Join(folder, "appsFolderLayout.bin")
	if shellprefix.IsFile(target) || shellprefix.IsFile(filepath.Join(folder, "appsFolder.itemdata-ms")) {
		return false
	}
	main := startGroup{Tiles: []startTile{{"Microsoft.Windows.Desktop", tileWide, 0}, {"Microsoft.Windows.Explorer", tileMedium, 0},
		{strings.ToLower(settingsFamily + "!Microsoft.Windows.ImmersiveControlPanel"), tileMedium, 0}}}
	for _, pkg := range storePackages(assets) {
		for _, app := range pkg.manifest.Applications.Application {
			main.Tiles = append(main.Tiles, startTile{pkg.family + "!" + app.ID, tileMedium, 0})
		}
	}
	main.Tiles = append(main.Tiles, startTile{"Microsoft.Windows.ControlPanel", tileSmall, 0})
	shellprefix.Must(os.MkdirAll(folder, 0o777))
	shellprefix.Must(os.WriteFile(target, startLayout(main), 0o666))
	return true
}
