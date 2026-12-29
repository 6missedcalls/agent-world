#!/bin/sh
project=$(CDPATH= cd -P -- "$(/usr/bin/dirname "$0")" && pwd) || exit 1

# Finder can start Terminal with a shorter PATH than an interactive shell.
PATH="${PATH:-/usr/bin:/bin}:/opt/homebrew/bin:/usr/local/bin:$HOME/.local/bin"
export PATH

if [ "$#" -eq 0 ]; then
    printf '%s\n' \
        'Agent World — optional session hooks' \
        'This updates your user settings for Codex and Claude Code if installed and supported.' \
        'The hooks let Agent World record session activity across projects on this Mac.' \
        '' \
        'To install the desktop app without hooks, run this from the project folder.' \
        '  ./script/quick-install.sh --from-source' \
        ''
    printf 'Install session hooks? [y/N] '
    IFS= read -r answer || answer=
    case "$answer" in
        [yY]|[yY][eE][sS]) ;;
        *) printf '\nNo settings changed.\n'; exit 0 ;;
    esac
fi

"$project/install" "$@"
result=$?
if [ -t 0 ]; then
    printf '\nPress Return to close this window. '
    IFS= read -r ignored
fi
exit "$result"
