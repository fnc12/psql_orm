#!/bin/sh
# Dry run of deploy/install.sh without root: temp paths, no sudo, nginx test and reload stubbed.
set -eu

site_dir=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# run [site dir]: install.sh site from the given copy of website/ (default: this one).
run() {
    SUDO= WEBROOT="$tmp/htdocs" CONF="$tmp/conf/psqlorm.org" REPO_CONF="$tmp/conf/psqlorm.org.conf.repo" ENABLED="$tmp/enabled" \
        NGINX_TEST=true NGINX_RELOAD=true LOG_READER= sh "${1:-$site_dir}/deploy/install.sh" site
}
fail() { echo "FAIL: $*" >&2; exit 1; }

run > "$tmp/out1" 2>&1 || { cat "$tmp/out1"; fail "first install"; }
[ "$(ls "$tmp/htdocs" | tr '\n' ' ')" = "404.html css img index.html pricing-and-license robots.txt " ] \
    || fail "webroot content: $(ls "$tmp/htdocs" | tr '\n' ' ')"
cmp -s "$site_dir/index.html" "$tmp/htdocs/index.html" || fail "index.html not copied"
[ -L "$tmp/enabled/psqlorm.org" ] || fail "vhost not enabled"
cmp -s "$site_dir/deploy/psqlorm.org.conf" "$tmp/conf/psqlorm.org" || fail "vhost not copied"
cmp -s "$site_dir/deploy/psqlorm.org.conf" "$tmp/conf/psqlorm.org.conf.repo" || fail "repo conf copy not kept"
! grep -q warning "$tmp/out1" || fail "warning on first install"

# Stale file in the webroot is removed, unchanged vhost gives no warning.
touch "$tmp/htdocs/stale.html"
run > "$tmp/out2" 2>&1 || { cat "$tmp/out2"; fail "second install"; }
[ ! -e "$tmp/htdocs/stale.html" ] || fail "stale file kept"
! grep -q warning "$tmp/out2" || fail "warning on unchanged vhost"

# Vhost changed on the server (certbot), repo conf unchanged: kept, no warning.
echo "# certbot" >> "$tmp/conf/psqlorm.org"
run > "$tmp/out3" 2>&1 || { cat "$tmp/out3"; fail "third install"; }
! grep -q warning "$tmp/out3" || fail "warning after certbot with unchanged repo conf"
tail -n 1 "$tmp/conf/psqlorm.org" | grep -q certbot || fail "certbot vhost overwritten"

# Repo conf changed: vhost kept, warning printed on every run until the copy is updated.
cp -R "$site_dir" "$tmp/site"
echo "# new location" >> "$tmp/site/deploy/psqlorm.org.conf"
for n in 4 5; do
    run "$tmp/site" > "$tmp/out$n" 2>&1 || { cat "$tmp/out$n"; fail "install $n"; }
    grep -q "vhost not updated, merge by hand" "$tmp/out$n" || fail "no warning on changed repo conf (run $n)"
done
tail -n 1 "$tmp/conf/psqlorm.org" | grep -q certbot || fail "vhost overwritten on changed repo conf"
cp "$tmp/site/deploy/psqlorm.org.conf" "$tmp/conf/psqlorm.org.conf.repo"
run "$tmp/site" > "$tmp/out6" 2>&1 || { cat "$tmp/out6"; fail "install after merge"; }
! grep -q warning "$tmp/out6" || fail "warning after merge recorded"

# Installed before the copy existed: copy recorded with a note, no warning.
rm "$tmp/conf/psqlorm.org.conf.repo"
run > "$tmp/out7" 2>&1 || { cat "$tmp/out7"; fail "install without repo conf copy"; }
grep -q "^note: .*recorded from deploy/psqlorm.org.conf" "$tmp/out7" || fail "no note on missing repo conf copy"
! grep -q warning "$tmp/out7" || fail "warning on missing repo conf copy"
cmp -s "$site_dir/deploy/psqlorm.org.conf" "$tmp/conf/psqlorm.org.conf.repo" || fail "repo conf copy not recorded"

echo "install.sh dry run: ok"
