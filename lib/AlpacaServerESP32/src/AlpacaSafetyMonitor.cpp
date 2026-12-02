#include "AlpacaSafetyMonitor.h"

void AlpacaSafetyMonitor::registerCallbacks()
{
    AlpacaDevice::registerCallbacks();
    this->createCallBack(LHF(aGetIsSafe), HTTP_GET, "issafe");
}
