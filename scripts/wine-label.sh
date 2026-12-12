#!/bin/bash
# The version part of a release build's names (.github/workflows/wine.yml):
# the tag for a tag's run, else the commit.
set -euo pipefail
if [[ ${GITHUB_REF_TYPE:-} == tag ]]; then
    printf '%s\n' "$GITHUB_REF_NAME"
else
    git rev-parse --short=10 HEAD
fi
