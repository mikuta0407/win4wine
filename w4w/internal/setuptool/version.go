package setuptool

import (
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

const (
	repository = "https://github.com/win4wine/win4wine"
	releases   = "https://api.github.com/repos/win4wine/win4wine/releases/latest"
)

var releaseTag = regexp.MustCompile(`^v\d+\.\d+\.\d+$`)

func (t *Tool) git(args ...string) (string, error) {
	c := t.command("git", append([]string{"-c", "advice.detachedHead=false"}, args...)...)
	c.Env = append(append([]string{}, t.env...), "GIT_TERMINAL_PROMPT=0", "LC_ALL=C.UTF-8")
	out, err := c.Output()
	return strings.TrimSpace(string(out)), err
}

// version is the checkout's: its release, or how far it is from one.
func (t *Tool) version() string { return t.describe("HEAD") }

// inUse is the version that is set up: not the checkout's while a setup has
// yet to follow it.
func (t *Tool) inUse() string {
	if done := t.text(t.state("installed")); done != "" {
		if name := t.describe(done); name != "" {
			return name
		}
	}
	return t.version()
}

func (t *Tool) describe(commit string) string {
	if t.owner != nil {
		return t.owner.Version
	}
	if t.nix() {
		name, _, _ := strings.Cut(t.text(filepath.Join(t.Root, ".win4wine-nix")), "\n")
		return name
	}
	if name, err := t.git("describe", "--tags", "--match", "v[0-9]*", commit); err == nil {
		return name
	}
	name, _ := t.git("rev-parse", "--short", commit)
	return name
}

// target is the version that an update goes to: its name, and its commit in Git.
type target struct{ name, commit string }

// newest looks for the newest version: the last release, whose files are
// built, or master. It fetches it, and changes nothing else.
func (t *Tool) newest(w words) (target, string) {
	offline := w.say("新しいバージョンを確認できませんでした。ネットワークの接続を確認してください。",
		"Could not look for a new version. Check the network connection.")
	if _, err := t.git("rev-parse", "HEAD"); err != nil {
		return target{}, w.say("git で入れた win4wine ではないため、更新できません。",
			"This win4wine was not installed with git, and cannot be updated here.")
	}
	if t.settings().Master {
		if _, err := t.git("fetch", "--quiet", "--tags", "origin", "+refs/heads/master:refs/remotes/origin/master"); err != nil {
			return target{}, offline
		}
		name, err := t.git("describe", "--tags", "--match", "v[0-9]*", "origin/master")
		if err != nil {
			name, _ = t.git("rev-parse", "--short", "origin/master")
		}
		return target{name, "origin/master"}, ""
	}
	url := os.Getenv("WIN4WINE_RELEASES")
	if url == "" {
		url = releases
	}
	out, err := t.command("curl", "-fsSL", "--max-time", "20", url).Output()
	var release struct {
		Tag string `json:"tag_name"`
	}
	if err != nil || json.Unmarshal(out, &release) != nil || !releaseTag.MatchString(release.Tag) {
		return target{}, offline
	}
	commit := "refs/tags/" + release.Tag
	if _, err := t.git("rev-parse", "--verify", "--quiet", commit); err != nil {
		if _, err := t.git("fetch", "--quiet", "origin", "+"+commit+":"+commit); err != nil {
			return target{}, offline
		}
	}
	return target{release.Tag, commit}, ""
}

// newer says whether the checkout lacks TO, or its last setup did not finish
// (scripts/setup.sh writes "installed" at its end).
func (t *Tool) newer(to target) bool {
	if _, err := t.git("merge-base", "--is-ancestor", to.commit, "HEAD"); err != nil {
		return true
	}
	head, _ := t.git("rev-parse", "HEAD")
	done := t.text(t.state("installed"))
	return done != "" && done != head || t.waits()
}

// waits says whether the installation for all users is still the version from
// before: scripts/setup.sh does not make it while a session runs from the checkout.
func (t *Tool) waits() bool {
	_, err := os.Stat(t.state("all-users-waits"))
	return err == nil && t.forAll() != nil
}

func (t *Tool) check(w words, a *answer) {
	if t.nix() {
		a.add("nixos", 1)
		return
	}
	if t.owner != nil {
		a.add("managed", t.ownerText(w))
		return
	}
	to, problem := t.newest(w)
	if problem != "" {
		a.add("error", problem)
		return
	}
	available := t.newer(to)
	name := to.name
	if available {
		if _, err := t.git("merge-base", "--is-ancestor", to.commit, "HEAD"); err == nil {
			name = t.version() // an unfinished update: again
		}
	}
	a.add("available", flag(available))
	a.add("latest", name)
	url := repository + "/releases"
	if releaseTag.MatchString(name) {
		url += "/tag/" + name
	} else if t.settings().Master {
		url = repository + "/commits/master"
	}
	a.add("url", url)
}

// checkout brings the checkout to TO: a branch forward, a release's checkout
// to the other one. The user's own changes stop it.
func (t *Tool) checkout(w words, to target) string {
	if t.changed() {
		return t.changedText(w)
	}
	if _, err := t.git("merge-base", "--is-ancestor", to.commit, "HEAD"); err == nil {
		return "" // there already: only the setup is left
	}
	if branch, err := t.git("symbolic-ref", "--short", "-q", "HEAD"); err == nil && branch != "" {
		if _, err := t.git("merge", "--quiet", "--ff-only", to.commit); err != nil {
			return fmt.Sprintf(w.say("ブランチ %s に独自のコミットがあるため、更新できません。",
				"The branch %s has commits of its own, and cannot be updated here."), branch)
		}
		return ""
	}
	if _, err := t.git("checkout", "--quiet", "--detach", to.commit); err != nil {
		return w.say("新しいバージョンを取り出せませんでした。詳細ログを確認してください。",
			"The new version could not be checked out. See the log.")
	}
	return ""
}

func (t *Tool) changed() bool {
	out, err := t.git("status", "--porcelain", "--untracked-files=no")
	return err != nil || out != ""
}

func (t *Tool) changedText(w words) string {
	return fmt.Sprintf(w.say("%s のファイルが変更されているため、更新できません。",
		"Files in %s were changed, so it cannot be updated here."), filepath.Clean(t.Root))
}
