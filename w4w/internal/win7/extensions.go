package win7

import (
	"fmt"
	"os"
	"path/filepath"

	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/winerun"
)

// newShortcut is the class of the New menu's Create Shortcut wizard.
const newShortcut = "{ceefea1b-3e29-4ef1-b34c-fec79c4f70af}"

// sendTo: a new user's Send To folder, with what Windows writes into the
// files. Fax Recipient is left out: there is no fax service.
var sendTo = [][2]string{
	{"Compressed (zipped) Folder.ZFSendToTarget", "zip"}, {"Desktop (create shortcut).DeskLink", "DESKTOP"},
	{"Mail Recipient.MAPIMail", "MAIL"}, {"Documents.mydocs", ""},
}

func sendToINI() string {
	documents := "-34575"
	if shellVersion == "vista" {
		documents = "-9227"
	}
	return "[LocalizedFileNames]\r\nMail Recipient.MAPIMail=@sendmail.dll,-4\r\n" +
		"Desktop (create shortcut).DeskLink=@sendmail.dll,-21\r\n" +
		"Compressed (zipped) Folder.ZFSendToTarget=@zipfldr.dll,-10148\r\n" +
		"Documents.mydocs=@shell32.dll," + documents + "\r\n"
}

// extensions places the shell's extensions that Wine has no counterpart of
// (compressed folders, Send To's targets, the Security, Location and
// Previous Versions pages) and registers them for 64-bit and 32-bit
// programs. The access control editor stands before Wine's. appwiz.cpl
// stays out of system32, where Wine's has the programs' list: only the
// New menu's Shortcut asks for it.
func extensions(p *prefix, assets, user string) {
	source := pypath.Join(assets, "extensions")
	if !shellprefix.IsDir(source) {
		return
	}
	ui := uiLanguage(assets)
	digest := ""
	sides := []struct{ files, system, native, registry, regedit string }{
		{source, p.system(), "drive_c/w7/native", "registry-extensions.reg", "regedit"},
		{pypath.Join(source, "wow64"), filepath.Join(p.Path, "drive_c/windows/syswow64"), "drive_c/w7/wow64",
			"registry-extensions-wow64.reg", `C:\windows\syswow64\regedit.exe`}}
	for _, side := range sides {
		for _, path := range shellprefix.IterDir(side.files) {
			if !shellprefix.IsFile(path) {
				continue
			}
			name := filepath.Base(path)
			mui := pypath.Join(side.files, ui, name+".mui")
			switch name {
			case "aclui.dll":
				if target := filepath.Join(p.Path, side.native, name); !shellprefix.IsFile(target) {
					p.copy(path, mui, target)
				}
			case "appwiz.cpl":
				if side.native == "drive_c/w7/native" {
					p.copy(path, mui, filepath.Join(p.Path, "drive_c/w7/extensions", name))
				}
			default:
				p.place(path, filepath.Join(side.system, name))
				if shellprefix.IsFile(mui) {
					p.place(mui, filepath.Join(side.system, ui, name+".mui"))
				}
			}
		}
		digest += sha256Hex(readFile(pypath.Join(assets, side.registry))) + "\n"
	}
	markerPath := filepath.Join(p.Path, ".w7-extensions")
	if shellprefix.IsFile(markerPath) && shellprefix.ReadText(markerPath) == digest {
		return
	}
	fmt.Println("Registering compressed folders and the other shell extensions")
	defer p.stop()
	for _, side := range sides {
		p.timed(600, side.regedit, "/s", windowsPath(pypath.Join(assets, side.registry)))
	}
	p.reg(`HKCU\Software\Wine\DllOverrides`, "aclui", "native,builtin")
	const wizardFile = `C:\w7\extensions\appwiz.cpl`
	p.reg(`HKCU\Software\Wine\DllOverrides`, wizardFile, "native")
	wizard := `HKCR\CLSID\` + newShortcut
	p.regDefault(wizard, "New Shortcut Wizard", "REG_SZ")
	p.regDefault(wizard+`\InProcServer32`, wizardFile, "REG_SZ")
	p.reg(wizard+`\InProcServer32`, "ThreadingModel", "Apartment")
	p.reg(`HKCR\.lnk\ShellNew`, "Handler", newShortcut)
	// The shell keeps the New menu's list here and would show the new items the second time only.
	p.Try("reg", "delete", `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Discardable\PostSetup\ShellNew`, "/f")

	folder := filepath.Join(p.Path, "drive_c/users", user, "AppData/Roaming/Microsoft/Windows/SendTo")
	shellprefix.Must(os.MkdirAll(folder, 0o777))
	if ini := filepath.Join(folder, "desktop.ini"); !shellprefix.Exists(ini) {
		for _, f := range sendTo {
			if target := filepath.Join(folder, f[0]); !shellprefix.Exists(target) {
				shellprefix.WriteText(target, f[1])
			}
		}
		shellprefix.WriteText(ini, sendToINI())
		p.markSystem(shellprefix.WindowsC(folder, p.driveC()))
	}
	p.wait()
	shellprefix.WriteText(markerPath, digest)
}

func (p *prefix) extensions(assets string) { extensions(p, assets, winerun.LoginName()) }
