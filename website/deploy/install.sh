#!/bin/sh
# Installs the static psqlorm.org site on the VPS (nginx + certbot already there).
# Run from the website/ directory as a sudoer:  sh deploy/install.sh
# Step "cert" needs psqlorm.org and www.psqlorm.org to resolve to this VPS.
#
# Paths and commands can be overridden for a dry run without root, e.g.
#   SUDO= WEBROOT=/tmp/w CONF=/tmp/c/psqlorm.org REPO_CONF=/tmp/c/psqlorm.org.conf.repo ENABLED=/tmp/e \
#   NGINX_TEST=true NGINX_RELOAD=true \
#   LOG_READER= sh deploy/install.sh site
set -eu

site_dir=$(cd "$(dirname "$0")/.." && pwd)
SUDO=${SUDO-sudo}
WEBROOT=${WEBROOT:-/var/www/psqlorm.org/htdocs}
CONF=${CONF:-/etc/nginx/sites-available/psqlorm.org}
# Copy of deploy/psqlorm.org.conf as last installed: certbot edits $CONF, so changes are detected against this.
REPO_CONF=${REPO_CONF:-/etc/nginx/psqlorm.org.conf.repo}
ENABLED=${ENABLED:-/etc/nginx/sites-enabled}
NGINX_TEST=${NGINX_TEST:-nginx -t}
NGINX_RELOAD=${NGINX_RELOAD:-systemctl reload nginx}
# User who reads the nginx logs (/var/log/nginx is www-data:adm 0640): added to group adm.
LOG_READER=${LOG_READER-${SUDO_USER:-$(id -un)}}

# Site content; deploy/, tests/ and README.md stay out of the webroot.
content="index.html 404.html robots.txt css img pricing-and-license"

need() {
    for cmd in "$@"; do
        command -v "$cmd" >/dev/null 2>&1 || [ -x "/usr/sbin/$cmd" ] || { echo "install.sh: '$cmd' not found, install it first" >&2; exit 1; }
    done
}

step=${1:-site}

case "$step" in
site)
    need cp mkdir rm cmp
    [ -z "$SUDO" ] || need "$SUDO"
    [ "$NGINX_TEST" = true ] || need nginx
    for item in $content; do
        [ -e "$site_dir/$item" ] || { echo "install.sh: $site_dir/$item missing" >&2; exit 1; }
    done

    $SUDO rm -rf "$WEBROOT"
    $SUDO mkdir -p "$WEBROOT"
    for item in $content; do
        $SUDO cp -R "$site_dir/$item" "$WEBROOT/"
    done
    [ -z "$SUDO" ] || $SUDO chown -R root:www-data "$WEBROOT"

    # certbot adds the 443 server to the installed vhost, so it is never overwritten.
    repo_conf="$site_dir/deploy/psqlorm.org.conf"
    if [ ! -e "$CONF" ]; then
        $SUDO mkdir -p "$(dirname "$CONF")" "$(dirname "$REPO_CONF")" "$ENABLED"
        $SUDO cp "$repo_conf" "$CONF"
        $SUDO cp "$repo_conf" "$REPO_CONF"
        $SUDO ln -sf "$CONF" "$ENABLED/psqlorm.org"
    elif [ ! -e "$REPO_CONF" ]; then
        # Installed before $REPO_CONF existed: take the current repo conf as the installed one.
        $SUDO cp "$repo_conf" "$REPO_CONF"
        echo "note: $REPO_CONF recorded from deploy/psqlorm.org.conf; check that $CONF matches it apart from certbot's changes" >&2
    elif ! cmp -s "$repo_conf" "$REPO_CONF"; then
        echo "warning: deploy/psqlorm.org.conf changed since last install; vhost not updated, merge by hand into $CONF, then: $SUDO cp deploy/psqlorm.org.conf $REPO_CONF" >&2
    fi

    if [ -n "$LOG_READER" ] && ! id -nG "$LOG_READER" | grep -qw adm; then
        $SUDO usermod -aG adm "$LOG_READER"
        echo "$LOG_READER added to group adm: nginx logs readable after next login"
    fi

    $SUDO $NGINX_TEST
    $SUDO $NGINX_RELOAD
    echo "site installed: curl -H 'Host: psqlorm.org' http://127.0.0.1/"
    ;;
cert)
    need certbot
    $SUDO certbot --nginx --non-interactive --agree-tos --redirect \
        -m fnc12@me.com -d psqlorm.org -d www.psqlorm.org
    echo "certificate installed, renewal by the existing certbot timer"
    ;;
*)
    echo "usage: sh deploy/install.sh [site|cert]" >&2
    exit 2
    ;;
esac
