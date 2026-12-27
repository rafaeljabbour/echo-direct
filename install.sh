#!/usr/bin/env bash
# Echo Direct, from nothing to the guided setup:
#   curl -fsSL https://raw.githubusercontent.com/rafaeljabbour/echo-direct/main/install.sh | bash
# Gets the newest release into ~/echo-direct (ECHO_DIRECT_DIR: elsewhere) and starts scripts/setup.sh there, which asks
# before it touches the Echo.  Run again, it takes the newest release and goes on where the setup stopped.  Installs
# nothing on this PC by itself and needs no root; words after "bash -s --" go to the setup (a model, --dry-run).
#   ... | bash -s -- update <the Echo's address>    the newest release onto an Echo set up from here, or from the original
#                                                   project's folder (~/echo-dot-assist, or ECHO_DOT_ASSIST_DIR), over Wi-Fi
main() {
    set -e
    local repo=${ECHO_DIRECT_REPO:-https://github.com/rafaeljabbour/echo-direct} dir=${ECHO_DIRECT_DIR:-$HOME/echo-direct} tags tag had missing= c
    die() { printf '\n  %s\n\n' "$*" >&2; exit 1; }
    case $(uname -s) in
    Linux|MINGW*|MSYS*) ;;
    *) die "This needs a Linux PC (a live USB stick is enough): the Echo's unlock talks to it over USB. A Mac with Apple's own chip cannot start from such a stick: borrow a PC for the evening. An Echo that is unlocked already can be set up from Windows too, in Git Bash.";;
    esac
    [ "$(id -u)" != 0 ] || die "Run it as yourself, without sudo: it asks when it needs more."
    for c in git curl; do command -v $c > /dev/null || missing="$missing $c"; done
    [ -z "$missing" ] || die "Install these first:$missing   (Ubuntu, Debian: sudo apt install$missing)"
    quiet() { "$@" 2> >(cat >&2); }         # git counts aloud on a terminal, also with -q, for what a partial clone fetches later

    # the newest release; before there is one, the newest beta
    tags=$(git ls-remote --tags --refs "$repo" 'v*' | sed 's|.*refs/tags/||' | sort -r) || die "Cannot reach $repo"
    tag=$(printf '%s\n' "$tags" | grep -v -e '-beta$' | head -1); [ -n "$tag" ] || tag=$(printf '%s\n' "$tags" | head -1)
    [ -n "$tag" ] || die "No release found at $repo"

    if [ -d "$dir/.git" ]; then
        had=$(git -C "$dir" config remote.origin.url || true)
        [ "${had%.git}" = "${repo%.git}" ] || die "$dir is a copy of something else ($had). Choose another folder: ECHO_DIRECT_DIR=/some/folder"
        [ -z "$(git -C "$dir" status --porcelain --untracked-files=no)" ] || die "$dir has changes of yours: update it by hand, then run $dir/scripts/setup.sh"
        echo "  Echo Direct ${tag#v}, into $dir"
        git -C "$dir" fetch -q --tags origin
        quiet git -C "$dir" -c advice.detachedHead=false checkout -q "$tag"
    else
        [ ! -e "$dir" ] || [ -z "$(ls -A "$dir")" ] || die "$dir is there already and is not Echo Direct. Choose another folder: ECHO_DIRECT_DIR=/some/folder"
        # a live session's own folders are in memory (tmpfs, or an overlay over it): the progress and the update key with them
        case $(stat -f -c %T "${dir%/*}" 2> /dev/null) in
        tmpfs|ramfs|overlayfs)
            printf '\n  %s\n' "! $dir seems to be in this PC's memory, as on a live USB stick: a restart of the PC" \
                "  deletes it, with the key your Echo takes updates with." \
                "  An Echo Show needs a second drive (7 GB, formatted as ext4): press Ctrl-C, put" \
                "  ECHO_DIRECT_DIR=/media/<the drive>/echo-direct before \"bash\", and start again." \
                "  Any other Echo: go on, and copy secrets/update.key from there to another stick before you shut down."
            if { : < /dev/tty; } 2> /dev/null; then printf '\n  Enter: go on anyway '; read -r _ < /dev/tty; fi;;
        esac
        echo "  Echo Direct ${tag#v}, into $dir: downloading, about 16 MB"
        quiet git -c advice.detachedHead=false clone -q --filter=blob:none --branch "$tag" "$repo" "$dir"
    fi
    cd "$dir"
    if [ "$1" = update ]; then
        # over Wi-Fi, signed with the key the setup made here; the Echo says which model it is
        [ -n "$2" ] || die "Which Echo? Its address goes after \"update\" (the settings page's, 192.168.1.50 say)"
        # an Echo set up with the original project takes updates with the key made there
        had=${ECHO_DOT_ASSIST_DIR:-$HOME/echo-dot-assist}
        if [ ! -f secrets/update.key ] && [ -f "$had/secrets/update.key" ]; then
            ( umask 077; mkdir -p secrets; cp "$had/secrets/update.key" secrets/ )
            echo "  Using the update key of $had"
        fi
        [ -f secrets/update.key ] || die "$dir has no secrets/update.key, the key this Echo takes updates with: copy it from the folder it was set up from"
        c=$(curl -fsS --max-time 10 "http://$2:28931/api/hello" | sed -n 's/.*"codename":"\([a-z0-9]*\)".*/\1/p')
        [ -n "$c" ] || die "No Echo answers at $2"
        DEVICE=$c PREBUILT=1 exec scripts/ota-push.sh "$2"
    fi
    exec bash scripts/setup.sh "$@"
}
main "$@"
