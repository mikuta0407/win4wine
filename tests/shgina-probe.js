// Drives XP's account objects (shgina.dll's Shell.Users and Shell.LocalMachine),
// which XP's HTML User Accounts panel is a script over, and prints what each
// call answers. In a test container or virtual machine only, with shgina.dll in
// syswow64 and registered, and shgina, shell32, shlwapi, comctl32 and ntshrui
// native for cscript.exe:
//
//   WINEDEBUG=+netapi32,fixme+advapi cscript //nologo shgina-probe.js ACCOUNT [change]
//
// "change" also changes ACCOUNT: its full name, type (the last call makes it a
// limited one), picture, password hint and password.

function out(s) { WScript.Echo(s); }

function tryit(label, f) {
    out(">>> " + label);
    try { out("<<< " + label + " = " + f()); }
    catch (e) { out("<<< " + label + " ! 0x" + (e.number >>> 0).toString(16) + " " + e.message); }
}

if (WScript.Arguments.length < 1) {
    out("usage: shgina-probe.js ACCOUNT [change]");
    WScript.Quit(2);
}
var name = WScript.Arguments(0);
var change = WScript.Arguments.length > 1 && WScript.Arguments(1) == "change";
var users = new ActiveXObject("Shell.Users");
var machine = new ActiveXObject("Shell.LocalMachine");

tryit("length", function () { return users.length; });
tryit("currentUser", function () { return users.currentUser.setting("LoginName"); });
tryit("isGuestEnabled", function () { return machine.isGuestEnabled(1); });
tryit("isMultipleUsersEnabled", function () { return machine.isMultipleUsersEnabled; });
tryit("AccountName(500)", function () { return machine.AccountName(500); });

var user = null;
tryit("item", function () { user = users.item(name); return user ? "found" : "null"; });
if (!user) WScript.Quit(1);

var keys = ["LoginName", "DisplayName", "AccountType", "Picture", "PictureSource", "Hint", "SID", "Domain",
            "Description"];
for (var k = 0; k < keys.length; k++)
    (function (key) { tryit(key, function () { return user.setting(key); }); })(keys[k]);
tryit("passwordRequired", function () { return user.passwordRequired; });
tryit("isLoggedOn", function () { return user.isLoggedOn; });
tryit("isProfilePrivate", function () { return user.isProfilePrivate; });
tryit("isPasswordResetAvailable", function () { return user.isPasswordResetAvailable; });

if (change) {
    tryit("set DisplayName", function () { user.setting("DisplayName") = "Probe Name"; return "ok"; });
    tryit("set AccountType 3", function () { user.setting("AccountType") = 3; return "ok"; });
    tryit("set AccountType 1", function () { user.setting("AccountType") = 1; return "ok"; });
    tryit("set Picture", function () { user.setting("Picture") = "C:\\windows\\probe.bmp"; return "ok"; });
    tryit("set Hint", function () { user.setting("Hint") = "a hint"; return user.setting("Hint"); });
    tryit("changePassword", function () { return user.changePassword("Secret ^2", "Secret ^1"); });
}
