package extras

import (
	"os"
	"path/filepath"
	"strings"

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
	accountsStyle  = `C:\xp\useraccounts.css`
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
	// Parts of the pages, by their elements' ids, that Linux has nothing for: the
	// links to the stored network passwords and the password reset disk, the
	// password hint, and what an account loses with its password (encrypted
	// files, certificates).
	hiddenParts = []string{"idLaunchKeyring", "idBackupPW", "idHintLabel", "idHintInput", "idBottomText", "idResetWarning"}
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
	must(pyshutil.CopyFile(filepath.Join(assets, "useraccounts", accountsApplet), native))
	must(os.WriteFile(filepath.Join(prefix, "drive_c/xp/useraccounts.css"), []byte(accountsStyleSheet()), 0o666))
	folder := filepath.Join(prefix, "drive_c/windows/help")
	for _, name := range accountsHelp {
		if help := filepath.Join(assets, "useraccounts", name); pyshutil.IsFile(help) {
			must(os.MkdirAll(folder, 0o777))
			must(pyshutil.CopyFile(help, filepath.Join(folder, name)))
		}
	}
}

// accountsStyleSheet hides hiddenParts. XP's file stays as it is: this is
// Internet Explorer's own setting of a user's style sheet (Internet Options,
// Accessibility), which all its pages get; the ids are the applet's own.
func accountsStyleSheet() string {
	return "/* win4wine: the parts of XP's User Accounts that Linux has nothing for. */\r\n#" +
		strings.Join(hiddenParts, ", #") + " { display: none !important }\r\n"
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
	const styles = `HKCU\Software\Microsoft\Internet Explorer\Styles`
	r.Add(styles, "User Stylesheet", accountsStyle)
	r.Add(styles, "Use My Stylesheet", "1", "REG_DWORD")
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
