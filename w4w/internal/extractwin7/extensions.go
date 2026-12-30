package extractwin7

// The shell's extensions that Windows has as DLLs of their own.

// extensions: compressed (zipped) folders; Send To's Desktop, Mail Recipient
// and Documents, the last with a library folder's Location page; the
// Security page with the access control editor, and the Previous Versions
// page. appwiz.cpl is there for the Create Shortcut wizard only, under the
// shell's own folder (Wine's appwiz.cpl has the programs' list).
var extensions = []string{"zipfldr.dll", "sendmail.dll", "mydocs.dll", "rshx32.dll", "aclui.dll", "twext.dll", "appwiz.cpl"}

// extensionComponents: their registrations (registry-extensions.reg, and
// registry-extensions-wow64.reg for 32-bit programs' file dialogs), but
// appwiz.cpl's.
var extensionComponents = []string{"microsoft-windows-zipfldr", "microsoft-windows-sendmail", "microsoft-windows-mydocs",
	"microsoft-windows-acluifilefoldertool", "microsoft-windows-twext"}

// The Control Panel's Notification Area Icons, which the taskbar's settings
// open. Vista has them among those settings.
const (
	trayIcons          = "taskbarcpl.dll"
	trayIconsComponent = "microsoft-windows-taskbarcpl"
)

func settingsFiles() []string {
	if vista {
		return settings
	}
	return append(append([]string{}, settings...), trayIcons)
}

func settingsParts() []string {
	if vista {
		return settingsComponents
	}
	return append(append([]string{}, settingsComponents...), trayIconsComponent)
}
