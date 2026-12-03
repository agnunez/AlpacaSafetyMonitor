#pragma once

class AsyncWebServer;

// Serves the web UI embedded in the firmware by scripts/web_assets.py (sources in web/):
// /setup, /js/*, /css/*. Exact path match, gzip-encoded, ETag + "Cache-Control: no-cache" so
// browsers revalidate (cheap 304) and never keep an old UI after a firmware update.
void registerWebUi(AsyncWebServer* server);
