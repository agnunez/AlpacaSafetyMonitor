#include "WebUi.h"

#include <ESPAsyncWebServer.h>
#include <string.h>

#include "web_assets_data.h"   // generated in the build dir by scripts/web_assets.py

namespace {

// One handler for all embedded files. Exact match on purpose: the stock on() handlers also
// match "<path>/...", and "/setup" must not shadow /setup/v1/{type}/{n}/setup.
class EmbeddedAssetHandler : public AsyncWebHandler {
public:
    bool canHandle(AsyncWebServerRequest* request) const override {
        if (request->method() != HTTP_GET && request->method() != HTTP_HEAD) return false;
        return find(request->url()) != nullptr;
    }

    void handleRequest(AsyncWebServerRequest* request) override {
        const WebAsset* a = find(request->url());
        if (!a) { request->send(404); return; }

        if (const AsyncWebHeader* h = request->getHeader("If-None-Match")) {
            if (h->value() == a->etag) {
                AsyncWebServerResponse* r = request->beginResponse(304);
                r->addHeader("ETag", a->etag);
                r->addHeader("Cache-Control", "no-cache");
                request->send(r);
                return;
            }
        }
        // The data lives in flash (const array): the response streams it without a RAM copy.
        AsyncWebServerResponse* r = request->beginResponse(200, a->mime, a->data, a->len);
        r->addHeader("Content-Encoding", "gzip");
        r->addHeader("ETag", a->etag);
        r->addHeader("Cache-Control", "no-cache");
        request->send(r);
    }

private:
    static const WebAsset* find(const String& url) {
        for (size_t i = 0; i < kWebAssetCount; i++) {
            if (url == kWebAssets[i].uri) return &kWebAssets[i];
        }
        return nullptr;
    }
};

}  // namespace

void registerWebUi(AsyncWebServer* server)
{
    server->addHandler(new EmbeddedAssetHandler());
}
