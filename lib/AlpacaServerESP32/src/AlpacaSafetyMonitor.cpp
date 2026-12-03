#include "AlpacaSafetyMonitor.h"

void AlpacaSafetyMonitor::registerCallbacks()
{
    AlpacaDevice::registerCallbacks();
    // ASCOM: IsSafe must return False (not NotConnected) while the device is disconnected,
    // so this member is reachable without a connection and the device checks it itself.
    this->createCallBack(LHF(aGetIsSafe), HTTP_GET, "issafe", false);
}
