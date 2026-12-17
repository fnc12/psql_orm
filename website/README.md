# psqlorm.org

Static site for psql_orm, replacing the WordPress site on EasyWP. Plain HTML and CSS, no build step.

- `index.html`, `pricing-and-license/index.html` (old WordPress URL kept), `404.html`
- `css/style.css`, `img/` (images taken from the old site)
- `deploy/psqlorm.org.conf` — nginx vhost (HTTP; certbot adds HTTPS)
- `deploy/install.sh` — install on the VPS: `site` copies files to `/var/www/psqlorm.org/htdocs` and enables the vhost, `cert` gets a Let's Encrypt certificate
- `tests/check_site.py` — pages parse, local links and images exist, no WordPress leftovers

## Check

```
python3 website/tests/check_site.py
```

## Deploy (my-vps)

1. From a copy of `website/` on the VPS: `sh deploy/install.sh site`, then `curl -H 'Host: psqlorm.org' http://127.0.0.1/` must return the home page.
2. In Namecheap DNS set the `A` records of `psqlorm.org` and `www` to the VPS address (`5.189.191.22`), remove the EasyWP ones.
3. When `dig +short psqlorm.org` shows the VPS: `sh deploy/install.sh cert`. Renewal is done by the certbot timer already on the VPS.

Updating content later: edit files here, copy `website/` to the VPS and run `sh deploy/install.sh site` again.
