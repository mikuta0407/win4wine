package extras

import (
	"slices"
	"testing"
)

// The first program after a Wine update must not ask about Mono.
func TestEnvDisablesMscoree(t *testing.T) {
	if e := env("/p"); !slices.Contains(e, "WINEDLLOVERRIDES=mscoree=") {
		t.Error("no mscoree override")
	}
	e := env("/p", "WINEDLLOVERRIDES=themeui=n")
	if !slices.Contains(e, "WINEDLLOVERRIDES=themeui=n") || slices.Contains(e, "WINEDLLOVERRIDES=mscoree=") {
		t.Error("the caller's overrides do not win")
	}
}
