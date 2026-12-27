package extras

import (
	"strings"
	"testing"
)

func TestTrimPages(t *testing.T) {
	page := "\x00<DIV id=a><DIV id=idLaunchKeyring onclick=\"x\"><A>one</A> </DIV> <DIV id=b>two</DIV></DIV>" +
		"<TABLE onclick=\"LaunchHelp('HelpFUS.htm')\"><TR>three</TR></TABLE> " +
		"<TABLE onclick=\"LaunchHelp('HelpPassport.htm')\"><TR>four</TR></TABLE> " +
		"<DIV><LABEL id=idHintLabel for=\"idHintInput\">five <A id=idHintDefn>six</A></LABEL> <INPUT id=idHintInput class=c></DIV> " +
		"<DIV id=idBottomText>seven</DIV><DIV id=idBackupPW>never closed\x00</DIV>" +
		"var L_Pro_Message = \"eight <b>%1</b>\"; var L_Pro_Message = \"\"; var L_Other = \"nine\";"
	data := []byte(page)
	trimPages(data)
	if len(data) != len(page) {
		t.Fatalf("%d bytes, want %d", len(data), len(page))
	}
	got := strings.Join(strings.Fields(string(data)), " ")
	want := "\x00<DIV id=a> <DIV id=b>two</DIV></DIV><TABLE onclick=\"LaunchHelp('HelpFUS.htm')\"><TR>three</TR></TABLE> " +
		"<DIV style=\"display:none\"><A id=idHintDefn></A><INPUT id=idHintInput></DIV> " +
		"<DIV id=idBackupPW>never closed\x00</DIV>" +
		"var L_Pro_Message = \"\" ; var L_Pro_Message = \"\"; var L_Other = \"nine\";"
	if got != want {
		t.Errorf("got  %q\nwant %q", got, want)
	}
}
