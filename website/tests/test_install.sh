#!/bin/sh
# Dry run of deploy/install.sh without root: temp paths, no sudo, nginx test and reload stubbed.
set -eu

site_dir=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

run() {
    SUDO= WEBROOT="$tmp/htdocs" CONF="$tmp/conf/psqlorm.org" ENABLED="$tmp/enabled" \
        NGINX_TEST=true NGINX_RELOAD=true LOG_READER= sh "$site_dir/deploy/install.sh" site
}
fail() { echo "FAIL: $*" >&2; exit 1; }

run > "$tmp/out1" 2>&1 || { cat "$tmp/out1"; fail "first install"; }
[ "$(ls "$tmp/htdocs" | tr '\n' ' ')" = "404.html css img index.html pricing-and-license robots.txt " ] \
    || fail "webroot content: $(ls "$tmp/htdocs" | tr '\n' ' ')"
cmp -s "$site_dir/index.html" "$tmp/htdocs/index.html" || fail "index.html not copied"
[ -L "$tmp/enabled/psqlorm.org" ] || fail "vhost not enabled"
cmp -s "$site_dir/deploy/psqlorm.org.conf" "$tmp/conf/psqlorm.org" || fail "vhost not copied"

# Stale file in the webroot is removed, unchanged vhost gives no warning.
touch "$tmp/htdocs/stale.html"
run > "$tmp/out2" 2>&1 || { cat "$tmp/out2"; fail "second install"; }
[ ! -e "$tmp/htdocs/stale.html" ] || fail "stale file kept"
! grep -q warning "$tmp/out2" || fail "warning on unchanged vhost"

# Vhost changed on the server (certbot): kept, warning printed.
echo "# certbot" >> "$tmp/conf/psqlorm.org"
run > "$tmp/out3" 2>&1 || { cat "$tmp/out3"; fail "third install"; }
grep -q "vhost not updated, merge by hand" "$tmp/out3" || fail "no warning on changed vhost"
tail -n 1 "$tmp/conf/psqlorm.org" | grep -q certbot || fail "changed vhost overwritten"

echo "install.sh dry run: ok"
