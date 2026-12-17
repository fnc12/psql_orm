#!/bin/sh
# Installs the static psqlorm.org site on the VPS (nginx + certbot already there).
# Run from the website/ directory as a sudoer:  sh deploy/install.sh
# Step "cert" needs psqlorm.org and www.psqlorm.org to resolve to this VPS.
set -eu

site_dir=$(cd "$(dirname "$0")/.." && pwd)
webroot=/var/www/psqlorm.org/htdocs
conf=/etc/nginx/sites-available/psqlorm.org

step=${1:-site}

case "$step" in
site)
    sudo mkdir -p "$webroot"
    sudo rsync -a --delete --exclude deploy --exclude tests --exclude README.md "$site_dir/" "$webroot/"
    sudo chown -R root:www-data "$webroot"
    if [ ! -e "$conf" ]; then
        sudo cp "$site_dir/deploy/psqlorm.org.conf" "$conf"
        sudo ln -sf "$conf" /etc/nginx/sites-enabled/psqlorm.org
    fi
    sudo nginx -t
    sudo systemctl reload nginx
    echo "site installed: curl -H 'Host: psqlorm.org' http://127.0.0.1/"
    ;;
cert)
    sudo certbot --nginx --non-interactive --agree-tos --redirect \
        -m fnc12@me.com -d psqlorm.org -d www.psqlorm.org
    echo "certificate installed, renewal by the existing certbot timer"
    ;;
*)
    echo "usage: sh deploy/install.sh [site|cert]" >&2
    exit 2
    ;;
esac
