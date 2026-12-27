package extras

import (
	"bytes"
	"os"
	"path/filepath"

	"win4wine/w4w/internal/pyshutil"
	"win4wine/w4w/internal/xpprefix"
)

// XP's User Accounts (assets/useraccounts): nusrmgr.cpl, an HTML application in
// mshta.exe (assets/ie), over the Linux users (xp-explorer/helpers/useraccounts.c).
// Without both, Control Panel has our own nusrmgr.cpl (linuxusers.c).
const (
	accountsApplet = "nusrmgr.cpl"
	htmlHost       = "mshta.exe"
	accountsDLL    = `C:\xp\bin\useraccounts.dll`
	appletLibrary  = "{A5064420-D541-11D4-9523-00B0D022CA64}"
)

var (
	// Its help, and what that takes its styles and scripts from.
	accountsHelp = []string{"nusrmgr.chm", "ntshared.chm"}
	// nusrmgr.cpl's own classes that its pages use. Not
	// UserAccounts.PassportManager: without it the pages leave out the .NET
	// Passport tasks.
	appletClasses = [][2]string{{"UserAccounts.CommonDialog", "{A5064422-D541-11D4-9523-00B0D022CA64}"},
		{"UserAccounts.Toolbar", "{A5064426-D541-11D4-9523-00B0D022CA64}"}}
	// useraccounts.dll's, under the names of XP's shgina.dll's.
	accountClasses = [][2]string{{"Shell.Users", "{0B8D3F52-6A0E-4C1B-9D57-2E7C41A836E1}"},
		{"Shell.User", "{0B8D3F53-6A0E-4C1B-9D57-2E7C41A836E1}"},
		{"Shell.LocalMachine", "{0B8D3F54-6A0E-4C1B-9D57-2E7C41A836E1}"}}
	// Links of the pages to what is not here: the stored network passwords and
	// the password reset disk (keymgr.dll), by their elements' ids; and the help
	// on .NET Passport, password hints and that disk, by its topics.
	deadLinks  = []string{"idLaunchKeyring", "idBackupPW"}
	deadTopics = []string{"HelpPassport.htm", "HelpCreateHint.htm", "HelpRecoverPassword.htm"}
	// The scripts' texts about what another's account loses with its password
	// (encrypted files, certificates, stored passwords) and the password reset
	// disk: none of it is so for a Linux user.
	deadTexts = []string{"L_Personal_Message", "L_Pro_Message", "L_Backup_Message", "L_NoBackup_Message"}
)

// hasUserAccounts is whether XP's User Accounts was extracted, and mshta.exe
// with the Internet Explorer that it needs.
func hasUserAccounts(assets string) bool {
	for _, path := range []string{"useraccounts/" + accountsApplet, "ie/" + htmlHost, "ie/mshtml.dll"} {
		if !pyshutil.IsFile(filepath.Join(assets, path)) {
			return false
		}
	}
	return true
}

func copyUserAccounts(assets, prefix string) {
	native := filepath.Join(prefix, "drive_c/xp/native", accountsApplet)
	if !hasUserAccounts(assets) {
		must(pyshutil.Unlink(native))
		return
	}
	data, err := os.ReadFile(filepath.Join(assets, "useraccounts", accountsApplet))
	must(err)
	trimPages(data)
	must(os.WriteFile(native, data, 0o666))
	folder := filepath.Join(prefix, "drive_c/windows/help")
	for _, name := range accountsHelp {
		if help := filepath.Join(assets, "useraccounts", name); pyshutil.IsFile(help) {
			must(os.MkdirAll(folder, 0o777))
			must(pyshutil.CopyFile(help, filepath.Join(folder, name)))
		}
	}
}

// trimPages takes out of the applet's pages, in DATA, the links that lead
// nowhere here, and the password hints, which Linux does not have. The pages
// are plain text among the file's resources: what goes is overwritten with
// spaces, so that every size and offset stays. What is not found stays as it is.
func trimPages(data []byte) {
	for _, id := range deadLinks {
		blankAll(data, "id="+id, "DIV", "")
	}
	for _, topic := range deadTopics {
		blankAll(data, "LaunchHelp('"+topic+"')", "TABLE", "")
	}
	// The scripts still set the hint's two elements, which stay, unseen.
	blankAll(data, "<LABEL id=idHintLabel", "DIV",
		`<DIV style="display:none"><A id=idHintDefn></A><INPUT id=idHintInput></DIV>`)
	blankAll(data, "id=idBottomText", "DIV", "")
	for _, name := range deadTexts {
		emptyText(data, name)
	}
}

// emptyText makes each string that a script gives the variable NAME empty.
func emptyText(data []byte, name string) {
	start := []byte("var " + name + ` = "`)
	for from := 0; ; {
		at := bytes.Index(data[from:], start)
		if at < 0 {
			return
		}
		from += at + len(start)
		end := bytes.Index(data[from:], []byte(`";`))
		if end < 0 || end > 1024 || bytes.IndexByte(data[from:from+end], '\n') >= 0 {
			continue
		}
		// "" and spaces before the semicolon.
		data[from] = '"'
		if end == 0 {
			continue
		}
		for i := from + 1; i <= from+end; i++ {
			data[i] = ' '
		}
	}
}

// blankAll replaces each TAG element that holds MARK, in its own tag or before
// any other TAG in it, with INSTEAD and spaces.
func blankAll(data []byte, mark, tag, instead string) {
	for from := 0; ; {
		at := bytes.Index(data[from:], []byte(mark))
		if at < 0 {
			return
		}
		at += from
		from = at + len(mark)
		start := bytes.LastIndex(data[:at], []byte("<"+tag))
		if start < 0 || at-start > 400 {
			continue
		}
		end := elementEnd(data, start, tag)
		if end < from || end-start < len(instead) {
			continue
		}
		copy(data[start:end], instead)
		for i := start + len(instead); i < end; i++ {
			data[i] = ' '
		}
		from = end
	}
}

// elementEnd is where the TAG element at START ends, or -1.
func elementEnd(data []byte, start int, tag string) int {
	open, closed := []byte("<"+tag), []byte("</"+tag+">")
	depth, at := 0, start
	for at < len(data) && at-start < 4096 {
		switch {
		case bytes.HasPrefix(data[at:], closed):
			depth--
			at += len(closed)
			if depth == 0 {
				return at
			}
		case bytes.HasPrefix(data[at:], open) && at+len(open) < len(data) && (data[at+len(open)] == ' ' || data[at+len(open)] == '>'):
			depth++
			at += len(open)
		case data[at] == 0:
			return -1
		default:
			at++
		}
	}
	return -1
}

// userAccountsRegistry is the classes of the pages, and what mshta.exe loads.
func userAccountsRegistry() *xpprefix.Reg {
	r := xpprefix.NewReg()
	applet := `C:\windows\system32\` + accountsApplet
	r.Add(`HKCR\TypeLib\`+appletLibrary+`\1.0`, def, accountsApplet)
	r.Add(`HKCR\TypeLib\`+appletLibrary+`\1.0\0\win32`, def, applet)
	class := func(name, clsid, path string) {
		key := `HKCR\CLSID\` + clsid
		r.Add(key, def, name)
		r.Add(key+`\InprocServer32`, def, path)
		r.Add(key+`\InprocServer32`, "ThreadingModel", "Apartment")
		r.Add(`HKCR\`+name+`\CLSID`, def, clsid)
	}
	for _, c := range appletClasses {
		class(c[0], c[1], applet)
		r.Add(`HKCR\CLSID\`+c[1]+`\TypeLib`, def, appletLibrary)
	}
	for _, c := range accountClasses {
		class(c[0], c[1], accountsDLL)
	}
	// Without its type, Internet Explorer 6 does not draw an .ico picture.
	r.Add(`HKCR\.ico`, "Content Type", "image/x-icon")
	// Nor does it run the pages' components (.htc), which take the theme's style
	// sheet and answer the keyboard and the mouse.
	const component = "text/x-component"
	r.Add(`HKCR\.htc`, "Content Type", component)
	r.Add(`HKCR\MIME\Database\Content Type\`+component, "CLSID", "{3050f4f8-98b5-11cf-bb82-00aa00bdce0b}")
	r.Add(`HKCR\MIME\Database\Content Type\`+component, "Extension", ".htc")
	// Internet Explorer 6's engine and XP's shell DLLs, as in iexplore.exe; and
	// themeui, which tells the pages the theme whose colors they take.
	for _, dll := range concat(xpprefix.Native, xpprefix.IENative, []string{"themeui"}) {
		value := "native"
		if dll == "mlang" {
			// XP's compares the names of all fonts with each other: with the 1500
			// families of a Linux system the window takes 17 s more to open.
			value = "builtin"
		}
		r.Add(`HKCU\Software\Wine\AppDefaults\`+htmlHost+`\DllOverrides`, dll, value)
	}
	return r
}
