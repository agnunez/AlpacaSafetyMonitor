#pragma once
#include <Arduino.h>
#include "AlpacaObservingConditions.h"
#include "SensorManager.h"

// ASCOM ObservingConditions (interface v2). Values are read straight from the sensors:
// no cached copy. Anything the hardware does not measure answers NotImplemented; a sensor
// without a valid reading answers ValueNotSet.
class ObservingConditionsDevice : public AlpacaObservingConditions {
private:
    SensorManager& _sensors;

    enum Prop { P_Temperature, P_Humidity, P_Pressure, P_DewPoint, P_SkyTemperature, P_CloudCover, P_Unimplemented, P_Unknown };
    static Prop propFromName(const char* name);
    ISensor* sensorFor(Prop p) const;
    float rawValue(Prop p) const;     // NaN when the sensor has no valid reading
    // false -> a ValueNotSet response was sent
    bool value(AsyncWebServerRequest* r, Prop p, double& out);
    void getValue(AsyncWebServerRequest* r, Prop p);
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
