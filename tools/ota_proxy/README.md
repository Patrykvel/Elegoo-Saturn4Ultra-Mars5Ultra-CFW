# CFW OTA CORS Proxy (Cloudflare Worker)

Stateless, zero-logging CORS proxy so WebGUI OTA downloads stream directly from
GitHub Releases and increment GitHub's built-in per-target `download_count`.

- **No storage / no logs / no tracking:** client IP, cookies, `Referer`, and
  `User-Agent` are not forwarded to GitHub.
- **Strict whitelist:** only `/vX.Y.Z/cfw_update_<target>.tar.gz` from
  `Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW` is served.
- **Automatic fallback:** GitHub Pages still mirrors the `.tar.gz` files as
  `pages_url` in `updates/latest.json`, and WebGUI falls back to it if the
  Worker is unavailable.

## Setup (Free Cloudflare Account — 100k req/day)

1. Log in to [Cloudflare Dashboard](https://dash.cloudflare.com/) → **Workers & Pages** → **Create** → **Create Worker**.
2. Name it e.g. `cfw-ota`, click **Deploy**, then **Edit code**.
3. Replace the default code with [`worker.js`](worker.js) and click **Deploy**.
4. Test the Worker URL (replace `<subdomain>` with yours):
   ```bash
   curl -I https://cfw-ota.<subdomain>.workers.dev/v1.4.9/cfw_update_s4u12k_revB.tar.gz
   ```
   Expected: `HTTP/2 200`, `access-control-allow-origin: *`, and `content-length`.
5. In GitHub repo **Settings → Secrets and variables → Actions → Variables**, add:
   - Name: `OTA_PROXY_URL`
   - Value: `https://cfw-ota.<subdomain>.workers.dev`
6. Re-run the **Publish CFW Updates (GitHub Pages)** workflow once (or publish the next release) so `updates/latest.json` starts pointing to the Worker. Existing printers on `v1.4.9` and earlier read `asset.url` from `latest.json` and will use it automatically.
