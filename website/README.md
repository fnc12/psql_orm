# psqlorm.org

Static site for psql_orm, replacing the WordPress site on EasyWP. Plain HTML and CSS, no build step.

- `index.html`, `pricing-and-license/index.html` (old WordPress URL kept), `404.html`
- `css/style.css`, `img/` (images taken from the old site)
- `deploy/psqlorm.org.conf` — nginx vhost (HTTP; certbot adds HTTPS)
- `deploy/install.sh` — install on the VPS: `site` copies files to `/var/www/psqlorm.org/htdocs`, enables the vhost and makes the nginx logs readable for the deploying user, `cert` gets a Let's Encrypt certificate. Needs only `sh`, `cp`, `cmp`, `nginx`, `certbot` (no rsync).
- `tests/check_site.py` — pages parse, local links and images exist, no WordPress leftovers, every top-level file is in the `content` list of `install.sh`
- `tests/test_install.sh` — dry run of `install.sh site` without root (temp paths, `SUDO=` empty, nginx stubbed)

## Check

```
python3 website/tests/check_site.py
sh website/tests/test_install.sh
```

## Deploy (my-vps)

1. From a copy of `website/` on the VPS: `sh deploy/install.sh site`, then `curl -H 'Host: psqlorm.org' http://127.0.0.1/` must return the home page.
2. In Namecheap DNS set the `A` records of `psqlorm.org` and `www` to the VPS address (`5.189.191.22`), remove the EasyWP ones.
3. When `dig +short psqlorm.org` shows the VPS: `sh deploy/install.sh cert`. Renewal is done by the certbot timer already on the VPS.

Updating content later: edit files here, copy `website/` to the VPS and run `sh deploy/install.sh site` again. Only the content is updated. The vhost is never overwritten once installed, because certbot adds the HTTPS server to it. The script keeps a copy of `deploy/psqlorm.org.conf` as last installed in `/etc/nginx/psqlorm.org.conf.repo` and compares the repo conf with that copy, not with the live vhost, so certbot's changes give no warning. If `deploy/psqlorm.org.conf` changed, the script prints `vhost not updated, merge by hand` on every run until the change is merged into `/etc/nginx/sites-available/psqlorm.org` by hand and recorded:

```
sudo nginx -t && sudo systemctl reload nginx
sudo cp deploy/psqlorm.org.conf /etc/nginx/psqlorm.org.conf.repo
```

On a server installed before the copy existed, the first `site` run records the current repo conf as the installed one and prints a note.

## Logs (telemetry)

nginx writes `/var/log/nginx/psqlorm-acc.log` and `psqlorm-err.log` (`www-data:adm 0640`, rotated by the stock nginx logrotate). `install.sh site` adds the deploying user (`fnc`) to group `adm`, so the team reads them without sudo:

```
hq-ssh my-vps "tail -n 100 /var/log/nginx/psqlorm-acc.log /var/log/nginx/psqlorm-err.log"
hq-ssh my-vps "zgrep ' 404 ' /var/log/nginx/psqlorm-acc.log*"
```

Page rendering is checked with headless Chrome screenshots.
