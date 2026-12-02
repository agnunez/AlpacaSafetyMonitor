#pragma once
#include <Arduino.h>
#include "AlpacaObservingConditions.h"
#include "SensorManager.h"

// ASCOM ObservingConditions (interface v2), table-driven over sensorcore::Measurement.
// Values come from the sensor registry cache. Anything no registered sensor provides answers
// NotImplemented; a provided property without a valid reading answers ValueNotSet.
class ObservingConditionsDevice : public AlpacaObservingConditions {
private:
    SensorManager& _sensors;

    // A property is implemented iff a registered sensor provides it (decided at boot).
    // Registered but no fresh/healthy value -> ValueNotSet; not provided -> NotImplemented.
    void getValue(AsyncWebServerRequest* r, sensorcore::Measurement m);
    void notImplemented(AsyncWebServerRequest* r, const char* what);

public:
    ObservingConditionsDevice(SensorManager& sensors);

    bool begin();

    void aGetAveragePeriod(AsyncWebServerRequest* request) override;
    void aGetDewPoint(AsyncWebServerRequest* request) override;
    void aGetHumidity(AsyncWebServerRequest* request) override;
    void aGetPressure(AsyncWebServerRequest* request) override;
    void aGetRainRate(AsyncWebServerRequest* request) override;
    void aGetSkyBrightness(AsyncWebServerRequest* request) override;
    void aGetSkyTemperature(AsyncWebServerRequest* request) override;
    void aGetSkyQuality(AsyncWebServerRequest* request) override;
    void aGetStarFwhm(AsyncWebServerRequest* request) override;
    void aGetTemperature(AsyncWebServerRequest* request) override;
    void aGetWindDirection(AsyncWebServerRequest* request) override;
    void aGetWindGust(AsyncWebServerRequest* request) override;
    void aGetWindSpeed(AsyncWebServerRequest* request) override;
    void aGetSensorDescription(AsyncWebServerRequest* request) override;
    void aGetTimeSinceLastUpdate(AsyncWebServerRequest* request) override;
    void aGetCloudCover(AsyncWebServerRequest* request) override;
    void aPutAveragePeriod(AsyncWebServerRequest* request) override;
    void aPutRefresh(AsyncWebServerRequest* request) override;
    void writeDeviceState(alpaca::StateList& list) override;

    // JSON serialization for /setup web page (compatible with jsonFormer)
    void aReadJson(JsonObject& root) override;
    void aWriteJson(JsonObject& root) override;
};
