#pragma once
#include <Arduino.h>
#include <SPIFFS.h>
#include <esp_system.h>
#include <AsyncUDP.h>
#include <ESPAsyncWebServer.h>
#include <AsyncJson.h>
#include <ArduinoJson.h>
#include <functional>
#include <atomic>
#include <string>
#include <vector>

#include "AlpacaHelpers.h"
#include "AlpacaCore.h"

// Lambda Handler Function for calling object function
#define LHF(method) (ArRequestHandlerFunction)[this](AsyncWebServerRequest *request){this->method(request);}

// Forward declare AlpacaDevice to avoid circular includes
class AlpacaDevice;

class AlpacaServer
{
    private:
        AsyncWebServer* _serverTCP = nullptr;
        AsyncUDP        _serverUDP;
        // Ports actually bound / advertised by discovery. Fixed in begin().
        uint16_t        _portTCP = 80;
        uint16_t        _portUDP = 32227;
        // Ports stored in settings.json; a change only takes effect after a reboot
        // (the server is already listening when the web UI changes them).
        uint16_t        _cfgPortTCP = 80;
        uint16_t        _cfgPortUDP = 32227;
        std::atomic<uint32_t> _serverTransactionID{0};
        char            _uid[13];
        char            _name[48];
        char            _location[48] = "Observatory";
        AlpacaDevice*   _device[ALPACA_MAX_DEVICES];
        int             _n_devices = 0;

        void _registerCallbacks();
        void _getApiVersions(AsyncWebServerRequest *request);
        void _getDescription(AsyncWebServerRequest *request);
        void _getConfiguredDevices(AsyncWebServerRequest *request);
        const char* _rawParam(AsyncWebServerRequest *request, const char* name);
        void _readJson(JsonObject &root, bool atBoot);
        void _writeJson(JsonObject &root);
        void _getJsondata(AsyncWebServerRequest *request);
        void _getLinks(AsyncWebServerRequest *request);
        void _loadServerSettings();
        void _saveSettingsRoute(AsyncWebServerRequest *request);
        std::function<bool(AsyncWebServerRequest*)> _authHook;
        volatile bool _savePending = false;

    public:
        bool            debug = false;      // echo every response to debugstream
        Stream*         debugstream = &Serial;

        AlpacaServer(const char* name);
        // Server-level settings (name, location, ports) are read from settings.json BEFORE the
        // sockets are opened, so the advertised ports are always the real ones. Port changes made
        // later (web UI) are stored but only take effect after a reboot.
        void begin(uint16_t udp_port, uint16_t tcp_port);
        void addDevice(AlpacaDevice *device);

        // ---- parameters (names are case-insensitive) ----
        alpaca::ParseStatus getBool  (AsyncWebServerRequest *request, const char* name, bool &value);
        alpaca::ParseStatus getInt32 (AsyncWebServerRequest *request, const char* name, int32_t &value);
        alpaca::ParseStatus getUInt32(AsyncWebServerRequest *request, const char* name, uint32_t &value);
        alpaca::ParseStatus getDouble(AsyncWebServerRequest *request, const char* name, double &value);
        alpaca::ParseStatus getString(AsyncWebServerRequest *request, const char* name, std::string &value);
        // require*: on Missing/Invalid they send HTTP 400 (plain text) and return false
        bool requireBool  (AsyncWebServerRequest *request, const char* name, bool &value);
        bool requireInt32 (AsyncWebServerRequest *request, const char* name, int32_t &value);
        bool requireDouble(AsyncWebServerRequest *request, const char* name, double &value);
        bool requireString(AsyncWebServerRequest *request, const char* name, std::string &value);

        // ---- responses (HTTP 200 + Alpaca envelope) ----
        void respondOk(AsyncWebServerRequest *request);                         // no Value
        void respondBool(AsyncWebServerRequest *request, bool value);
        void respondInt(AsyncWebServerRequest *request, int32_t value);
        void respondUInt(AsyncWebServerRequest *request, uint32_t value);
        void respondDouble(AsyncWebServerRequest *request, double value);       // NaN/Inf -> ValueNotSet
        void respondString(AsyncWebServerRequest *request, const char* value);
        void respondStringArray(AsyncWebServerRequest *request, const std::vector<std::string>& value);
        void respondRaw(AsyncWebServerRequest *request, const std::string& json);
        void respondError(AsyncWebServerRequest *request, int error_number, const char* error_message);
        // HTTP 400 plain text (bad / missing parameter, unknown API route)
        void respondBadRequest(AsyncWebServerRequest *request, const char* message);

        bool loadSettings();
        bool saveSettings();
        // Call from loop(): performs a settings.json save requested by a handler
        void service();
        void onAlpacaDiscovery(AsyncUDPPacket& udpPacket);
        AsyncWebServer* getServerTCP() { return _serverTCP; }
        uint16_t getTcpPort() const { return _portTCP; }
        // Optional auth hook for mutating setup endpoints (jsondata PUT/POST, save).
        // The hook must return true when the request is authorized; on false it must have sent
        // the failure response itself (401 / 429) -- authorize() sends nothing.
        void setAuthHook(std::function<bool(AsyncWebServerRequest*)> hook) { _authHook = hook; }
        bool authorize(AsyncWebServerRequest *request);
        const char* getUID() { return _uid; }

    private:
        void _send(AsyncWebServerRequest *request, const alpaca::Value& value, int error_number, const char* error_message);
};
