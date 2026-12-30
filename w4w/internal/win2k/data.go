// The data tables of `w4w win2k`, each under its Python name.

package win2k

// WEBVIEW_DLLS
var webviewDlls = []string{"urlmon", "wininet", "mshtmled", "jscript", "vbscript", "msls31", "mlang"}

// SHELL_DLLS.
//
// Loaded natively by w2k-explorer.exe only; Wine has builtin modules of these names.
var shellDlls = []string{"shell32", "browseui", "shdocvw", "shlwapi", "comctl32", "shdoclc"}

// EXTRA_DLLS.
//
// Windows 2000-only modules (no Wine builtin of the name): the shell loads them by name.
var extraDlls = []string{"msgina", "webvw", "mydocs", "linkinfo", "browselc"}

// CPLS.
//
// The control panel applets of a default Windows 2000 Professional
// install (`w4w extract-win2k`'s 'cpl' group, without the extension).
// They are hosted by name -- control.exe, rundll32's Control_RunDLL or
// the shell's own enumeration -- and Wine has builtins of some of the
// same names, which the loader prefers over the staged files unless an
// override says native (measured: control.exe loads the builtin
// desk.cpl and shows Wine's display settings, never the genuine one).
var cpls = []string{"access", "appwiz", "desk", "hdwwiz", "inetcpl", "intl", "irprops", "joy", "main", "mmsys", "ncpa", "odbccp32", "powercfg", "sticpl", "sysdm", "telephon", "timedate", "wuaucpl"}

// WINE_CPLS.
//
// Applets Wine's builtin serves instead of the staged genuine file
// (H60). The genuine appwiz.cpl renders nothing without an HTA host
// (Wine's mshta.exe is a stub; the host is an unimplemented
// subsystem, kept open), and the genuine joy.cpl stops at its
// missing support files, while Wine's joy.cpl is the controller
// settings surface itself (device lists for DirectInput, XInput
// and Windows.Gaming.Input, enable/disable, the SDL and hidraw
// switches). Wine's builtin dialog completes the operations in
// both cases -- install, list, modify and remove for appwiz --
// and both render in Japanese. The genuine files stay staged
// (they are what the folder enumerates by name); the loader
// override below selects the builtin. Direction given by the
// user, 2026-11-17: complete in the Windows 2000 UI where
// possible, and where not, surface Wine's own UI.
var wineCpls = []string{"appwiz", "joy"}

// CPL_DLLS.
//
// DLLs the applets import, staged beside them: intl needs syssetup
// (which itself needs sfcfiles), main and mmsys need devmgr, powercfg
// needs batmeter (and powrprof: Wine's builtin, with Wine patch 0295).
// inetcplc is inetcpl's MUI satellite (its dialog templates live
// there), gcdef and vjoy are joy's support files; the applets load
// all three by name from the system directory.
// sysdm loads sigtab by name for the Driver Signing dialog.
var cplDlls = []string{"syssetup", "devmgr", "dmocx", "netid", "batmeter", "sfcfiles", "mfc42u", "odbccp32", "odbcint", "inetcplc", "gcdef", "vjoy", "sigtab"}

// CPL_FILES.
//
// Plain files an applet reads from the system directory when it
// opens: mmsys's drivers page is built from mmdriver.inf and the
// applet reports the file missing when it is not there.
var cplFiles = []string{"mmdriver.inf"}

// MENU_RESOURCE_DLLS.
//
// A pure resource DLL the Start menu's Set Program Access and Defaults
// shortcut takes its icon from (see SHORTCUT_DEFS); it is read as data
// only, so like CPL_FILES it is staged straight from the assets.
var menuResourceDlls = []string{"sp3res.dll"}

// FONT_FILES.
//
// The genuine install's full font set (`w4w extract-win2k`'s 'fonts'
// group): every file its Fonts registry key names, plus marlett.ttf
// and app932.fon, which the system loads by file name. Staged into
// the Fonts folder by stage_components(); a face the shell or an
// application names that is missing renders in a host substitute
// with different glyphs.
var fontFiles = []string{"8514fix.fon", "8514oem.fon", "8514sys.fon", "app850.fon", "app932.fon", "arial.ttf", "arialbd.ttf", "arialbi.ttf", "ariali.ttf", "ariblk.ttf", "cga40850.fon", "cga40woa.fon", "cga80850.fon", "cga80woa.fon", "comic.ttf", "comicbd.ttf", "cour.ttf", "courbd.ttf", "courbi.ttf", "coure.fon", "courf.fon", "couri.ttf", "dosapp.fon", "ega40850.fon", "ega40woa.fon", "ega80850.fon", "ega80woa.fon", "georgia.ttf", "georgiab.ttf", "georgiai.ttf", "georgiaz.ttf", "impact.ttf", "j8514fix.fon", "j8514oem.fon", "j8514sys.fon", "jsmalle.fon", "jsmallf.fon", "jvgafix.fon", "jvgasys.fon", "l_10646.ttf", "lucon.ttf", "marlett.ttf", "micross.ttf", "modern.fon", "msgothic.ttc", "msmincho.ttc", "pala.ttf", "palab.ttf", "palabi.ttf", "palai.ttf", "roman.fon", "script.fon", "serife.fon", "seriff.fon", "smalle.fon", "smallf.fon", "sserife.fon", "sseriff.fon", "symbol.ttf", "symbole.fon", "tahoma.ttf", "tahomabd.ttf", "times.ttf", "timesbd.ttf", "timesbi.ttf", "timesi.ttf", "trebuc.ttf", "trebucbd.ttf", "trebucbi.ttf", "trebucit.ttf", "verdana.ttf", "verdanab.ttf", "verdanai.ttf", "verdanaz.ttf", "vga850.fon", "vga860.fon", "vga863.fon", "vga865.fon", "vga932.fon", "vgafix.fon", "vgaoem.fon", "vgasys.fon", "webdings.ttf", "wingding.ttf"}

// APP_FILES.
//
// The programs the Start menu names that live in the system
// directory (`w4w extract-win2k`'s 'system32' group), with the card
// library the two card games share and the management console's
// snap-in libraries.
var appFiles = []string{"accwiz.exe", "calc.exe", "cards.dll", "cdplayer.exe", "charmap.exe", "cleanmgr.exe", "cmd.exe", "compmgmt.msc", "devmgmt.msc", "dfrg.msc", "DfrgRes.dll", "dfrgsnap.dll", "dfrgui.dll", "dfrgfat.exe", "dfrgntfs.exe", "els.dll", "eudcedit.exe", "eventvwr.msc", "filemgmt.dll", "freecell.exe", "magnify.exe", "mmc.exe", "mmcndmgr.dll", "mobsync.exe", "mspaint.exe", "mycomput.dll", "notepad.exe", "ntbackup.exe", "odbcad32.exe", "osk.exe", "perfmon.msc", "secpol.msc", "services.msc", "sndrec32.exe", "sndvol32.exe", "sol.exe", "sysmon.ocx", "taskmgr.exe", "tlntadmn.exe", "utilman.exe", "winmine.exe", "wsecedit.dll", "wupdmgr.exe", "gpedit.dll", "gptext.dll", "fdeploy.dll", "appmgmts.dll", "scesrv.dll", "gpedit.msc", "catsrv.dll", "catsrvut.dll", "catsrvps.dll", "mfcsubs.dll", "comsnap.dll", "clbcatq.dll", "clbcatex.dll", "colbact.dll", "comrepl.dll", "mtxex.dll", "mtxlegih.dll", "comuid.dll", "mtxclu.dll", "msdtcui.dll", "msdtclog.dll", "msdtcprx.dll", "mfc42.dll", "inetcomm.dll", "msident.dll", "msidntld.dll", "icfgnt5.dll", "dataclen.dll", "occache.dll", "internat.exe", "indicdll.dll", "stobject.dll", "webcheck.dll"}

// OPTIONAL_APP_FILES.
//
// Placed with APP_FILES when the media has them, never required.
// mmcbase.dll comes with MMC 2.0 and later (an update to Windows 2000);
// stock SP4 media has MMC 1.2, whose mmc.exe does not load it.
// taskmgr.exe, mfc40.dll and console.dll (the console windows' Properties and Defaults;
// Wine's own dialog opens without it) were added later: what was unpacked before has none.
var optionalAppFiles = []string{"mmcbase.dll", "taskmgr.exe", "mfc40.dll", "console.dll"}

// WMP_FILES.
//
// Windows Media Player 6.4's system side (`w4w extract-win2k`'s
// 'system32' group): the player executable in Program Files imports
// msdxm.ocx from the system directory directly, so without these
// files it does not start at all (measured: loader status
// c0000135). WMP_REGISTER is the subset registrations() hands to
// regsvr32, as the component's setup does.
var wmpFiles = []string{"msdxm.ocx", "dxmasf.dll", "strmdll.dll", "asfsipc.dll", "drmclien.dll", "drmstor.dll", "dxmrtp.dll", "msdxmlc.dll", "winstrm.dll", "l3codecx.ax", "mpg4ds32.ax"}

// WMP_REGISTER
var wmpRegister = []string{"msdxm.ocx", "dxmasf.dll", "l3codecx.ax", "mpg4ds32.ax"}

// MMC_REGISTER.
//
// strmdll.dll is staged (WMP_FILES) but not registered: the
// genuine file exports no DllRegisterServer, so regsvr32 can
// never succeed on it. It sat in this list failing silently
// until registrations learned to fail the stage (H48).
// The management console's node manager and snap-in libraries are
// COM servers: without their registration mmc.exe starts but every
// console fails (first "Mmcndmgr.dll is not registered", then "the
// snap-in could not be initialized" per console). Genuine setup
// registers them; the prefix does the same.
var mmcRegister = []string{"mmcndmgr.dll", "els.dll", "filemgmt.dll", "dfrgsnap.dll", "devmgr.dll", "dmocx.dll", "dfrgui.dll", "wsecedit.dll", "mycomput.dll", "sysmon.ocx", "gpedit.dll", "catsrvut.dll", "comsnap.dll", "clbcatq.dll", "comuid.dll", "msdtcui.dll", "catsrv.dll"}

// OE_REGISTER.
//
// Outlook Express's COM servers self-register the same way: the
// identity manager (msident.dll, which also needs its satellite
// msidntld.dll beside it to load at all), the mail/news engine's
// font cache and friends (inetcomm.dll), and the message store's
// database session (directdb.dll, in Common Files\System). Without
// them msimn.exe stops in turn on each: identity logon, then the
// store open (0x80040154), then the font cache. Measured 2026-11-16.
var oeRegister = []string{`C:\windows\system32\msident.dll`, `C:\windows\system32\inetcomm.dll`, `C:\Program Files\Common Files\System\directdb.dll`}

// MSINFO_REGISTER.
//
// The system information console's snap-in lives in msinfo32.dll
// (CLSID {45AC8C63-...}: unregistered, MMC reports the snap-in
// could not be initialized), and its Internet Explorer tool in
// ieinfo5.ocx; both are staged beside msinfo32.exe and register
// the same way.
var msinfoRegister = []string{`C:\Program Files\Common Files\Microsoft Shared\MSInfo\msinfo32.dll`, `C:\Program Files\Common Files\Microsoft Shared\MSInfo\ieinfo5.ocx`}

// CLEANMGR_REGISTER.
//
// Disk Cleanup's handlers self-register: dataclen.dll writes its
// cleaner classes (the data-driven cleaner, the Compress old files
// cleaner, the Content Indexer cleaner and the property bags) and
// four of the VolumeCaches entries, occache.dll the Downloaded
// Program Files cleaner class. registrations() plants the
// remaining VolumeCaches entries and the handler classes no
// self-registration writes (measured 2026-11-17 from the reference
// system's registry exports).
var cleanmgrRegister = []string{"dataclen.dll", "occache.dll"}

// TRAY_REGISTER.
//
// The tray's delay-loaded service objects self-register:
// stobject.dll writes the SysTray class (the safe-removal object
// the shell hosts in the tray), webcheck.dll the WebCheck class,
// and the staged netshell.dll the Network Connections Tray class.
// registrations() plants the ShellServiceObjectDelayLoad entries
// that name them, and the keyboard layout table the input
// indicator (internat.exe, in the user's Run key) reads its
// session layout from.
var trayRegister = []string{"stobject.dll", "webcheck.dll"}

// COMPANION_FILES.
//
// Companions the staged programs import from the system directory
// (`w4w extract-win2k`'s 'system32' group; found by an import sweep
// over every staged binary -- without them the loader refuses the
// program, as it refused charmap.exe over getuname.dll).
var companionFiles = []string{"getuname.dll", "msvcp50.dll", "msswch.dll", "mag_hook.dll", "ntmsapi.dll", "mobsync.dll", "scecli.dll", "hypertrm.dll", "inetcfg.dll", "msoeacct.dll", "msoert2.dll", "oieng400.dll", "imgcmn.dll", "profmap.dll", "acctres.dll", "inetres.dll", "plustab.dll", "deskadp.dll", "deskmon.dll", "deskperf.dll"}

// PANEL_DLLS.
//
// The servers of the control panel's namespace items (see PANEL_ITEMS):
// the Scheduled Tasks folder (mstask), Network and Dial-up Connections
// (netshell, see network_connections()), the Fonts folder (fontext) and
// Users and Passwords (netplwiz, launched through rundll32; only its icon
// is read from the DLL by the shell). A default Windows 2000 install has
// all four in system32, and Wine has builtins of the names, which the
// loader prefers over the staged files unless an override says native.
var panelDlls = []string{"mstask", "fontext", "netplwiz", "netshell"}

// PRINTER_DLLS.
//
// The Printers folder's support DLLs: the genuine shell32 delay-loads
// printui.dll's folder API (hFolderRegister, bFolderEnumPrinters,
// bFolderRefresh, bFolderGetPrinter, the print-notification pair) and
// printui in turn drives ntprint.dll. Wine's modules of these names
// export the entry points as stubs that abort the calling process,
// and the shell calls them during ordinary folder operation, so the
// genuine files are staged and loaded natively like the panel's.
var printerDlls = []string{"printui", "ntprint"}

// CLASS_DLLS.
//
// The device setup classes' support modules (`w4w extract-win2k`'s
// 'system32' group): the class keys' Installer32 and
// EnumPropPages32 values name them, and the class image list
// resolves a non-negative Icon value through the Installer32
// module. Wine has no builtin of any of these names, so they
// are staged as files and need no DllOverride. storprop.dll
// (the storage property pages, named by the CD-ROM, disk and
// volume class keys) is not among them: it lives only in the
// medium's DRIVER.CAB, which the extractor does not open.
var classDlls = []string{"batt", "mdminst", "netcfgx", "sti_ci", "msports"}

// NETWORK_DLLS.
//
// Network drives and sharing (`w4w extract-win2k` since EXTRACT_VERSION 43):
// mprui.dll's Map Network Drive and Disconnect dialogs, which Wine's mpr.dll
// shows (patch 0266), the LAN Manager libraries they load, and the Sharing
// tab (ntshrui.dll). Optional: older extractions lack them.
var networkDlls = []string{"mprui", "netui0", "netui1", "netui2", "netrap", "ntshrui"}

// SCREEN_SAVERS.
//
// The screen savers a Windows 2000 Professional setup installs besides
// logon.scr (its LAYOUT.INF; `w4w extract-win2k`'s screensavers group), in
// the system directory, where the Screen Saver tab looks for them.
var screenSavers = []string{"scrnsave.scr", "ss3dfo.scr", "ssbezier.scr", "ssflwbox.scr", "ssmarque.scr", "ssmaze.scr", "ssmyst.scr", "sspipes.scr", "ssstars.scr", "sstext3d.scr"}

// NETMAN_CLASSES.
//
// Wine's netman.dll serves the connections in the process (Wine patches
// 0316, 0317 and 0324), as Windows 2000's Network Connections service
// does: the connection manager, its LAN class manager, the LAN
// connection and the group policies.
var netmanClasses = []string{"{BA126AD1-2166-11D1-B1D0-00805FC1270E}", "{BA126AE5-2166-11D1-B1D0-00805FC1270E}", "{BA126ADB-2166-11D1-B1D0-00805FC1270E}", "{BA126AD8-2166-11D1-B1D0-00805FC1270E}"}

// NETWORK_INFS.
//
// The network INFs Windows 2000's setup installs the default components
// from (`w4w extract-win2k`'s 'setup' group; `w4w xp-network`).
var networkInfs = []string{"nettcpip.inf", "netmscli.inf", "netserv.inf"}

// INPUT_INFS.
//
// The INFs that Wine (patch 0366) matches the Linux mice and keyboards
// against for the Mouse and Keyboard applets' Hardware tab.
var inputInfs = []string{"msmouse.inf", "keyboard.inf", "input.inf"}

// LINKED_FONTS.
//
// The user interface fonts that the Japanese font is linked to.
var linkedFonts = []string{"Tahoma", "MS Shell Dlg", "MS Shell Dlg 2"}

// HIDDEN_DESKTOP_ITEMS
var hiddenDesktopItems = []string{"{871C5380-42A0-1069-A2EA-08002B30309D}", "{9D20AAE8-0625-44B0-9CA7-71889C2254D9}"}

// JAPANESE_FONTS
var japaneseFonts = []string{"app932.fon", "j8514fix.fon", "j8514oem.fon", "j8514sys.fon", "jsmallf.fon", "jvgafix.fon", "jvgasys.fon", "msgothic.ttc", "msmincho.ttc", "vga932.fon"}

// PF_FILES: the folder below Program Files, and its files.
//
// The Program Files applications the Start menu names, each with its
// whole folder as a genuine install has it (`w4w extract-win2k`'s
// 'program-files' groups, keyed by the folder below Program Files).
var pfFiles = []pfGroup{
	{"Windows Media Player", []string{"laprxy.dll", "logagent.exe", "mplayer2.exe", "npds.zip", "npdsplay.dll", "npwmsdrm.dll"}},
	{"Windows NT", []string{"dialer.exe", "htrn_jis.dll", "hypertrm.exe"}},
	{"Windows NT/Accessories", []string{"wordpad.exe"}},
	{"Windows NT/Accessories/ImageVue", []string{"kodakimg.exe", "kodakprv.exe"}},
	{"Windows NT/Pinball", []string{"FONT.DAT", "PINBALL.DAT", "PINBALL.EXE", "PINBALL.MID", "PINBALL2.MID", "SOUND1.WAV", "SOUND104.WAV", "SOUND105.WAV", "SOUND108.WAV", "SOUND111.WAV", "SOUND112.WAV", "SOUND12.WAV", "SOUND13.WAV", "SOUND131.WAV", "SOUND136.WAV", "SOUND14.WAV", "SOUND16.WAV", "SOUND17.WAV", "SOUND18.WAV", "SOUND181.WAV", "SOUND19.WAV", "SOUND20.WAV", "SOUND21.WAV", "SOUND22.WAV", "SOUND24.WAV", "SOUND240.WAV", "SOUND243.WAV", "SOUND25.WAV", "SOUND26.WAV", "SOUND27.WAV", "SOUND28.WAV", "SOUND29.WAV", "SOUND3.WAV", "SOUND30.WAV", "SOUND34.WAV", "SOUND35.WAV", "SOUND36.WAV", "SOUND38.WAV", "SOUND39.WAV", "SOUND4.WAV", "SOUND42.WAV", "SOUND43.WAV", "SOUND45.WAV", "SOUND49.WAV", "SOUND49D.WAV", "SOUND5.WAV", "SOUND50.WAV", "SOUND528.WAV", "SOUND53.WAV", "SOUND54.WAV", "SOUND55.WAV", "SOUND560.WAV", "SOUND563.WAV", "SOUND57.WAV", "SOUND58.WAV", "SOUND6.WAV", "SOUND65.WAV", "SOUND68.WAV", "SOUND7.WAV", "SOUND713.WAV", "SOUND735.WAV", "SOUND8.WAV", "SOUND827.WAV", "SOUND9.WAV", "SOUND999.WAV", "table.bmp", "wavemix.inf"}},
	{"Common Files/Microsoft Shared/MSInfo", []string{"IEFILES5.INF", "IEINFO5.MOF", "IEINFO5.OCX", "msinfo32.dll", "msinfo32.exe", "msinfo32.msc"}},
	{"Common Files/System", []string{"directdb.dll", "wab32.dll", "wab32res.dll"}},
	{"Internet Explorer/Connection Wizard", []string{"icwconn.dll", "icwconn1.exe", "icwconn2.exe", "icwdl.dll", "icwhelp.dll", "icwip.dun", "icwres.dll", "icwrmind.exe", "icwtutor.exe", "icwutil.dll", "icwx25a.dun", "icwx25b.dun", "icwx25c.dun", "inetwiz.exe", "isignup.exe", "msicw.isp", "msn.isp", "phone.icw", "phone.ver", "state.icw", "support.icw", "trialoc.dll"}},
	{"NetMeeting", []string{"Blip.wav", "callcont.dll", "cb32.exe", "conf.exe", "confmrsl.dll", "dcap32.dll", "h323cc.dll", "MST120.DLL", "MST123.DLL", "nac.dll", "netmeet.htm", "nmas.dll", "nmasnt.dll", "nmchat.dll", "nmcom.dll", "nmft.dll", "nmoldwb.dll", "nmwb.dll", "rrcm.dll", "TestSnd.wav", "wb32.exe"}},
	{"Outlook Express", []string{"csapi3t1.dll", "msimn.exe", "msoe.dll", "msoe.txt", "msoeres.dll", "oeimport.dll", "oemig50.exe", "oemiglib.dll", "setup50.exe", "wab.exe", "wabfind.dll", "wabimp.dll", "wabmig.exe"}},
}

// CLASS_KEYS: GUID, Icon, Installer32, EnumPropPages32 ("" for None).
//
// The device setup classes (GUID, Icon, Installer32,
// EnumPropPages32), as the reference install holds them under
// HKLM\SYSTEM\CurrentControlSet\Control\Class; None where the
// genuine key carries no such value. Order is the reference
// export's. See Prefix.class_keys for what is planted and why.
var classKeys = []classKey{
	{"{36FC9E60-C465-11CF-8056-444553540000}", "-20", "", ""},
	{"{4D36E965-E325-11CE-BFC1-08002BE10318}", "-51", "storprop.dll,DvdClassInstaller", "MmSys.Cpl,MediaPropPageProvider"},
	{"{4D36E966-E325-11CE-BFC1-08002BE10318}", "-27", "", ""},
	{"{4D36E967-E325-11CE-BFC1-08002BE10318}", "-53", "", "StorProp.Dll,DiskPropPageProvider"},
	{"{4D36E968-E325-11CE-BFC1-08002BE10318}", "-1", "Desk.Cpl,DisplayClassInstaller", ""},
	{"{4D36E969-E325-11CE-BFC1-08002BE10318}", "-9", "", ""},
	{"{4D36E96A-E325-11CE-BFC1-08002BE10318}", "-9", "SysSetup.Dll,HdcClassInstaller", ""},
	{"{4D36E96B-E325-11CE-BFC1-08002BE10318}", "-3", "SysSetup.Dll,KeyboardClassInstaller", ""},
	{"{4D36E96C-E325-11CE-BFC1-08002BE10318}", "3004", "MmSys.Cpl,MediaClassInstaller", "MmSys.Cpl,MediaPropPageProvider"},
	{"{4D36E96D-E325-11CE-BFC1-08002BE10318}", "0", "mdminst.dll,ClassInstall32", ""},
	{"{4D36E96E-E325-11CE-BFC1-08002BE10318}", "-1", "Desk.Cpl,MonitorClassInstaller", ""},
	{"{4D36E96F-E325-11CE-BFC1-08002BE10318}", "-2", "SysSetup.Dll,MouseClassInstaller", ""},
	{"{4D36E970-E325-11CE-BFC1-08002BE10318}", "-11", "", ""},
	{"{4D36E971-E325-11CE-BFC1-08002BE10318}", "", "", ""},
	{"{4D36E972-E325-11CE-BFC1-08002BE10318}", "-5", "NetCfgx.dll,NetClassInstaller", "NetCfgx.dll,NetPropPageProvider"},
	{"{4D36E973-E325-11CE-BFC1-08002BE10318}", "-7", "NetCfgx.Dll,NetClassInstaller", ""},
	{"{4D36E974-E325-11CE-BFC1-08002BE10318}", "-8", "NetCfgx.Dll,NetClassInstaller", ""},
	{"{4D36E975-E325-11CE-BFC1-08002BE10318}", "-6", "NetCfgx.Dll,NetClassInstaller", ""},
	{"{4D36E977-E325-11CE-BFC1-08002BE10318}", "-11", "", ""},
	{"{4D36E978-E325-11CE-BFC1-08002BE10318}", "-23", "MsPorts.Dll,PortsClassInstaller", ""},
	{"{4D36E979-E325-11CE-BFC1-08002BE10318}", "-4", "ntprint.dll,ClassInstall32", "printui.dll,PrinterPropPageProvider"},
	{"{4D36E97B-E325-11CE-BFC1-08002BE10318}", "-10", "SysSetup.Dll,ScsiClassInstaller", ""},
	{"{4D36E97D-E325-11CE-BFC1-08002BE10318}", "-27", "", ""},
	{"{4D36E97E-E325-11CE-BFC1-08002BE10318}", "-18", "", ""},
	{"{4D36E980-E325-11CE-BFC1-08002BE10318}", "102", "", "SysSetup.Dll,DiskPropPageProvider"},
	{"{50906CB8-BA12-11D1-BF5D-0000F805F530}", "-26", "", ""},
	{"{50DD5230-BA8A-11D1-BF5D-0000F805F530}", "-25", "", ""},
	{"{6BDD1FC1-810F-11D0-BEC7-08002BE2092F}", "-21", "", ""},
	{"{6BDD1FC5-810F-11D0-BEC7-08002BE2092F}", "1401", "NetCfgx.dll,NetClassInstaller", "NetCfgx.dll,NetPropPageProvider"},
	{"{6BDD1FC6-810F-11D0-BEC7-08002BE2092F}", "0", "sti_ci.dll,ClassInstall", ""},
	{"{6D807884-7D21-11CF-801C-08002BE10318}", "91", "SysSetup.Dll,TapeClassInstaller", "SysSetup.Dll,TapePropPageProvider"},
	{"{71A27CDD-812A-11D0-BEC7-08002BE2092F}", "-53", "syssetup.dll,VolumeClassInstaller", "StorProp.Dll,VolumePropPageProvider"},
	{"{72631E54-78A4-11D0-BCF7-00AA00B7B32A}", "2", "Batt.dll,BatteryClassInstall", ""},
	{"{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}", "-24", "", ""},
	{"{8ECC055D-047F-11D1-A537-0000F8753ED1}", "-19", "", "SysSetup.Dll,LegacyDriverPropPageProvider"},
	{"{CE5939AE-EBDE-11D0-B181-0000F8753EC4}", "", "", ""},
	{"{D45B1C18-C8FA-11D1-9F77-0000F805F530}", "", "SysSetup.Dll,NtApmClassInstaller", ""},
}

// CLASS_NAMES.
//
// The genuine class names of the two classes that carry no Icon,
// Installer32 or EnumPropPages32 at all (MultiFunction,
// MediumChanger). A key with no value to plant would never be
// created, and the class image list enumerates keys -- a class
// with no key is not listed at all -- so class_keys() plants the
// genuine Class value for exactly these two, so the key exists.
// Their genuine keys also carry @ (the display name) and
// NoInstallClass; @ stays Wine's layer and NoInstallClass is
// installer metadata, a separate concern (see class_keys()).
var classNames = map[string]string{
	"{4D36E971-E325-11CE-BFC1-08002BE10318}": "MultiFunction",
	"{CE5939AE-EBDE-11D0-B181-0000F8753EC4}": "MediumChanger",
}

// PANEL_NAMESPACE: CLSID, fallback label by language.
//
// The control panel's namespace items, as a genuine Windows 2000
// registers them (measured on a reference install of the same medium:
// HKLM\...\Explorer\ControlPanel\NameSpace names the items, and each
// class's own registration is in HKCR\CLSID). The panel folder shows an
// item for every NameSpace subkey whose class resolves; the name it
// displays is the class's, the NameSpace value being only a fallback
// label. The Japanese literals are the reference install's own; the
// English ones are the same install media's English names. InfoTips
// were only measured on the Japanese install, so other languages get
// none rather than an invented text.
var panelNamespace = []clsidNames{
	{"{7A9D77BD-5403-11d2-8785-2E0420524153}", byLang{"*": "{7A9D77BD-5403-11d2-8785-2E0420524153}"}, nil},
	{"{D20EA4E1-3957-11d2-A40B-0C5020524152}", byLang{"ja": "フォント", "en": "Fonts"}, nil},
	{"{D20EA4E1-3957-11d2-A40B-0C5020524153}", byLang{"ja": "管理ツール", "en": "Administrative Tools"}, nil},
	{"{D6277990-4C6A-11CF-8D87-00AA0060F5BF}", byLang{"ja": "タスク", "en": "Scheduled Tasks"}, nil},
}

// PANEL_CLASS_NAMES: CLSID, name by language, InfoTip by language
var panelClassNames = []clsidNames{
	{"{0AFACED1-E828-11D1-9187-B532F1E9575D}", byLang{"ja": "フォルダのショートカット", "en": "Folder Shortcut"}, byLang{}},
	{"{D6277990-4C6A-11CF-8D87-00AA0060F5BF}", byLang{"ja": "タスク", "en": "Scheduled Tasks"}, byLang{}},
	{"{BD84B380-8CA2-1069-AB1D-08000948F534}", byLang{"ja": "フォント", "en": "Fonts"}, byLang{}},
	{"{D20EA4E1-3957-11d2-A40B-0C5020524152}", byLang{"ja": "フォント", "en": "Fonts"}, byLang{}},
	{"{D20EA4E1-3957-11d2-A40B-0C5020524153}", byLang{"ja": "管理ツール", "en": "Administrative Tools"}, byLang{}},
	{"{7A9D77BD-5403-11d2-8785-2E0420524153}", byLang{"ja": "ユーザーとパスワード", "en": "Users and Passwords"}, byLang{}},
}

// NAMESPACE_STRINGS.
//
// The shell namespace's display names as references into the genuine
// shell32's string table. Wine's own registration of these classes points
// LocalizedString at Wine's string numbers (-21, -46, -22), which the
// genuine DLL does not carry, so the reference fails and the English
// default value is what the shell shows. The numbers below are the
// genuine Windows 2000 shell32's own, read from the extracted Japanese
// DLL's string table; the texts they select are the names Windows 2000's
// setup writes as literals in HIVECLS.INF (マイ コンピュータ,
// マイ ネットワーク, マイ ドキュメント, ごみ箱, コントロール パネル,
// プリンタ). Five of the six numbers are the ones XP's table in
// `w4w/internal/registry` uses for the same classes; Printers differs
// (9301 here, XP's 9319 is a different string in 2000's shell32).
var namespaceStrings = []struct {
	CLSID string
	ID    int
}{
	{"{20D04FE0-3AEA-1069-A2D8-08002B30309D}", -9216},
	{"{208D2C60-3AEA-1069-A2D7-08002B30309D}", -9217},
	{"{450D8FBA-AD25-11D0-98A8-0800361B1103}", -9227},
	{"{645FF040-5081-101B-9F08-00AA002F954E}", -8964},
	{"{21EC2020-3AEA-1069-A2DD-08002B30309D}", -4161},
	{"{2227A280-3AEA-1069-A2DE-08002B30309D}", -9301},
}

// NAMESPACE_ICONS: CLSID, icon, kind.
//
// The namespace icons as Windows 2000's own setup writes them (HIVECLS.INF
// on the installation medium): Wine's registrations name none of them, so
// the shell falls back to each class server's first icon -- a generic
// document for My Computer. The indexes and resource ids are the genuine
// shell32's own, and the values are REG_EXPAND_SZ as setup writes them.
// My Computer's icon is Explorer's first icon group; the genuine binary is
// staged under its session name here (the prefix's explorer.exe is Wine's,
// whose first icon is the Wine glass), so the value names the staged path
// as a plain string, the way the XP prefix names its own explorer.
// My Documents is not in this table: its class, icon included, is
// registered by mydocs.dll's own DllRegisterServer (see registrations()).
var namespaceIcons = [][3]string{
	{"{20D04FE0-3AEA-1069-A2D8-08002B30309D}", `C:\win2k\w2k-explorer.exe,0`, "REG_SZ"},
	{"{208D2C60-3AEA-1069-A2D7-08002B30309D}", `%SystemRoot%\system32\shell32.dll,17`, "REG_EXPAND_SZ"},
	{"{21EC2020-3AEA-1069-A2DD-08002B30309D}", `%SystemRoot%\system32\shell32.dll,-137`, "REG_EXPAND_SZ"},
	{"{2227A280-3AEA-1069-A2DE-08002B30309D}", `%SystemRoot%\system32\shell32.dll,-138`, "REG_EXPAND_SZ"},
	{"{645FF040-5081-101B-9F08-00AA002F954E}", `%SystemRoot%\system32\shell32.dll,31`, "REG_EXPAND_SZ"},
}

// SHORTCUT_DEFS
var shortcutDefs = []shortcutDef{
	{Common: "true", Sub: nil, Target: `C:\windows\system32\wupdmgr.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\windows\system32\wupdmgr.exe`, Replaces: "", Names: map[string][2]string{"ja": {"Windows Update.lnk", "windowsupdate_infotip"}, "en": {"Windows Update.lnk", ""}}},
	{Common: "true", Sub: nil, Target: `C:\windows\system32\control.exe`, Args: "appwiz.cpl @0,3", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\sp3res.dll`, IconIndex: -1505, Relpath: `..\..\..\..\windows\system32\control.exe`, Replaces: "", Names: map[string][2]string{"ja": {"プログラムのアクセスと既定の設定.lnk", "configureprograms_infotip"}, "en": {"Set Program Access and Defaults.lnk", ""}}},
	{Common: "false", Sub: nil, Target: `C:\Program Files\Internet Explorer\Connection Wizard\icwconn1.exe`, Args: "/icon", Workdir: `C:\Program Files\Internet Explorer\Connection Wizard`, Icon: "", IconIndex: 0, Relpath: `..\..\..\Program Files\Internet Explorer\Connection Wizard\icwconn1.exe`, Replaces: "", Names: map[string][2]string{"ja": {"インターネットに接続.LNK", ""}, "en": {"Connect to the Internet.lnk", ""}}},
	{Common: "ql", Sub: nil, Target: `C:\Program Files\Internet Explorer\iexplore.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: ieIcon, IconIndex: 0, Relpath: `..\..\..\..\..\..\..\Program Files\Internet Explorer\iexplore.exe`, Replaces: "iexplore.exe", Names: map[string][2]string{"ja": {"Internet Explorer ブラウザの起動.lnk", "browser_infotip"}, "en": {"Launch Internet Explorer Browser.lnk", ""}}},
	{Common: "ql", Sub: nil, Target: `C:\Program Files\Outlook Express\msimn.exe`, Args: "", Workdir: "", Icon: `C:\Program Files\Outlook Express\msimn.exe`, IconIndex: -2, Relpath: `..\..\..\..\..\..\..\Program Files\Outlook Express\msimn.exe`, Replaces: "", Names: map[string][2]string{"ja": {"Outlook Express の起動.lnk", ""}, "en": {"Launch Outlook Express.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\エンターテイメント`, "en": `Programs\Accessories\Entertainment`}, Target: `C:\windows\system32\cdplayer.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\cdplayer.exe`, Replaces: "", Names: map[string][2]string{"ja": {"CD プレーヤー.lnk", ""}, "en": {"CD Player.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\エンターテイメント`, "en": `Programs\Accessories\Entertainment`}, Target: `C:\Program Files\Windows Media Player\mplayer2.exe`, Args: "", Workdir: "", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\Program Files\Windows Media Player\mplayer2.exe`, Replaces: "", Names: map[string][2]string{"ja": {"Windows Media Player.lnk", ""}, "en": {"Windows Media Player.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\エンターテイメント`, "en": `Programs\Accessories\Entertainment`}, Target: `C:\windows\system32\sndrec32.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\sndrec32.exe`, Replaces: "", Names: map[string][2]string{"ja": {"サウンド レコーダー.lnk", ""}, "en": {"Sound Recorder.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\エンターテイメント`, "en": `Programs\Accessories\Entertainment`}, Target: `C:\windows\system32\sndvol32.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\sndvol32.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ボリューム コントロール.lnk", ""}, "en": {"Volume Control.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\ゲーム`, "en": `Programs\Accessories\Games`}, Target: `C:\windows\system32\sol.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\sol.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ソリティア.lnk", ""}, "en": {"Solitaire.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\ゲーム`, "en": `Programs\Accessories\Games`}, Target: `C:\Program Files\Windows NT\Pinball\PINBALL.EXE`, Args: "", Workdir: `C:\Program Files\Windows NT\Pinball`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\Program Files\Windows NT\Pinball\PINBALL.EXE`, Replaces: "", Names: map[string][2]string{"ja": {"ピンボール.lnk", ""}, "en": {"Pinball.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\ゲーム`, "en": `Programs\Accessories\Games`}, Target: `C:\windows\system32\freecell.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\freecell.exe`, Replaces: "", Names: map[string][2]string{"ja": {"フリーセル.lnk", ""}, "en": {"FreeCell.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\ゲーム`, "en": `Programs\Accessories\Games`}, Target: `C:\windows\system32\winmine.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\winmine.exe`, Replaces: "", Names: map[string][2]string{"ja": {"マインスイーパ.lnk", ""}, "en": {"Minesweeper.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\システム ツール`, "en": `Programs\Accessories\System Tools`}, Target: `C:\Program Files\Common Files\Microsoft Shared\MSInfo\msinfo32.exe`, Args: "", Workdir: `C:\Program Files\Common Files\Microsoft Shared\MSInfo`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\Program Files\Common Files\Microsoft Shared\MSInfo\msinfo32.exe`, Replaces: "", Names: map[string][2]string{"ja": {"システム情報.lnk", ""}, "en": {"System Information.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\システム ツール`, "en": `Programs\Accessories\System Tools`}, Target: `C:\windows\system32\dfrg.msc`, Args: "", Workdir: `C:\windows\system32`, Icon: `%SystemRoot%\system32\DfrgRes.dll`, IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\dfrg.msc`, Replaces: "", Names: map[string][2]string{"ja": {"ディスク デフラグ.lnk", ""}, "en": {"Disk Defragmenter.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\システム ツール`, "en": `Programs\Accessories\System Tools`}, Target: `C:\windows\system32\ntbackup.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\ntbackup.exe`, Replaces: "", Names: map[string][2]string{"ja": {"バックアップ.lnk", ""}, "en": {"Backup.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\システム ツール`, "en": `Programs\Accessories\System Tools`}, Target: `C:\windows\system32\charmap.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\charmap.exe`, Replaces: "", Names: map[string][2]string{"ja": {"文字コード表.lnk", ""}, "en": {"Character Map.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\windows\system32\mspaint.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\mspaint.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ペイント.lnk", ""}, "en": {"Paint.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\ユーザー補助`, "en": `Programs\Accessories\Accessibility`}, Target: `C:\windows\system32\accwiz.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\windows\system32\accwiz.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ユーザー補助の設定ウィザード.lnk", ""}, "en": {"Accessibility Wizard.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\Program Files\Windows NT\Accessories\wordpad.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\Program Files\Windows NT\Accessories\wordpad.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ワードパッド.lnk", ""}, "en": {"WordPad.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\通信`, "en": `Programs\Accessories\Communications`}, Target: `C:\Program Files\NetMeeting\conf.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\Program Files\NetMeeting\conf.exe`, Replaces: "", Names: map[string][2]string{"ja": {"NetMeeting.lnk", ""}, "en": {"NetMeeting.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\通信`, "en": `Programs\Accessories\Communications`}, Target: `C:\Program Files\Internet Explorer\Connection Wizard\icwconn1.exe`, Args: "", Workdir: `C:\Program Files\Internet Explorer\Connection Wizard`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\Program Files\Internet Explorer\Connection Wizard\icwconn1.exe`, Replaces: "", Names: map[string][2]string{"ja": {"インターネット接続ウィザード.lnk", ""}, "en": {"Internet Connection Wizard.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\通信`, "en": `Programs\Accessories\Communications`}, Target: `C:\Program Files\Windows NT\dialer.exe`, Args: "", Workdir: `C:\Program Files\Windows NT`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\Program Files\Windows NT\dialer.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ダイヤラ.lnk", ""}, "en": {"Phone Dialer.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\通信`, "en": `Programs\Accessories\Communications`}, Target: `C:\win2k\w2k-explorer.exe`, Args: `::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\::{21EC2020-3AEA-1069-A2DD-08002B30309D}\::{7007ACC7-3202-11D1-AAD2-00805FC1270E}`, Workdir: `C:\win2k`, Icon: `%SystemRoot%\system32\netshell.dll`, IconIndex: 0, Relpath: "", Replaces: "xptray.exe", Names: map[string][2]string{"ja": {"ネットワークとダイヤルアップ接続.lnk", ""}, "en": {"Network and Dial-up Connections.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ\通信`, "en": `Programs\Accessories\Communications`}, Target: `C:\Program Files\Windows NT\hypertrm.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\Program Files\Windows NT\hypertrm.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ハイパーターミナル.lnk", ""}, "en": {"HyperTerminal.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\windows\system32\calc.exe`, Args: "", Workdir: `C:\windows\system32`, Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\calc.exe`, Replaces: "", Names: map[string][2]string{"ja": {"電卓.lnk", ""}, "en": {"Calculator.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\tlntadmn.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\telnet.exe`, IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\tlntadmn.exe`, Replaces: "", Names: map[string][2]string{"ja": {"Telnet サーバー管理ツール.lnk", ""}, "en": {"Telnet Server Administration.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\eventvwr.msc`, Args: "/s", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\els.dll`, IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\eventvwr.msc`, Replaces: "", Names: map[string][2]string{"ja": {"イベント ビューア.lnk", ""}, "en": {"Event Viewer.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\compmgmt.msc`, Args: "/s", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\mycomput.dll`, IconIndex: 2, Relpath: `..\..\..\..\..\..\windows\system32\compmgmt.msc`, Replaces: "", Names: map[string][2]string{"ja": {"コンピュータの管理.lnk", ""}, "en": {"Computer Management.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\Com\comexp.msc`, Args: "", Workdir: "", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\Com\comexp.msc`, Replaces: "", Names: map[string][2]string{"ja": {"コンポーネント サービス.lnk", ""}, "en": {"Component Services.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\services.msc`, Args: "/s", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\filemgmt.dll`, IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\services.msc`, Replaces: "", Names: map[string][2]string{"ja": {"サービス.lnk", ""}, "en": {"Services.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\services-linux.msc`, Args: "/s", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\filemgmt.dll`, IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\services-linux.msc`, Replaces: "", Names: map[string][2]string{"ja": {"サービス (Linux).lnk", ""}, "en": {"Services (Linux).lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\odbcad32.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\odbcad32.exe`, IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\odbcad32.exe`, Replaces: "", Names: map[string][2]string{"ja": {"データ ソース (ODBC).lnk", ""}, "en": {"Data Sources (ODBC).lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\perfmon.msc`, Args: "/s", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\sysmon.ocx`, IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\perfmon.msc`, Replaces: "", Names: map[string][2]string{"ja": {"パフォーマンス.lnk", ""}, "en": {"Performance.lnk", ""}}},
	{Common: "smc", Sub: byLang{"ja": `プログラム\管理ツール`, "en": `Programs\Administrative Tools`}, Target: `C:\windows\system32\secpol.msc`, Args: "/s", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\wsecedit.dll`, IconIndex: 0, Relpath: `..\..\..\..\..\..\windows\system32\secpol.msc`, Replaces: "", Names: map[string][2]string{"ja": {"ローカル セキュリティ ポリシー.lnk", ""}, "en": {"Local Security Policy.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": "プログラム", "en": "Programs"}, Target: `C:\Program Files\Internet Explorer\IEXPLORE.EXE`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: ieIcon, IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\Program Files\Internet Explorer\IEXPLORE.EXE`, Replaces: "IEXPLORE.EXE", Names: map[string][2]string{"ja": {"Internet Explorer.lnk", ""}, "en": {"Internet Explorer.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": "プログラム", "en": "Programs"}, Target: `C:\Program Files\Outlook Express\msimn.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\Program Files\Outlook Express\msimn.exe`, Replaces: "", Names: map[string][2]string{"ja": {"Outlook Express.lnk", ""}, "en": {"Outlook Express.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\Program Files\Outlook Express\wab.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\Program Files\Outlook Express\wab.exe`, Replaces: "", Names: map[string][2]string{"ja": {"アドレス帳.lnk", ""}, "en": {"Address Book.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\Program Files\Windows NT\Accessories\ImageVue\kodakimg.exe`, Args: "", Workdir: "", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\Program Files\Windows NT\Accessories\ImageVue\kodakimg.exe`, Replaces: "", Names: map[string][2]string{"ja": {"イメージング.lnk", ""}, "en": {"Imaging.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\win2k\w2k-explorer.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `C:\win2k\w2k-explorer.exe`, IconIndex: 1, Relpath: `..\..\..\..\..\..\..\..\..\win2k\w2k-explorer.exe`, Replaces: "", Names: map[string][2]string{"ja": {"エクスプローラ.lnk", ""}, "en": {"Windows Explorer.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\windows\system32\cmd.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\cmd.exe`, IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\windows\system32\cmd.exe`, Replaces: "", Names: map[string][2]string{"ja": {"コマンド プロンプト.lnk", ""}, "en": {"Command Prompt.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ\システム ツール`, "en": `Programs\Accessories\System Tools`}, Target: `C:\windows\welcome.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\..\windows\welcome.exe`, Replaces: "", Names: map[string][2]string{"ja": {"はじめに.lnk", ""}, "en": {"Getting Started.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ\システム ツール`, "en": `Programs\Accessories\System Tools`}, Target: `C:\win2k\w2k-explorer.exe`, Args: `::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\::{21EC2020-3AEA-1069-A2DD-08002B30309D}\::{D6277990-4C6A-11CF-8D87-00AA0060F5BF}`, Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: `%SystemRoot%\system32\mstask.dll`, IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\..\win2k\w2k-explorer.exe`, Replaces: "", Names: map[string][2]string{"ja": {"タスク.lnk", ""}, "en": {"Scheduled Tasks.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ\システム ツール`, "en": `Programs\Accessories\System Tools`}, Target: `C:\windows\system32\cleanmgr.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\..\windows\system32\cleanmgr.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ディスク クリーンアップ.lnk", ""}, "en": {"Disk Cleanup.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\windows\system32\notepad.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\windows\system32\notepad.exe`, Replaces: "", Names: map[string][2]string{"ja": {"メモ帳.lnk", ""}, "en": {"Notepad.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ\ユーザー補助`, "en": `Programs\Accessories\Accessibility`}, Target: `C:\windows\system32\osk.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\..\windows\system32\osk.exe`, Replaces: "", Names: map[string][2]string{"ja": {"スクリーン キーボード.lnk", ""}, "en": {"On-Screen Keyboard.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ\ユーザー補助`, "en": `Programs\Accessories\Accessibility`}, Target: `C:\windows\system32\utilman.exe`, Args: "/start", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\..\windows\system32\utilman.exe`, Replaces: "", Names: map[string][2]string{"ja": {"ユーティリティ マネージャ.lnk", ""}, "en": {"Utility Manager.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ\ユーザー補助`, "en": `Programs\Accessories\Accessibility`}, Target: `C:\windows\system32\magnify.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\..\windows\system32\magnify.exe`, Replaces: "", Names: map[string][2]string{"ja": {"拡大鏡.lnk", ""}, "en": {"Magnifier.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\windows\system32\mobsync.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\windows\system32\mobsync.exe`, Replaces: "", Names: map[string][2]string{"ja": {"同期.lnk", ""}, "en": {"Synchronize.lnk", ""}}},
	{Common: "smu", Sub: byLang{"ja": `プログラム\アクセサリ`, "en": `Programs\Accessories`}, Target: `C:\windows\system32\eudcedit.exe`, Args: "", Workdir: "%HOMEDRIVE%%HOMEPATH%", Icon: "", IconIndex: 0, Relpath: `..\..\..\..\..\..\..\..\..\windows\system32\eudcedit.exe`, Replaces: "", Names: map[string][2]string{"ja": {"外字エディタ.lnk", ""}, "en": {"Private Character Editor.lnk", ""}}},
}

// CLASS_SERVERS: CLSID, DLL.
//
// COM classes of the shell DLLs that Windows 2000's setup registers but the
// DLLs' own DllRegisterServer does not write under Wine (the same gap
// `w4w/internal/registry` covers for XP: its log note names BandSite {ECD4FC4D}
// and ShellBrowser {AF604EFE}, without which the shell's start fails).
// The providers are the genuine Windows 2000 DLLs' own factories, verified
// with prefix/class-probe.c (DllGetClassObject) against the extracted
// DLLs, the way the XP table of w4w/internal/registry was verified. Where XP's table and
// 2000's factories differ this table follows 2000: {5B4DAE26} and the
// taskbar bands {D82BE2B0} and {0E5CBF21} are browseui's before XP (XP's
// are shell32's and shdocvw's; registering {0E5CBF21} to shell32 made the
// genuine factory refuse it and folder windows failed to open).
// The Explorer bars are the media's Internet Explorer 6 shdocvw.dll's,
// whose registration data names them: Folders {EFA24E64}, Favorites
// {EFA24E61}, History {EFA24E62} and Search {30D02401}, and the History
// and Temporary Internet Files folders ({FF393560}, {7BD29E00}) the
// profile's desktop.ini files name. browseui's factory answers for
// {EFA24E64} too, but a folder window's Folders bar stayed empty with it;
// with shdocvw's it shows the tree, and History shows "Today" instead of
// the bare History.IE5 folder. Eight further entries XP's table names
// ({0BE35200}, {26FDC864}, {3F6953F0}, {7849596A}, {7EB5FBE4}, {A2A9545D},
// {D912F8CF}, {42AEDC87}) are not in this table: no genuine shell DLL's
// factory provides them and their GUIDs appear in none of the genuine
// binaries, so they are XP's classes, not Windows 2000's.
var classServers = [][2]string{
	{"{01E04581-4EEE-11D0-BFE9-00AA005B4383}", "browseui.dll"},
	{"{00BB2765-6A77-11D0-A535-00C04FD7D062}", "browseui.dll"},
	{"{22BF0C20-6DA7-11D0-B373-00A0C9034938}", "browseui.dll"},
	{"{3F4EEF80-BFE8-11D0-A3A5-00C04FD706EC}", "browseui.dll"},
	{"{5B4DAE26-B807-11D0-9815-00C04FD91972}", "browseui.dll"},
	{"{5E6AB780-7743-11CF-A12B-00AA004AE837}", "browseui.dll"},
	{"{603D3800-BD81-11D0-A3A5-00C04FD706EC}", "browseui.dll"},
	{"{603D3801-BD81-11D0-A3A5-00C04FD706EC}", "browseui.dll"},
	{"{6413BA2C-B461-11D1-A18A-080036B11A03}", "browseui.dll"},
	{"{A08C11D2-A228-11D0-825B-00AA005B4383}", "browseui.dll"},
	{"{AF4F6510-F982-11D0-8595-00AA004CD6D8}", "browseui.dll"},
	{"{AF604EFE-8897-11D1-B944-00A0C90312E1}", "browseui.dll"},
	{"{0E5CBF21-D15F-11D0-8301-00AA005B4383}", "browseui.dll"},
	{"{D82BE2B0-5764-11D0-A96E-00C04FD705A2}", "browseui.dll"},
	{"{DD313E04-FEFF-11D1-8ECD-0000F87A470C}", "browseui.dll"},
	{"{E13EF4E4-D2F2-11D0-9816-00C04FD91972}", "browseui.dll"},
	{"{ECD4FC4D-521C-11D0-B792-00A0C90312E1}", "browseui.dll"},
	{"{ECD4FC4E-521C-11D0-B792-00A0C90312E1}", "browseui.dll"},
	{"{ECD4FC4F-521C-11D0-B792-00A0C90312E1}", "browseui.dll"},
	{"{EF8AD2D1-AE36-11D1-B2D2-006097DF8C11}", "browseui.dll"},
	{"{F61FFEC1-754F-11D0-80CA-00AA005B4383}", "browseui.dll"},
	{"{4622AD11-FF23-11D0-8D34-00A0C90F2719}", "shell32.dll"},
	{"{57651662-CE3E-11D0-8D77-00C04FC99D61}", "shell32.dll"},
	{"{6D5313C0-8C62-11D1-B2CD-006097DF8C11}", "shell32.dll"},
	{"{DDB008FE-048D-11D1-B9CD-00C04FC2C1D2}", "shell32.dll"},
	{"{E7D3DB4E-199C-11D1-9828-00C04FD91972}", "shell32.dll"},
	{"{A5E46E3A-8849-11D1-9D8C-00C04FC99D61}", "shdocvw.dll"},
	{"{EFA24E64-B078-11D0-89E4-00C04FC9E26E}", "shdocvw.dll"},
	{"{EFA24E61-B078-11D0-89E4-00C04FC9E26E}", "shdocvw.dll"},
	{"{EFA24E62-B078-11D0-89E4-00C04FC9E26E}", "shdocvw.dll"},
	{"{30D02401-6A81-11D0-8274-00C04FD5AE38}", "shdocvw.dll"},
	{"{FF393560-C2A7-11CF-BFF4-444553540000}", "shdocvw.dll"},
	{"{7BD29E00-76C1-11CF-9DD0-00A0C9034933}", "shdocvw.dll"},
	{"{41E300E0-78B6-11CE-849B-444553540000}", "plustab.dll"},
	{"{42071712-76D4-11D1-8B24-00A0C9068FF3}", "deskadp.dll"},
	{"{42071713-76D4-11D1-8B24-00A0C9068FF3}", "deskmon.dll"},
	{"{F92E8C40-3D33-11D2-B1AA-080036A75B03}", "deskperf.dll"},
}

// DISPLAY_PAGES: folder, name, CLSID.
//
// desk.cpl's property sheet extensions as hivesft.inf registers them:
// the Effects tab of Display Properties ("Desk") and the Adapter, Monitor
// and Troubleshooting pages of its Advanced dialog ("Device"). hivesft.inf
// also names shell32's DeskHtmlExt under "Desk" (the Web tab); with it
// desk.cpl leaves out its own Background tab, and shell32's page added Web
// but no Background, so it is not registered (no Web tab, as noted in
// docs/win2k.md). The Panning page {42071714} and ICM's monitor page have
// no file on the medium's i386 folder outside DRIVER.CAB.
var displayPages = [][3]string{
	{"Desk", "PlusPack CPL Extension", "{41E300E0-78B6-11ce-849B-444553540000}"},
	{"Device", "Display Adapter CPL Extension", "{42071712-76d4-11d1-8b24-00a0c9068ff3}"},
	{"Device", "Display Monitor CPL Extension", "{42071713-76d4-11d1-8b24-00a0c9068ff3}"},
	{"Device", "Display TroubleShoot CPL Extension", "{f92e8c40-3d33-11d2-b1aa-080036a75b03}"},
}

// NAMESPACE_NAMES.
//
// The desktop classes' default values, which HIVECLS.INF writes as
// literals. The shell shows LocalizedString (NAMESPACE_STRINGS), but the
// Effects tab's desktop icon list reads the default value, which was
// Wine's English name ("My Computer", "Trash").
var namespaceNames = []clsidNames{
	{"{20D04FE0-3AEA-1069-A2D8-08002B30309D}", byLang{"ja": "マイ コンピュータ", "en": "My Computer"}, nil},
	{"{450D8FBA-AD25-11D0-98A8-0800361B1103}", byLang{"ja": "マイ ドキュメント", "en": "My Documents"}, nil},
	{"{208D2C60-3AEA-1069-A2D7-08002B30309D}", byLang{"ja": "マイ ネットワーク", "en": "My Network Places"}, nil},
	{"{645FF040-5081-101B-9F08-00AA002F954E}", byLang{"ja": "ごみ箱", "en": "Recycle Bin"}, nil},
}

// COLORS.
//
// Windows 2000's default color scheme ("Windows Standard"), by their registry
// names. The same values are in ReactOS's stockobj.c (`w4w reactos`),
// which took them from Windows 2000; they are checked against the Windows
// 2000 media's own defaults when the shell is brought up.
// HotTrackingColor is the one entry where the value below is the LIVE system
// color rather than the stored scheme value: a genuine install stores
// "0 0 128" in both HKCU and HKEY_USERS\.DEFAULT, yet GetSysColor(
// COLOR_HOTLIGHT) returns (0,0,255) there -- the stored scheme is only
// applied to the live table when a scheme is applied. Wine applies this
// table to the live colors, so the plant carries the live value (measured
// 2026-11-17: full 0..28 syscolor table compared, index 26 the only
// divergence; it is the Link Window link color in shell32).
var colors = []color{
	{"Scrollbar", 212, 208, 200},
	{"Background", 58, 110, 165},
	{"ActiveTitle", 10, 36, 106},
	{"InactiveTitle", 128, 128, 128},
	{"Menu", 212, 208, 200},
	{"Window", 255, 255, 255},
	{"WindowFrame", 0, 0, 0},
	{"MenuText", 0, 0, 0},
	{"WindowText", 0, 0, 0},
	{"TitleText", 255, 255, 255},
	{"ActiveBorder", 212, 208, 200},
	{"InactiveBorder", 212, 208, 200},
	{"AppWorkSpace", 128, 128, 128},
	{"Hilight", 10, 36, 106},
	{"HilightText", 255, 255, 255},
	{"ButtonFace", 212, 208, 200},
	{"ButtonShadow", 128, 128, 128},
	{"GrayText", 128, 128, 128},
	{"ButtonText", 0, 0, 0},
	{"InactiveTitleText", 212, 208, 200},
	{"ButtonHilight", 255, 255, 255},
	{"ButtonDkShadow", 64, 64, 64},
	{"ButtonLight", 212, 208, 200},
	{"InfoText", 0, 0, 0},
	{"InfoWindow", 255, 255, 225},
	{"ButtonAlternateFace", 181, 181, 181},
	{"HotTrackingColor", 0, 0, 255},
	{"GradientActiveTitle", 166, 202, 240},
	{"GradientInactiveTitle", 192, 192, 192},
	{"MenuHilight", 49, 106, 197},
	{"MenuBar", 212, 208, 200},
}

// METRICS.
//
// Windows 2000's default window metrics, in the form a genuine install's
// registry stores them (measured from the reference system's default user
// hive): negative values are twips (pixels = -value / 15 at 96 dpi), and
// the horizontal icon spacing is the one value stored as plain pixels.
// Wine's loader applies the same convention (negative = twips, positive =
// pixels), so these give 18-pixel captions and menus, 12-pixel small
// captions, 16-pixel scroll bars, a 1-pixel border and 78x75 icon spacing.
// The same key also carries the shell's icon image selection: without
// Shell Icon BPP the shell picks the 256-colour icon images and every
// desktop icon renders in palette colours instead of the genuine
// artwork (measured pixel by pixel against the reference system).
var metrics = [][2]string{
	{"CaptionWidth", "-270"},
	{"CaptionHeight", "-270"},
	{"SmCaptionWidth", "-180"},
	{"SmCaptionHeight", "-180"},
	{"MenuWidth", "-270"},
	{"MenuHeight", "-270"},
	{"ScrollWidth", "-240"},
	{"ScrollHeight", "-240"},
	{"BorderWidth", "-15"},
	{"IconSpacing", "78"},
	{"IconVerticalspacing", "-1125"},
	{"Shell Icon BPP", "16"},
	{"Shell Icon Size", "32"},
}

// FONTS: name, weight.
//
// The weights of the Japanese HIVEDEF.INF, all regular; the English one's
// captions are bold (windowMetrics).
var fonts = []struct {
	Name   string
	Weight int32
}{
	{"CaptionFont", 400},
	{"SmCaptionFont", 400},
	{"MenuFont", 400},
	{"StatusFont", 400},
	{"MessageFont", 400},
	{"IconFont", 400},
}

// PROFILE_FOLDER_NAMES.
//
// The profile folder names a Windows 2000 install localizes on disk, in
// the install language (measured on the Japanese reference install).
// Only these are localized: the Desktop, the Start Menu and its
// Programs, Startup and Administrative Tools folders, the Accessories
// groups, and the Media folder of Favorites. Application Data, Local
// Settings, My Documents and the rest keep their English names in
// every language, and an English install localizes nothing.
var profileFolderNames = map[string]map[string]string{
	"ja": {
		"Desktop":              "デスクトップ",
		"Start Menu":           "スタート メニュー",
		"Programs":             "プログラム",
		"Startup":              "スタートアップ",
		"Administrative Tools": "管理ツール",
		"Accessories":          "アクセサリ",
		"Entertainment":        "エンターテイメント",
		"Games":                "ゲーム",
		"System Tools":         "システム ツール",
		"Accessibility":        "ユーザー補助",
		"Communications":       "通信",
		"Media":                "メディア",
	},
}

// MARKER
const marker = "win2k-shell.json"

// SHARING_PAGE.
//
// ntshrui.dll's Sharing tab and its copy hook, as Windows 2000's setup registers them.
const sharingPage = "{f81e9010-6ea4-11ce-a7ff-00aa003ca9f6}"

// SHARING_COPY_HOOK
const sharingCopyHook = "{40dd6e20-7c17-11ce-a804-00aa003ca9f6}"

// NETWORK_PROVIDER
const networkProvider = "linuxnp"

// ACCOUNT_PROVIDER
const accountProvider = `C:\win2k\bin\linuxaccounts.dll`

// NETWORK_CONNECTIONS_PATH.
//
// The shortcuts a Windows 2000 setup plants outside the Programs
// folder: Windows Update and Set Program Access and Defaults in the
// common Start Menu's root, and the Internet Connection Wizard's on
// the user's desktop. Measured on the reference machine (the .lnk
// files copied off it): targets, arguments, working directories,
// and icons are compatibility settings. Tooltips come from the media. The
// prefix's windows directory is C:\windows, not C:\WINNT, so the
// targets and relative paths name it; the relative paths keep the
// genuine three-level form, which the prefix's folders (ProgramData's
// Start Menu root, the user's Desktop) share. wupdmgr.exe and
// icwconn1.exe are not staged in the prefix, so those two shortcuts'
// targets are absent, as appwiz.cpl's HTA host is; the shortcuts
// themselves are part of the installed shell's state. The English
// descriptions were not measured, so the English entries plant none.
// The last two entries ('common': 'ql') are the Quick Launch items a
// genuine profile starts with, measured in the reference install's
// own Quick Launch folder: the Internet Explorer shortcut (target's
// icon, working directory %HOMEDRIVE%%HOMEPATH%) and the Outlook
// Express one (icon the target's at index -2, no description or
// working directory -- its genuine flags carry neither). Outlook
// Express itself is not staged in the prefix, so the second target
// is absent like wupdmgr's. The folder also holds the Show Desktop
// command file, planted by shortcuts() from SHOW_DESKTOP_SCF.
// Network and Dial-up Connections, as Explorer opens it: inside the
// control panel, inside My Computer.
const networkConnectionsPath = `::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\::{21EC2020-3AEA-1069-A2DD-08002B30309D}\::{7007ACC7-3202-11D1-AAD2-00805FC1270E}`

// RECYCLE_BIN_FULL_ICON.
//
// The Recycle Bin's full state; its empty state is the default icon above.
const recycleBinFullIcon = `%SystemRoot%\system32\shell32.dll,32`

// USER_PREFERENCES.
//
// Windows 2000's visual effects as its setup writes them (hivedef.inf's
// UserPreferencesMask, %USER_PREF_MASK_0%=be,3e,00,80): menu, combo box and
// tooltip animations, gradient captions, keyboard cues and hot tracking, and
// no flat menus (bit 0x20000, XP's), which Windows 2000 has no setting for.
const userPreferences = "be3e0080"

// IE_FOLDER_UI
const ieFolderUi = "{7BD29E00-76C1-11CF-9DD0-00A0C9034933}"

// ACTIVEX_CACHE_FOLDER
const activexCacheFolder = "{88C6C381-2E85-11d0-94DE-444553540000}"

// VERSION.
//
// Bump when the registry settings below change; stage then applies them again.
const Version = 87

// FLAT_MENU
const flatMenu = 0x20000

// LOCALES
var locales = byLang{"ja": "ja_JP.UTF-8", "en": "en_US.UTF-8"}

// CODEPAGES.
//
// The code pages Wine records for each language (locale_current)
var codepages = byLang{"ja": "932,932", "en": "1252,437"}

// UI_FONTS.
//
// The user interface font of each language's Windows 2000: MS UI Gothic on
// Japanese Windows 2000, Tahoma on English.
var uiFonts = byLang{"ja": "MS UI Gothic", "en": "Tahoma"}

// SHOW_DESKTOP_NAMES
var showDesktopNames = byLang{"ja": "デスクトップの表示.scf", "en": "Show Desktop.scf"}

// ACCOUNT_HELPERS + NETWORK_HELPERS: bridge file, name in C:\win2k\bin
var binHelpers = [][2]string{
	{"linuxaccounts.dll", "linuxaccounts.dll"},
	{"account", "account"},
	{"linuxnp.dll", "linuxnp.dll"},
	{"smb-connect", "smb-connect"},
	{"linuxshare.dll", "linuxshare.dll"},
	{"smb-share", "smb-share"},
	{"autoplay.exe", "autoplay.exe"},
}
