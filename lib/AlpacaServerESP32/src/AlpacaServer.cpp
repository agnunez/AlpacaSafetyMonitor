#include "AlpacaServer.h"
#include "AlpacaDevice.h"
#include "version.h"

#define DEBUGSTREAM if(debug) debugstream

#define SETTINGS_FILE "/settings.json"
#define SETTINGS_TMP  "/settings.tmp"

using namespace alpaca;

// GET handler matching exactly one path (the stock on()/serveStatic() handlers also match
// "<path>/..." and would shadow /setup/v1/... device setup routes).
class ExactGetHandler : public AsyncWebHandler
{
    String _path;
    ArRequestHandlerFunction _fn;
public:
    ExactGetHandler(const char* path, ArRequestHandlerFunction fn) : _path(path), _fn(fn) {}
    bool canHandle(AsyncWebServerRequest *request) const override {
        return request->method() == HTTP_GET && request->url() == _path;
    }
    void handleRequest(AsyncWebServerRequest *request) override { _fn(request); }
};

AlpacaServer::AlpacaServer(const char* name)
{
    uint8_t mac_adr[6];
    esp_read_mac(mac_adr, ESP_MAC_WIFI_STA);
    snprintf(_uid, sizeof(_uid), "%02X%02X%02X%02X%02X%02X", mac_adr[0], mac_adr[1], mac_adr[2],mac_adr[3],mac_adr[4],mac_adr[5]);
    strlcpy(_name, name, sizeof(_name));
}

void AlpacaServer::begin(uint16_t udp_port, uint16_t tcp_port)
{
    if(!SPIFFS.begin(true)) {
        Serial.println(F("# Error mounting SPIFFS!"));
    }

    _portUDP = udp_port;
    _portTCP = tcp_port;
    _loadServerSettings();          // may override name / location / ports (before listening)
    _cfgPortUDP = _portUDP;
    _cfgPortTCP = _portTCP;

    DEBUGSTREAM->print("# Ascom Alpaca discovery port (UDP): ");
    DEBUGSTREAM->println(_portUDP);
    _serverUDP.listen(_portUDP);
    _serverUDP.onPacket([this](AsyncUDPPacket& udpPacket) { this->onAlpacaDiscovery(udpPacket);});

    DEBUGSTREAM->print("# Ascom Alpaca server port (TCP): ");
    DEBUGSTREAM->println(_portTCP);
    _serverTCP = new AsyncWebServer(_portTCP);
    _serverTCP->begin();

    _serverTCP->onNotFound([this](AsyncWebServerRequest *request) {
        String url = request->url();
        if (url.startsWith("/api/") || url.startsWith("/management/"))
            respondBadRequest(request, "Not implemented");     // Alpaca: unknown device / method -> 400
        else
            request->send(404, "text/plain", "Not found");
    });

    _registerCallbacks();
}

void AlpacaServer::addDevice(AlpacaDevice *device)
{
    if(_n_devices == ALPACA_MAX_DEVICES) {
        DEBUGSTREAM->println("# ERROR - max alpaca devices exceeded");
        return;
    }

    int device_number = 0;
    const char* device_type = device->getDeviceType();
    for(int i=0;i<_n_devices;i++){
        if(strcmp(_device[i]->getDeviceType(), device_type) == 0) {
            device_number++;
        }
    }
    _device[_n_devices++] = device;
    device->setAlpacaServer(this);
    device->setDeviceNumber(device_number);
    device->registerCallbacks();
}

void AlpacaServer::_registerCallbacks()
{
    _serverTCP->on("/management/apiversions", HTTP_GET, LHF(_getApiVersions));
    _serverTCP->on("/management/v1/description", HTTP_GET, LHF(_getDescription));
    _serverTCP->on("/management/v1/configureddevices", HTTP_GET, LHF(_getConfiguredDevices));

    // Server setup page: exact match so it never shadows /setup/v1/{type}/{n}/setup
    _serverTCP->addHandler(new ExactGetHandler("/setup", [](AsyncWebServerRequest *request) {
        request->send(SPIFFS, "/www/setup.html", "text/html");
    }));
    _serverTCP->serveStatic(SETTINGS_FILE, SPIFFS, SETTINGS_FILE);
    _serverTCP->serveStatic("/js", SPIFFS, "/www/js/").setCacheControl("max-age=3600");
    _serverTCP->serveStatic("/css", SPIFFS, "/www/css/").setCacheControl("max-age=3600");

    _serverTCP->on("/jsondata", HTTP_GET, LHF(_getJsondata));
    _serverTCP->on("/links", HTTP_GET, LHF(_getLinks));
    AsyncCallbackJsonWebHandler* jsonhandler = new AsyncCallbackJsonWebHandler("/jsondata", [this](AsyncWebServerRequest *request, JsonVariant& json){
       if (!this->authorize(request)) return;
       JsonObject jsonObj = json.as<JsonObject>();
       this->_readJson(jsonObj, false);
       request->send(200, F("application/json"), F("{\"received\":\"true\"}"));
    });
    _serverTCP->addHandler(jsonhandler);

    // Persist settings (state change => PUT/POST, never GET)
    _serverTCP->on("/management/v1/server/save", HTTP_PUT | HTTP_POST, LHF(_saveSettingsRoute));
    _serverTCP->on("/save_settings", HTTP_PUT | HTTP_POST, LHF(_saveSettingsRoute));
}

void AlpacaServer::_saveSettingsRoute(AsyncWebServerRequest *request)
{
    if (!authorize(request)) return;
    // No SPIFFS write from the AsyncTCP task: loop() performs it (service())
    _savePending = true;
    request->send(200, "application/json", F("{\"saved\":true,\"deferred\":true}"));
}

void AlpacaServer::service()
{
    if (_savePending) {
        _savePending = false;
        if (!saveSettings()) DEBUGSTREAM->println(F("# settings.json save failed"));
    }
}

bool AlpacaServer::authorize(AsyncWebServerRequest *request)
{
    // The hook sends the failure response itself (401 / 429)
    if (!_authHook) return true;
    return _authHook(request);
}

void AlpacaServer::_getApiVersions(AsyncWebServerRequest *request){
    respondRaw(request, "[1]");
}

void AlpacaServer::_getDescription(AsyncWebServerRequest *request){
    std::string v = "{\"ServerName\":\"";
    appendEscaped(v, _name);
    v += "\",\"Manufacturer\":\"";
    appendEscaped(v, ALPACA_MANUFACTURER);
    v += "\",\"ManufacturerVersion\":\"";
    appendEscaped(v, FW_VERSION);
    v += "\",\"Location\":\"";
    appendEscaped(v, _location);
    v += "\"}";
    respondRaw(request, v);
}

void AlpacaServer::_getConfiguredDevices(AsyncWebServerRequest *request){
    std::string v = "[";
    for(int i=0; i<_n_devices; i++) {
        if (i) v += ',';
        v += "{\"DeviceName\":\"";
        appendEscaped(v, _device[i]->getDeviceName());
        v += "\",\"DeviceType\":\"";
        appendEscaped(v, _device[i]->deviceTypeName());
        v += "\",\"DeviceNumber\":";
        v += std::to_string((int)_device[i]->getDeviceNumber());
        v += ",\"UniqueID\":\"";
        appendEscaped(v, _device[i]->getDeviceUID());
        v += "\"}";
    }
    v += "]";
    respondRaw(request, v);
}

// ---------------------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------------------
const char* AlpacaServer::_rawParam(AsyncWebServerRequest *request, const char* name)
{
    for(size_t i=0; i< request->args(); i++) {
        if (request->argName(i).equalsIgnoreCase(name)) {
            return request->arg(i).c_str();
        }
    }
    return nullptr;
}

ParseStatus AlpacaServer::getBool(AsyncWebServerRequest *request, const char* name, bool &value)
{
    return parseBool(_rawParam(request, name), value);
}
ParseStatus AlpacaServer::getInt32(AsyncWebServerRequest *request, const char* name, int32_t &value)
{
    return parseInt32(_rawParam(request, name), value);
}
ParseStatus AlpacaServer::getUInt32(AsyncWebServerRequest *request, const char* name, uint32_t &value)
{
    return parseUInt32(_rawParam(request, name), value);
}
ParseStatus AlpacaServer::getDouble(AsyncWebServerRequest *request, const char* name, double &value)
{
    return parseDouble(_rawParam(request, name), value);
}
ParseStatus AlpacaServer::getString(AsyncWebServerRequest *request, const char* name, std::string &value)
{
    const char* p = _rawParam(request, name);
    if (!p) return ParseStatus::Missing;
    value = p;
    return ParseStatus::Ok;
}

static const char* statusText(ParseStatus st) { return st == ParseStatus::Missing ? "Missing parameter: " : "Invalid value for parameter: "; }

#define ALPACA_REQUIRE(call) \
    ParseStatus st = call; \
    if (st == ParseStatus::Ok) return true; \
    std::string msg = statusText(st); msg += name; \
    respondBadRequest(request, msg.c_str()); \
    return false;

bool AlpacaServer::requireBool(AsyncWebServerRequest *request, const char* name, bool &value)        { ALPACA_REQUIRE(getBool(request, name, value)) }
bool AlpacaServer::requireInt32(AsyncWebServerRequest *request, const char* name, int32_t &value)    { ALPACA_REQUIRE(getInt32(request, name, value)) }
bool AlpacaServer::requireDouble(AsyncWebServerRequest *request, const char* name, double &value)    { ALPACA_REQUIRE(getDouble(request, name, value)) }
bool AlpacaServer::requireString(AsyncWebServerRequest *request, const char* name, std::string &value) { ALPACA_REQUIRE(getString(request, name, value)) }

// ---------------------------------------------------------------------------------------
// Responses
// ---------------------------------------------------------------------------------------
void AlpacaServer::_send(AsyncWebServerRequest *request, const Value& value, int error_number, const char* error_message)
{
    uint32_t clientTransactionID = parseClientTransactionId(_rawParam(request, "ClientTransactionID"));
    uint32_t serverTransactionID = _serverTransactionID.fetch_add(1) + 1;
    std::string body = buildResponse(value, clientTransactionID, serverTransactionID, error_number, error_message);
    request->send(200, ALPACA_JSON_TYPE, String(body.c_str()));
    if (debug) {
        debugstream->print("# Alpaca ");
        debugstream->print(request->url());
        debugstream->print(" -> ");
        debugstream->println(body.c_str());
    }
}

void AlpacaServer::respondOk(AsyncWebServerRequest *request)                          { _send(request, Value::none(), 0, ""); }
void AlpacaServer::respondBool(AsyncWebServerRequest *request, bool value)            { _send(request, Value::fromBool(value), 0, ""); }
void AlpacaServer::respondInt(AsyncWebServerRequest *request, int32_t value)          { _send(request, Value::fromInt(value), 0, ""); }
void AlpacaServer::respondUInt(AsyncWebServerRequest *request, uint32_t value)        { _send(request, Value::fromUInt(value), 0, ""); }
void AlpacaServer::respondDouble(AsyncWebServerRequest *request, double value)        { _send(request, Value::fromDouble(value), 0, ""); }
void AlpacaServer::respondString(AsyncWebServerRequest *request, const char* value)   { _send(request, Value::fromString(value ? value : ""), 0, ""); }
void AlpacaServer::respondStringArray(AsyncWebServerRequest *request, const std::vector<std::string>& value) { _send(request, Value::fromStringArray(value), 0, ""); }
void AlpacaServer::respondRaw(AsyncWebServerRequest *request, const std::string& json) { _send(request, Value::raw(json), 0, ""); }
void AlpacaServer::respondError(AsyncWebServerRequest *request, int error_number, const char* error_message)
{
    _send(request, Value::none(), error_number, error_message);
}
void AlpacaServer::respondBadRequest(AsyncWebServerRequest *request, const char* message)
{
    request->send(400, "text/plain", message);
}

// ---------------------------------------------------------------------------------------
// Discovery
// ---------------------------------------------------------------------------------------
void AlpacaServer::onAlpacaDiscovery(AsyncUDPPacket& udpPacket)
{
    int length = udpPacket.length();
    if (length < 16)
        return;

    AlpacaDiscoveryPacket* alpaca_packet = (AlpacaDiscoveryPacket*)udpPacket.data();
    if (!alpaca_packet->valid()) {
        DEBUGSTREAM->println("# Alpaca Discovery - Header mismatch");
        return;
    }

    uint8_t resp_buf[24];
    int resp_len = snprintf((char *)resp_buf, sizeof(resp_buf), "{\"AlpacaPort\":%d}", _portTCP);
    _serverUDP.writeTo(resp_buf, resp_len, udpPacket.remoteIP(), udpPacket.remotePort());
}

// ---------------------------------------------------------------------------------------
// setup helpers / settings
// ---------------------------------------------------------------------------------------
void AlpacaServer::_getJsondata(AsyncWebServerRequest *request)
{
    DynamicJsonDocument doc(1024);
    JsonObject root = doc.to<JsonObject>();
    _writeJson(root);
    String ser_json;
    serializeJson(root, ser_json);
    request->send(200, ALPACA_JSON_TYPE, ser_json);
}

void AlpacaServer::_getLinks(AsyncWebServerRequest *request)
{
    DynamicJsonDocument doc(1536);
    JsonObject root = doc.to<JsonObject>();
    root[F("Server")] = F("/setup");
    for(int i=0; i<_n_devices; i++) {
        root[_device[i]->getDeviceName()] = _device[i]->getDeviceURL();
    }
    String ser_json;
    serializeJson(root, ser_json);
    request->send(200, ALPACA_JSON_TYPE, ser_json);
}

void AlpacaServer::_readJson(JsonObject &root, bool atBoot)
{
    const char* name = root[F("Name")];
    if (!name) name = root[F("name")];
    if (name && *name)
        strlcpy(_name, name, sizeof(_name));
    const char* loc = root[F("Location")];
    if (loc)
        strlcpy(_location, loc, sizeof(_location));
    uint16_t tcp = root[F("TCP_port")] | _cfgPortTCP;
    uint16_t udp = root[F("UDP_port")] | _cfgPortUDP;
    if (tcp == 0) tcp = _cfgPortTCP;
    if (udp == 0) udp = _cfgPortUDP;
    if (atBoot) {
        _portTCP = tcp;
        _portUDP = udp;
    }
    _cfgPortTCP = tcp;      // takes effect after reboot
    _cfgPortUDP = udp;
}

void AlpacaServer::_writeJson(JsonObject &root)
{
    root[F("Name")] = _name;
    root[F("Location")] = _location;
    root[F("UID")] = _uid;
    root[F("TCP_port")] = _cfgPortTCP;     // effective after reboot
    root[F("UDP_port")] = _cfgPortUDP;
}

static void recoverSettingsFile()
{
    // A crash between remove(settings) and rename(tmp) leaves a complete tmp file behind
    if (!SPIFFS.exists(SETTINGS_FILE) && SPIFFS.exists(SETTINGS_TMP))
        SPIFFS.rename(SETTINGS_TMP, SETTINGS_FILE);
}

void AlpacaServer::_loadServerSettings()
{
    recoverSettingsFile();
    File file = SPIFFS.open(SETTINGS_FILE, FILE_READ);
    if(!file) return;
    DynamicJsonDocument doc(4096);
    DeserializationError error = deserializeJson(doc, file);
    file.close();
    if (error) return;
    JsonObject root = doc.as<JsonObject>();
    _readJson(root, true);
}

bool AlpacaServer::saveSettings()
{
    DynamicJsonDocument doc(4096);
    JsonObject root = doc.to<JsonObject>();
    _writeJson(root);
    for(int i=0; i<_n_devices; i++) {
        JsonObject json_obj = root.createNestedObject(_device[i]->getDeviceUID());
        _device[i]->aWriteJson(json_obj);
        // settings.json holds names/descriptions/ports only: no configuration, no live state
        json_obj.remove(F("Configuration"));
        json_obj.remove(F("State"));
    }
    if (doc.overflowed()) {
        DEBUGSTREAM->println(F("# settings document overflowed, not saving"));
        return false;
    }
    // Atomic replace: write a temp file completely, verify, then swap
    File file = SPIFFS.open(SETTINGS_TMP, FILE_WRITE);
    if(!file) {
        DEBUGSTREAM->println(F("# SPIFFS could not create settings.tmp"));
        return false;
    }
    size_t expected = measureJson(doc);
    size_t written = serializeJson(doc, file);
    file.close();
    if (written == 0 || written != expected) {
        DEBUGSTREAM->println(F("# failed to write settings.tmp"));
        SPIFFS.remove(SETTINGS_TMP);
        return false;
    }
    SPIFFS.remove(SETTINGS_FILE);
    if (!SPIFFS.rename(SETTINGS_TMP, SETTINGS_FILE)) {
        DEBUGSTREAM->println(F("# rename settings.tmp failed"));
        return false;
    }
    return true;
}

bool AlpacaServer::loadSettings()
{
    recoverSettingsFile();
    DynamicJsonDocument doc(4096);

    File file = SPIFFS.open(SETTINGS_FILE, FILE_READ);
    if(!file) {
        DEBUGSTREAM->println(F("# SPIFFS could not open settings.json"));
        return false;
    }
    DeserializationError error = deserializeJson(doc, file);
    JsonObject root = doc.as<JsonObject>();
    file.close();
    if(error) {
        DEBUGSTREAM->println(F("# ArduinoJson failed to parse settings.json"));
        return false;
    }
    _readJson(root, false);
    for(int i=0; i<_n_devices; i++) {
        JsonObject json_obj = root[_device[i]->getDeviceUID()];
        if(json_obj) {
            // Only "General" (name / description) is taken from the file; nothing safety or
            // roof related (older files may still contain Configuration blocks) is applied.
            json_obj.remove(F("Configuration"));
            json_obj.remove(F("State"));
            _device[i]->aReadJson(json_obj);
        }
    }
    return true;
}
