package setuptool

import (
	"os"
	"os/exec"
	"regexp"
	"strings"
)

var codepage = regexp.MustCompile(`(?im)^\s*DefaultLayout\s*=\s*"?([0-9a-f]+)`)

// Probe says which shell the ISO PATH is for ("" for none) and what it is, for
// the user. It reads the names of its files and one small file.
func Probe(path string, japanese bool) (key, text string) {
	w := words{ja: japanese}
	unusable := w.say("利用できないISOが指定されています。", "This ISO cannot be used.")
	if st, err := os.Stat(path); err != nil || !st.Mode().IsRegular() {
		return "", unusable
	}
	out, err := exec.Command("7z", "l", "-slt", "--", path).Output()
	if err != nil && len(out) == 0 {
		return "", unusable
	}
	names := map[string]string{}
	for _, line := range strings.Split(string(out), "\n") {
		if name, ok := strings.CutPrefix(strings.TrimRight(line, "\r"), "Path = "); ok {
			names[strings.ToLower(strings.ReplaceAll(name, `\`, "/"))] = name
		}
	}
	has := func(name string) bool { _, ok := names[name]; return ok }
	read := func(name string) string {
		data, _ := exec.Command("7z", "e", "-so", "--", path, names[name]).Output()
		return strings.ReplaceAll(string(data), "\x00", "") // UTF-16 as well: only ASCII matters
	}
	key, name, language := "", "", ""
	switch {
	case has("sources/install.wim") || has("sources/install.swm"):
		build := strings.ToLower(read("sources/idwbinfo.txt"))
		if !strings.Contains(build, "buildarch=amd64") || !strings.Contains(build, "buildbranch=win7sp1") {
			return "", unusable
		}
		key, name = "win7", "Windows 7 SP1 (x64)"
		languages := strings.ToLower(read("sources/lang.ini"))
		switch {
		case strings.Contains(languages, "ja-jp ="):
			language = "ja"
		case strings.Contains(languages, "en-us ="):
			language = "en"
		}
	case has("i386/txtsetup.sif") && has("win51") && (has("win51ip.sp3") || has("win51ic.sp3")):
		key, name = "xp", "Windows XP Professional SP3"
		if has("win51ic.sp3") {
			name = "Windows XP Home Edition SP3"
		}
	case has("i386/txtsetup.sif") && has("cdrom_nt.5") && has("cdromsp4.tst"):
		key, name = "win2k", "Windows 2000 SP4"
		if has("cdrom_ip.5") {
			name = "Windows 2000 Professional SP4"
		}
	default:
		return "", unusable
	}
	if key != "win7" {
		if m := codepage.FindStringSubmatch(read("i386/txtsetup.sif")); m != nil && len(m[1]) >= 4 {
			switch strings.ToLower(m[1][len(m[1])-4:]) {
			case "0411":
				language = "ja"
			case "0409":
				language = "en"
			case "0407":
				language = "de"
			}
		}
	}
	prefix := map[string][2]string{"ja": {"日本語版 ", "Japanese "}, "en": {"英語版 ", "English "}, "de": {"ドイツ語版 ", "German "}}[language]
	return key, w.say(prefix[0]+name+" が検出されました。", prefix[1]+name+" was found.")
}
