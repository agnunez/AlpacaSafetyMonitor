#pragma once
#include "AlpacaServer.h"

// Base class of every Alpaca device. Implements the common ASCOM members
// (connected/connect/disconnect/connecting/devicestate/description/driverinfo/driverversion/
// interfaceversion/name/supportedactions/action/command*).
//
// "Connected" is only a client-facing flag: the firmware keeps running its safety / roof logic
// regardless. Device specific members (registered with createCallBack()) answer NotConnected
// (0x407) while the flag is false.
class AlpacaDevice
{
    protected:
        AlpacaServer* _alpacaServer = nullptr;
        char _device_name[64] = "";
        char _device_type[32] = "";      // lower case, used in URLs
        char _device_uid[48] = "";
        char _device_desc[96] = "Alpaca ESP32 driver";
        char _device_url[80] = "";       // /setup/v1/{type}/{n}/setup
        int8_t _device_number = -1;
        std::atomic<bool> _connected{false};

        virtual void _setSetupPage();
        void _getJsondata(AsyncWebServerRequest *request);
        // requiresConnection=false for members that must always work
        void createCallBack(ArRequestHandlerFunction fn, WebRequestMethodComposite type, const char command[], bool requiresConnection=true);

        // ---- device specific hooks ----
        virtual int interfaceVersion() const = 0;
        // Names of the real Actions (supportedactions). Default: none.
        virtual void supportedActions(std::vector<std::string>& out) const { (void)out; }
        // Called for a supported action (name matched case-insensitively). Must send a response.
        virtual void executeAction(AsyncWebServerRequest *request, const char* action, const char* parameters);
        // Operational state list for devicestate (omit unimplemented properties)
        virtual void writeDeviceState(alpaca::StateList& list) { (void)list; }
        // Tab of the existing /setup UI that /setup/v1/{type}/{n}/setup redirects to
        virtual const char* setupTab() const { return "tab-devices"; }

        bool requireConnected(AsyncWebServerRequest *request);
        // Adds TimeStamp to a state list when the wall clock is set (NTP); otherwise omitted
        static void addTimeStamp(alpaca::StateList& list);

        void aPutAction(AsyncWebServerRequest *request);
        void aPutCommandNotImplemented(AsyncWebServerRequest *request);
        void aGetConnected(AsyncWebServerRequest *request);
        void aPutConnected(AsyncWebServerRequest *request);
        void aPutConnect(AsyncWebServerRequest *request);
        void aPutDisconnect(AsyncWebServerRequest *request);
        void aGetConnecting(AsyncWebServerRequest *request);
        void aGetDeviceState(AsyncWebServerRequest *request);
        void aGetDescription(AsyncWebServerRequest *request);
        void aGetDriverInfo(AsyncWebServerRequest *request);
        void aGetDriverVersion(AsyncWebServerRequest *request);
        void aGetInterfaceVersion(AsyncWebServerRequest *request);
        void aGetName(AsyncWebServerRequest *request);
        void aGetSupportedActions(AsyncWebServerRequest *request);
    public:
        virtual ~AlpacaDevice() {}
        virtual void registerCallbacks();
        virtual const char* deviceTypeName() const = 0;
        void setAlpacaServer(AlpacaServer *alpaca_server) { _alpacaServer = alpaca_server; }
        void setDeviceNumber( int8_t device_number);
        uint8_t getDeviceNumber() { return _device_number; }
        const char* getDeviceType() { return _device_type; }
        const char* getDeviceName() { return _device_name; };
        const char* getDeviceUID() { return _device_uid; }
        const char* getDeviceURL() { return _device_url; };
        bool isConnected() const { return _connected; }
        virtual void aReadJson(JsonObject &root);
        virtual void aWriteJson(JsonObject &root);
};
