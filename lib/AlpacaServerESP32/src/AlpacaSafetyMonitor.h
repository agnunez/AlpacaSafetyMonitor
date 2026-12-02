#pragma once
#include "AlpacaDevice.h"

class AlpacaSafetyMonitor : public AlpacaDevice
{
    protected:
        int interfaceVersion() const override { return 3; }
        virtual void aGetIsSafe(AsyncWebServerRequest *request) = 0;
        const char* setupTab() const override { return "tab-safety"; }
        AlpacaSafetyMonitor() {strcpy(_device_type, "safetymonitor");}
    public:
        const char* deviceTypeName() const override { return "SafetyMonitor"; }
        void registerCallbacks() override;
};
