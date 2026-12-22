package extras

import "testing"

func TestSearchTarget(t *testing.T) {
	for name, want := range map[string]string{"srchui.dll": "srchasst", "nls302en.lex": "srchasst",
		"rover.acs": "srchasst/chars", "merlin.acs": "msagent/chars", "lclsrch.xml": "srchasst/mui/0411",
		"bar.xsl": "srchasst/mui/0411", "agt0411.dll": "msagent/intl", "agtintl.dll": "msagent",
		"agentsvr.exe": "msagent", "mslwvtts.dll": "msagent", "msxml3.dll": "", "query.dll": "", "nlhtml.dll": "", "srchasst.inf": ""} {
		if got := searchTarget(name, "0411"); got != want {
			t.Errorf("%s: %q, want %q", name, got, want)
		}
	}
}
