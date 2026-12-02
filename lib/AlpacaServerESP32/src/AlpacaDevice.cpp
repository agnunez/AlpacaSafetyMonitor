#include "AlpacaDevice.h"
#include "version.h"
#include <time.h>

#define DEBUGSTREAM if(_alpacaServer->debug) _alpacaServer->debugstream

using namespace alpaca;

void AlpacaDevice::createCallBack(ArRequestHandlerFunction fn, WebRequestMethodComposite type, const char command[], bool requiresConnection)
{
    char url[96];
    snprintf(url, sizeof(url), ALPACA_DEVICE_COMMAND, _device_type, _device_number, command);
    DEBUGSTREAM->print("# Register handler for \"");
    DEBUGSTREAM->print(url);
    DEBUGSTREAM->println("\"");

    if (requiresConnection) {
        _alpacaServer->getServerTCP()->on(url, type, [this, fn](AsyncWebServerRequest *request) {
            if (!requireConnected(request)) return;
            fn(request);
        });
    } else {
        _alpacaServer->getServerTCP()->on(url, type, fn);
    }
}

bool AlpacaDevice::requireConnected(AsyncWebServerRequest *request)
{
    if (_connected) return true;
    _alpacaServer->respondError(request, ErrNotConnected, "Device is not connected");
    return false;
}

void AlpacaDevice::addTimeStamp(StateList& list)
{
    time_t now = time(nullptr);
    if (now > 1700000000)            // wall clock has been set (NTP); otherwise omit
        list.addTimeStamp((int64_t)now);
}

void AlpacaDevice::_setSetupPage()
{
    char url[96];
    snprintf(url, sizeof(url), ALPACA_DEVICE_COMMAND, _device_type, _device_number, "jsondata");
    this->createCallBack(LHF(_getJsondata), HTTP_GET, "jsondata", false);
    AsyncCallbackJsonWebHandler* jsonhandler = new AsyncCallbackJsonWebHandler(url, [this](AsyncWebServerRequest *request, JsonVariant& json) {
       if (!_alpacaServer->authorize(request)) return;
       JsonObject jsonObj = json.as<JsonObject>();
       this->aReadJson(jsonObj);
       request->send(200, F("application/json"), F("{\"received\":\"true\"}"));
    });
    _alpacaServer->getServerTCP()->addHandler(jsonhandler);

    // ASCOM device setup URL: /setup/v1/{type}/{n}/setup -> the existing web UI
    _alpacaServer->getServerTCP()->on(_device_url, HTTP_GET, [this](AsyncWebServerRequest *request) {
        String target = String("/setup#") + setupTab();
        request->redirect(target);
    });
}

void AlpacaDevice::registerCallbacks()
{
    // Always available (also while disconnected)
    this->createCallBack(LHF(aGetConnected), HTTP_GET, "connected", false);
    this->createCallBack(LHF(aPutConnected), HTTP_PUT, "connected", false);
    this->createCallBack(LHF(aPutConnect), HTTP_PUT, "connect", false);
    this->createCallBack(LHF(aPutDisconnect), HTTP_PUT, "disconnect", false);
    this->createCallBack(LHF(aGetConnecting), HTTP_GET, "connecting", false);
    this->createCallBack(LHF(aGetDescription), HTTP_GET, "description", false);
    this->createCallBack(LHF(aGetDriverInfo), HTTP_GET, "driverinfo", false);
    this->createCallBack(LHF(aGetDriverVersion), HTTP_GET, "driverversion", false);
    this->createCallBack(LHF(aGetInterfaceVersion), HTTP_GET, "interfaceversion", false);
    this->createCallBack(LHF(aGetName), HTTP_GET, "name", false);
    this->createCallBack(LHF(aGetSupportedActions), HTTP_GET, "supportedactions", false);
    this->createCallBack(LHF(aPutCommandNotImplemented), HTTP_PUT, "commandblind", false);
    this->createCallBack(LHF(aPutCommandNotImplemented), HTTP_PUT, "commandbool", false);
    this->createCallBack(LHF(aPutCommandNotImplemented), HTTP_PUT, "commandstring", false);
    // Need a connection
    this->createCallBack(LHF(aPutAction), HTTP_PUT, "action");
    this->createCallBack(LHF(aGetDeviceState), HTTP_GET, "devicestate");
    _setSetupPage();
}

void AlpacaDevice::setDeviceNumber(int8_t device_number) {
    _device_number = device_number;
    snprintf(_device_url, sizeof(_device_url), ALPACA_SETUP_COMMAND, _device_type, _device_number);
    // Name and UID are only defaulted when the device did not set / restore them itself
    if (_device_name[0] == '\0')
        snprintf(_device_name, sizeof(_device_name), "AlpacaESP32 %s", deviceTypeName());
    if (_device_uid[0] == '\0') {
        // deterministic: stable across reboots and settings imports, unique per unit / type / number
        char seed[96];
        snprintf(seed, sizeof(seed), "%s#%s#%d", _device_type, _alpacaServer->getUID(), _device_number);
        strlcpy(_device_uid, makeUuid(seed).c_str(), sizeof(_device_uid));
    }
}

void AlpacaDevice::aPutAction(AsyncWebServerRequest *request) {
    std::string action, params;
    if (!_alpacaServer->requireString(request, "Action", action)) return;
    _alpacaServer->getString(request, "Parameters", params);     // optional
    std::vector<std::string> supported;
    supportedActions(supported);
    for (size_t i = 0; i < supported.size(); i++) {
        if (iequals(supported[i].c_str(), action.c_str())) {
            executeAction(request, supported[i].c_str(), params.c_str());
            return;
        }
    }
    _alpacaServer->respondError(request, ErrActionNotImplemented, "Action not implemented");
}

void AlpacaDevice::executeAction(AsyncWebServerRequest *request, const char*, const char*) {
    _alpacaServer->respondError(request, ErrActionNotImplemented, "Action not implemented");
}

void AlpacaDevice::aPutCommandNotImplemented(AsyncWebServerRequest *request) {
    _alpacaServer->respondError(request, ErrNotImplemented, "Command methods are not implemented");
}
void AlpacaDevice::aGetConnected(AsyncWebServerRequest *request) {
    _alpacaServer->respondBool(request, _connected);
}
void AlpacaDevice::aPutConnected(AsyncWebServerRequest *request) {
    bool v;
    if (!_alpacaServer->requireBool(request, "Connected", v)) return;
    _connected = v;
    _alpacaServer->respondOk(request);
}
void AlpacaDevice::aPutConnect(AsyncWebServerRequest *request) {
    _connected = true;                  // synchronous
    _alpacaServer->respondOk(request);
}
void AlpacaDevice::aPutDisconnect(AsyncWebServerRequest *request) {
    _connected = false;
    _alpacaServer->respondOk(request);
}
void AlpacaDevice::aGetConnecting(AsyncWebServerRequest *request) {
    _alpacaServer->respondBool(request, false);
}
void AlpacaDevice::aGetDeviceState(AsyncWebServerRequest *request) {
    StateList list;
    writeDeviceState(list);
    addTimeStamp(list);
    _alpacaServer->respondRaw(request, list.json());
}
void AlpacaDevice::aGetDescription(AsyncWebServerRequest *request) {
    _alpacaServer->respondString(request, _device_desc);
}
void AlpacaDevice::aGetDriverInfo(AsyncWebServerRequest *request) {
    _alpacaServer->respondString(request, ALPACA_DRIVER_INFO);
}
void AlpacaDevice::aGetDriverVersion(AsyncWebServerRequest *request) {
    _alpacaServer->respondString(request, FW_VERSION);
}
void AlpacaDevice::aGetInterfaceVersion(AsyncWebServerRequest *request) {
    _alpacaServer->respondInt(request, interfaceVersion());
}
void AlpacaDevice::aGetName(AsyncWebServerRequest *request) {
    _alpacaServer->respondString(request, getDeviceName());
}
void AlpacaDevice::aGetSupportedActions(AsyncWebServerRequest *request) {
    std::vector<std::string> actions;
    supportedActions(actions);
    _alpacaServer->respondStringArray(request, actions);
}

void AlpacaDevice::aReadJson(JsonObject &root)
{
    const char* name = root[F("General")][F("Name")];
    if(name && *name)
        strlcpy(_device_name, name, sizeof(_device_name));
    const char* desc = root[F("General")][F("Description")];
    if(desc)
        strlcpy(_device_desc, desc, sizeof(_device_desc));
    // UID is never read: the identity of the unit cannot be overwritten by an import
}

void AlpacaDevice::aWriteJson(JsonObject &root)
{
    JsonObject obj_general = root.createNestedObject(F("General"));
    obj_general[F("Name")] = getDeviceName();
    obj_general[F("Description")] = _device_desc;
    obj_general[F("#UID")] = _device_uid;
}

void AlpacaDevice::_getJsondata(AsyncWebServerRequest *request)
{
    DynamicJsonDocument doc(2048);
    JsonObject root = doc.to<JsonObject>();
    aWriteJson(root);
    String ser_json;
    serializeJson(root, ser_json);
    request->send(200, ALPACA_JSON_TYPE, ser_json);
}
