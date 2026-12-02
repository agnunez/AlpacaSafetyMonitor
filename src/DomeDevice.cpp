#include "DomeDevice.h"
#include "ApiAuth.h"

using namespace alpaca;

DomeDevice::DomeDevice(DomeController& ctrl)
    : AlpacaDome()
    , _ctrl(ctrl)
{
    strlcpy(_device_desc, "ASCOM Alpaca Dome (roll-off roof, shutter only)", sizeof(_device_desc));
}

bool DomeDevice::begin()
{
    // Persistent identity (generated once, stored in NVS, never imported)
    strlcpy(_device_uid, _ctrl.uniqueId(), sizeof(_device_uid));
    return true;
}

// ----- Capabilities -----
void DomeDevice::aGetCanSetShutter (AsyncWebServerRequest *r) { _alpacaServer->respondBool(r, true); }
void DomeDevice::aGetCanSetAzimuth (AsyncWebServerRequest *r) { _alpacaServer->respondBool(r, false); }
void DomeDevice::aGetCanSetAltitude(AsyncWebServerRequest *r) { _alpacaServer->respondBool(r, false); }
void DomeDevice::aGetCanSetPark    (AsyncWebServerRequest *r) { _alpacaServer->respondBool(r, false); }
void DomeDevice::aGetCanPark       (AsyncWebServerRequest *r) { _alpacaServer->respondBool(r, false); }
void DomeDevice::aGetCanFindHome   (AsyncWebServerRequest *r) { _alpacaServer->respondBool(r, false); }
void DomeDevice::aGetCanSlave      (AsyncWebServerRequest *r) { _alpacaServer->respondBool(r, false); }
void DomeDevice::aGetCanSyncAzimuth(AsyncWebServerRequest *r) { _alpacaServer->respondBool(r, false); }

// ----- State -----
void DomeDevice::aGetSlewing(AsyncWebServerRequest *r) {
    ShutterStatus st = _ctrl.shutterStatus();
    _alpacaServer->respondBool(r, st == ShutterStatus::Opening || st == ShutterStatus::Closing);
}

void DomeDevice::aGetSlaved(AsyncWebServerRequest *r) {
    _alpacaServer->respondBool(r, false);
}

void DomeDevice::aPutSlaved(AsyncWebServerRequest *r) {
    bool v;
    if (!_alpacaServer->requireBool(r, "Slaved", v)) return;
    if (v) _alpacaServer->respondError(r, ErrNotImplemented, "Slaving not supported");
    else   _alpacaServer->respondOk(r);
}

void DomeDevice::aGetShutterStatus(AsyncWebServerRequest *r) {
    _alpacaServer->respondInt(r, (int)_ctrl.shutterStatus());
}

void DomeDevice::aGetAzimuth(AsyncWebServerRequest *r) {
    _alpacaServer->respondError(r, ErrNotImplemented, "Azimuth not implemented");
}

void DomeDevice::aGetAltitude(AsyncWebServerRequest *r) {
    _alpacaServer->respondError(r, ErrNotImplemented, "Altitude not implemented");
}

void DomeDevice::aGetAtHome(AsyncWebServerRequest *r) {
    _alpacaServer->respondBool(r, false);
}

void DomeDevice::aGetAtPark(AsyncWebServerRequest *r) {
    _alpacaServer->respondBool(r, false);
}

void DomeDevice::writeDeviceState(StateList& list) {
    ShutterStatus st = _ctrl.shutterStatus();
    list.addInt("ShutterStatus", (int)st);
    list.addBool("Slewing", st == ShutterStatus::Opening || st == ShutterStatus::Closing);
    list.addBool("AtHome", false);
    list.addBool("AtPark", false);
    // Azimuth / Altitude are not implemented -> omitted
}

// ----- Commands -----
static const char* commandErrorText(DomeCommandResult res)
{
    switch (res) {
        case DomeCommandResult::BlockedBySafety:       return "Unsafe conditions; opening blocked";
        case DomeCommandResult::HardwareNotConfigured: return "Dome hardware not configured";
        case DomeCommandResult::Faulted:               return "Roof fault, both endstops active or STOP pressed";
        case DomeCommandResult::Busy:                  return "Roof busy";
        case DomeCommandResult::NotSupported:          return "gate driver cannot stop mid-travel";
        default:                                       return nullptr;
    }
}

static void respondCommand(AlpacaServer* srv, AsyncWebServerRequest* r, DomeCommandResult res)
{
    const char* msg = commandErrorText(res);
    if (msg) srv->respondError(r, ErrInvalidOperation, msg);
    else     srv->respondOk(r);
}

void DomeDevice::aPutOpenShutter(AsyncWebServerRequest *r) {
    respondCommand(_alpacaServer, r, _ctrl.openShutter());
}

void DomeDevice::aPutCloseShutter(AsyncWebServerRequest *r) {
    respondCommand(_alpacaServer, r, _ctrl.closeShutter());
}

void DomeDevice::aPutAbortSlew(AsyncWebServerRequest *r) {
    respondCommand(_alpacaServer, r, _ctrl.abortSlew());
}

void DomeDevice::aPutSlewToAzimuth(AsyncWebServerRequest *r) {
    _alpacaServer->respondError(r, ErrNotImplemented, "SlewToAzimuth not implemented");
}

void DomeDevice::aPutSlewToAltitude(AsyncWebServerRequest *r) {
    _alpacaServer->respondError(r, ErrNotImplemented, "SlewToAltitude not implemented");
}

void DomeDevice::aPutPark(AsyncWebServerRequest *r) {
    _alpacaServer->respondError(r, ErrNotImplemented, "Park not implemented");
}

void DomeDevice::aPutSetPark(AsyncWebServerRequest *r) {
    _alpacaServer->respondError(r, ErrNotImplemented, "SetPark not implemented");
}

void DomeDevice::aPutFindHome(AsyncWebServerRequest *r) {
    _alpacaServer->respondError(r, ErrNotImplemented, "FindHome not implemented");
}

void DomeDevice::aPutSyncToAzimuth(AsyncWebServerRequest *r) {
    _alpacaServer->respondError(r, ErrNotImplemented, "SyncToAzimuth not implemented");
}

// ----- Custom Actions (results are strings) -----
void DomeDevice::supportedActions(std::vector<std::string>& out) const {
    out.push_back("SetSafetyOverride");
    out.push_back("GetSafetyOverride");
}

void DomeDevice::executeAction(AsyncWebServerRequest *r, const char* action, const char* params) {
    if (iequals(action, "SetSafetyOverride")) {
        if (!apiAuthorized(r)) {
            _alpacaServer->respondError(r, ErrInvalidOperation, "not authorized (API key required)");
            return;
        }
        bool v;
        if (parseBool(params, v) != ParseStatus::Ok) {
            _alpacaServer->respondError(r, ErrInvalidValue, "Parameters must be True or False");
            return;
        }
        if (!_ctrl.setSafetyOverride(v)) {
            _alpacaServer->respondError(r, ErrInvalidOperation, "Roof busy");
            return;
        }
        _alpacaServer->respondString(r, v ? "true" : "false");
    } else if (iequals(action, "GetSafetyOverride")) {
        _alpacaServer->respondString(r, _ctrl.safetyOverride() ? "true" : "false");
    } else {
        _alpacaServer->respondError(r, ErrActionNotImplemented, "Action not implemented");
    }
}

// ----- jsonFormer integration -----
void DomeDevice::aReadJson(JsonObject& root) {
    AlpacaDome::aReadJson(root);

    // Allow the jsonFormer Configuration block to toggle the safety override.
    // Pin/timeout changes are managed via the /api/dome REST endpoint (require reboot).
    if (JsonObject obj_config = root[F("Configuration")]) {
        if (obj_config.containsKey(F("Safety_Override"))) {
            bool v = obj_config[F("Safety_Override")] | _ctrl.safetyOverride();
            if (v != _ctrl.safetyOverride()) _ctrl.setSafetyOverride(v);
        }
    }
}

void DomeDevice::aWriteJson(JsonObject& root) {
    AlpacaDome::aWriteJson(root);

    JsonObject obj_config = root.createNestedObject(F("Configuration"));
    obj_config[F("Safety_Override")] = _ctrl.safetyOverride();

    JsonObject obj_state = root.createNestedObject(F("State"));
    RoofSnapshot snap = _ctrl.snapshot();
    int s = (int)snap.status;
    const char* names[] = {"Open","Closed","Opening","Closing","Error"};
    obj_state[F("#Shutter_Status")]   = (s >= 0 && s <= 4) ? names[s] : "Unknown";
    obj_state[F("#Endstop_Open")]     = snap.endstopOpen;
    obj_state[F("#Endstop_Closed")]   = snap.endstopClosed;
    obj_state[F("#Alarm")]            = snap.alarm;
}
