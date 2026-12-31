package extract

import (
	"testing"

	"win4wine/w4w/internal/xpcomponents"
)

func TestWallpapers(t *testing.T) {
	inf := xpcomponents.NewInf("[DestinationDirs]\r\nPictures = 16419,Faces\r\nPapers = 10,Web\\Wallpaper\r\n" +
		"[DefaultInstall]\r\nCopyFiles = Pictures,Papers\r\n[Pictures]\r\n\"%A%\",a.bmp\r\n" +
		"[Papers]\r\n\"%B%\",B.jpg\r\ndefault.jpg,bliss.jpg\r\nplain.jpg\r\n[Strings]\r\nA = \"face.bmp\"\r\nB = \"Long name.jpg\"\r\n")
	got := wallpapers(inf)
	want := [][2]string{{"b.jpg", "Long name.jpg"}, {"plain.jpg", "plain.jpg"}}
	if got.Len() != len(want) {
		t.Fatalf("%d wallpapers, want %d", got.Len(), len(want))
	}
	i := 0
	for name, target := range got.All() {
		if name != want[i][0] || target != want[i][1] {
			t.Errorf("wallpaper %d is %q as %q, want %q as %q", i, name, target, want[i][0], want[i][1])
		}
		i++
	}
}
