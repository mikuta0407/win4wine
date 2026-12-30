package extractnt4

import (
	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
)

const description351 = `Extract Windows NT 3.51's shell from your own CD image.

  w4w extract-nt351 SOURCE OUTPUT

SOURCE is a Windows NT Workstation 3.51 ISO (x86), or a folder with its I386
folder. Needs 7z and cabextract.`

// ExtractVersion351: bump when the extracted files change; setup extracts again.
const ExtractVersion351 = 2

var nt351 = edition{
	name: "Windows NT 3.51", command: "extract-nt351", version: ExtractVersion351,
	groups: []group{
		// data only: Wine's user32 reads the system icons from it. NT 3.51 has
		// them in winsrv.dll, whose window manager user32.dll only calls.
		{"resources", "winsrv.dll"},
		// for their icons: Wine has these programs (Write is a 16-bit one here)
		{"icons", "write.exe winhlp32.exe"},
		{"system32", `shell32.dll comctl32.dll comdlg32.dll moricons.dll cards.dll clb.dll ntctl3d.dll netui0.dll netui1.dll
			netui2.dll netrap.dll ulib.dll ureg.dll acledit.dll ntlanman.dll nddeapi.dll winmsd.dll olecli32.dll olesvr32.dll setupdll.dll t1instal.dll msgina.dll mmdriver.inf
			language.inf layout.inf keyboard.inf video.inf
			readme.wri network.wri printer.wri calc.exe cardfile.exe cdplayer.exe charmap.exe clipbrd.exe clock.exe cmd.exe control.exe
			freecell.exe mplay32.exe notepad.exe packgr32.exe pbrush.exe pifedit.exe printman.exe progman.exe regedt32.exe sndrec32.exe
			sndvol32.exe sol.exe taskman.exe terminal.exe winchat.exe winfile.exe winmine.exe winmsd.exe winver.exe`},
		{"cpl", "console.cpl cursors.cpl display.cpl main.cpl multimed.cpl"},
		{"screensavers", "logon.scr black16.scr scrnsave.scr ss3dfo.scr ssbezier.scr ssmarque.scr ssmyst.scr sspipes.scr ssstars.scr sstext3d.scr"},
		{"fonts", `roman.fon script.fon modern.fon arial.ttf arialbd.ttf arialbi.ttf ariali.ttf cour.ttf courbd.ttf courbi.ttf couri.ttf
			lucon.ttf l_10646.ttf times.ttf timesbd.ttf timesbi.ttf timesi.ttf wingding.ttf symbol.ttf symbole.fon sserife.fon serife.fon
			coure.fon smalle.fon vgasys.fon vgafix.fon vgaoem.fon dosapp.fon sseriff.fon seriff.fon courf.fon smallf.fon symbolf.fon 8514sys.fon
			8514fix.fon 8514oem.fon`},
		{"inf", "partial.inf pointer.inf multimed.inf initial.inf"},
	},
	required: []string{"system32/progman.exe", "system32/taskman.exe", "system32/shell32.dll", "system32/comctl32.dll", "system32/comdlg32.dll",
		"resources/winsrv.dll", "cpl/main.cpl", "user.reg", "machine.reg"},
	program: "system32/progman.exe",
	userKeys: []string{"Console", `Control Panel\Color Schemes`, `Control Panel\Colors`, `Control Panel\Current`, `Control Panel\Cursors`,
		`Control Panel\Custom Colors`, `Control Panel\Desktop`, `Control Panel\IOProcs`, `Control Panel\Keyboard`, `Control Panel\Mouse`,
		`Control Panel\Patterns`, `Control Panel\Screen Saver.3DFlyingObj`, `Control Panel\Screen Saver.3DPipes`,
		`Control Panel\Screen Saver.Bezier`, `Control Panel\Screen Saver.Marquee`, `Control Panel\Screen Saver.Mystify`,
		`Control Panel\Screen Saver.Stars`, `Control Panel\Sound`, `Control Panel\Sounds`, `Keyboard Layout`, `Software\Microsoft\Clock`,
		`Software\Microsoft\File Manager`, `Software\Microsoft\RegEdt32`, `Software\Microsoft\Terminal`, `Software\Microsoft\Windows Help`,
		`Software\Microsoft\Windows NT\CurrentVersion\Extensions`, `Software\Microsoft\Windows NT\CurrentVersion\Program Manager`,
		`UNICODE Program Groups`},
	classes: []string{"AVIFile", "crdfile", "helpfile", "MIDFile", "MPlayer", "Package", "PBrush", "regedit", "SoundRec", "trmfile", "txtfile", "wrifile"},
	machineKeys: []string{`Windows NT\CurrentVersion\IniFileMapping\Clock.ini`, `Windows NT\CurrentVersion\IniFileMapping\control.ini`,
		`Windows NT\CurrentVersion\IniFileMapping\regedt32.ini`, `Windows NT\CurrentVersion\IniFileMapping\win.ini`,
		`Windows NT\CurrentVersion\IniFileMapping\winfile.ini`},
}

// Main351 runs `w4w extract-nt351 SOURCE OUTPUT`.
func Main351(args []string) int {
	p := argparse.New("w4w extract-nt351", description351)
	p.Positional("source", argparse.Arg{Help: "the Windows NT 3.51 ISO, or a folder with its I386 folder"})
	p.Positional("output", argparse.Arg{})
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report("w4w extract-nt351", failure)
	}
	run(nt351, ns.String("source"), ns.String("output"))
	return 0
}
