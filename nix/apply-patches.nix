# Shell commands that apply the series PATCHES to SOURCE
{ patches, source }:
''
  while read -r patch; do
    case $patch in ""|"#"*) continue ;; esac
    git -C ${source} apply --whitespace=nowarn ${patches}/"$patch" || { echo "$patch does not apply" >&2; exit 1; }
  done < ${patches}/series
''
