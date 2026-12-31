#!/bin/bash
# Signs the packages of a folder and publishes them, unless this version already has its release. For GitHub Actions.
set -euo pipefail
version=v$(sed -n 's/^ *version: "\(.*\)"/\1/p' "${0%/*}/../package.blood")
case $(gh release view "$version" --json isDraft --jq .isDraft 2> /dev/null) in
  false) echo "$version is already out."; exit ;;
  true) gh release delete "$version" --yes ;;      # an earlier attempt was cut half-way
esac
cd "$1"
GNUPGHOME=$(mktemp -d)
export GNUPGHOME
gpg --batch --quiet --import <<< "$SIGNING_KEY"
for package in *.pkg.tar.zst; do gpg --batch --detach-sign --no-armor "$package"; done
page=https://github.com/$GITHUB_REPOSITORY
pc=$(echo *-x86_64.pkg.tar.zst)
gh release create "$version" ./* --target "$GITHUB_SHA" --title "Vivarium ${version#v}" --generate-notes --notes "\
To install it, or to update it:

\`\`\`bash
sudo pacman -U \"$page/releases/download/$version/${pc/x86_64/\$(uname -m)}\"
vivarium
\`\`\`

The first time, [tell pacman to trust its key]($page#install)."
