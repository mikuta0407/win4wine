// "};else": what JScript takes. cscript //nologo jscript-semicolon-else.js
function t(s) { var r; try { r = eval(s); } catch (e) { r = "error " + (e.number & 0xffff); } WScript.Echo(s + "  ->  " + r); }
t("var a; if (1) {a = 1;}; else a = 2; a");
t("var a; if (0) {a = 1;}; else a = 2; a");
t("var a; if (0) {a = 1;} ;\n else {a = 2;} a");
t("var a; if (0) {a = 1;};; else a = 2; a");
t("var a; if (0) a = 1;; else a = 2; a");
t("var a; if (0) a = {}; else a = 2; a");
t("var a; if (1) a = {}; else a = 2; typeof a");
t("var a = 3; if (0) {a = 1;}; a");
t("var a = 3; if (0) {a = 1;}; elsewhere = 4; a + elsewhere");
t("var a; if (0) while(0) {}; else a = 5; a");
t("var a; if (1) { if (0) {a = 1;}; else a = 6; }; else a = 7; a");
