#!/usr/bin/env bash
# Puts the server on Cloudflare (README.md, step 3), from any folder:
# logs in when needed, and asks for GitHub's token when the server has none
# (or with --token, to change it).
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
wrangler() { npx --yes wrangler@4 "$@"; }
# (whoami ends well also when not logged in: the text says it)
if wrangler whoami 2>&1 | grep -qi 'not authenticated'; then
    wrangler login
fi
wrangler deploy
if [[ "${1:-}" == --token ]] || ! wrangler secret list 2>/dev/null | grep -q '"GITHUB_TOKEN"'; then
    echo
    echo "Wklej token z GitHuba (tylko kmessaging-reports, Contents: Read and write):"
    wrangler secret put GITHUB_TOKEN
fi
echo
echo "Gotowe. Adres serwera jest wyżej: https://….workers.dev"
