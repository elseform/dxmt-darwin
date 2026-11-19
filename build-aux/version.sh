#!/bin/sh
# Embed the source branch in development builds; keep release tag descriptions.
set -eu
source_root=$1
branch=$(git -C "$source_root" symbolic-ref --quiet --short HEAD || true)
if [ -n "$branch" ] && [ "$branch" != release ] && [ "$branch" != main ]; then
  printf '%s\n' "$branch"
else
  # Release/main branches, detached tags and archives use the tag description.
  git -C "$source_root" describe --always
fi
