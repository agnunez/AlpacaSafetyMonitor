#pragma once

// All read functions return the already polarity-corrected state ("true" = active:
// endstop reached / button pressed / STOP asserted or wire broken).
class IRoofIO {
public:
    virtual ~IRoofIO() {}
    virtual bool readEndstopOpen() = 0;
    virtual bool readEndstopClosed() = 0;
    virtual bool readButtonOpen() = 0;
    virtual bool readButtonClose() = 0;
    virtual bool readButtonStop() = 0;
    virtual void setBeacon(bool on) = 0;
};
