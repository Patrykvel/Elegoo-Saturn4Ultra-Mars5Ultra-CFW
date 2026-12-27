/**
 * Privacy-preserving CORS proxy for CFW WebGUI OTA updates.
 *
 * Streams `cfw_update_<target>_v<X.Y.Z>.tar.gz` (and legacy `cfw_update_<target>.tar.gz`) directly from GitHub Releases so browser
 * `fetch()` works with CORS and GitHub's native release `download_count` counts
 * OTA updates per printer model.
 *
 * Privacy guarantees:
 *   - No database, no KV, no logs, no cookies, no analytics.
 *   - Client IP, cookies, Referer, and browser User-Agent are NOT forwarded.
 *   - Only whitelisted `cfw_update_<target>[_v<X.Y.Z>].tar.gz` release assets are served.
 */

const REPO = "Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW";
const PATH_RE = /^\/(v[0-9]+(?:\.[0-9]+)+(?:-[A-Za-z0-9._-]+)?)\/(cfw_update_[A-Za-z0-9_]+(?:_v[0-9][0-9A-Za-z._-]*)?\.tar\.gz)$/;

const CORS_HEADERS = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, HEAD, OPTIONS",
  "Access-Control-Expose-Headers": "Content-Length",
  "Access-Control-Max-Age": "86400",
};

export default {
  async fetch(request) {
    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: CORS_HEADERS });
    }
    if (request.method !== "GET" && request.method !== "HEAD") {
      return new Response("Method Not Allowed", { status: 405, headers: CORS_HEADERS });
    }

    const url = new URL(request.url);
    const match = url.pathname.match(PATH_RE);
    if (!match) {
      return new Response("Not Found", { status: 404, headers: CORS_HEADERS });
    }

    const [, tag, file] = match;
    const upstreamUrl = `https://github.com/${REPO}/releases/download/${tag}/${file}`;

    const upstream = await fetch(upstreamUrl, {
      method: request.method,
      redirect: "follow",
      headers: { "User-Agent": "cfw-ota-proxy" },
      cf: { cacheTtl: 0, cacheEverything: false },
    });

    if (!upstream.ok) {
      return new Response("Upstream error", {
        status: upstream.status,
        headers: CORS_HEADERS,
      });
    }

    const headers = new Headers(CORS_HEADERS);
    headers.set("Content-Type", upstream.headers.get("Content-Type") || "application/gzip");
    headers.set("Cache-Control", "no-store");
    const len = upstream.headers.get("Content-Length");
    if (len) headers.set("Content-Length", len);

    return new Response(request.method === "HEAD" ? null : upstream.body, {
      status: 200,
      headers,
    });
  },
};
