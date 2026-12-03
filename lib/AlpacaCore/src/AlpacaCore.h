#pragma once
// AlpacaCore: pure C++14 helpers for the ASCOM Alpaca JSON protocol (no Arduino / no Async).
//  - error numbers (plain ints, as sent on the wire)
//  - response builder with correct typed JSON and full string escaping
//  - strict parameter parsing
//  - a few small helpers (ISO-8601 UTC time, DeviceState list, deterministic UUID)
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace alpaca {

// ---- ASCOM error numbers (wire values; NOT COM HRESULTs) ---------------------------------
enum ErrorNumber : int {
    ErrNone                 = 0,
    ErrNotImplemented       = 0x400,   // 1024
    ErrInvalidValue         = 0x401,   // 1025
    ErrValueNotSet          = 0x402,   // 1026
    ErrNotConnected         = 0x407,   // 1031
    ErrInvalidWhileParked   = 0x408,   // 1032
    ErrInvalidWhileSlaved   = 0x409,   // 1033
    ErrInvalidOperation     = 0x40B,   // 1035
    ErrActionNotImplemented = 0x40C,   // 1036
    ErrUnspecified          = 0x4FF,   // 1279
    ErrDriverBase           = 0x500,   // driver specific range 0x500..0xFFF
    ErrDriverMax            = 0xFFF
};

// ---- typed value --------------------------------------------------------------------------
struct Value {
    enum Kind { None, Bool, Int32, UInt32, Double, String, StringArray, Raw };
    Kind        kind = None;
    bool        b = false;
    int32_t     i = 0;
    uint32_t    u = 0;
    double      d = 0.0;
    std::string s;                       // String / Raw JSON
    std::vector<std::string> arr;        // StringArray

    static Value none()                      { return Value(); }
    static Value fromBool(bool v)            { Value x; x.kind = Bool;   x.b = v; return x; }
    static Value fromInt(int32_t v)          { Value x; x.kind = Int32;  x.i = v; return x; }
    static Value fromUInt(uint32_t v)        { Value x; x.kind = UInt32; x.u = v; return x; }
    static Value fromDouble(double v)        { Value x; x.kind = Double; x.d = v; return x; }
    static Value fromString(const std::string& v) { Value x; x.kind = String; x.s = v; return x; }
    static Value fromStringArray(const std::vector<std::string>& v) { Value x; x.kind = StringArray; x.arr = v; return x; }
    static Value raw(const std::string& json)     { Value x; x.kind = Raw; x.s = json; return x; }
};

bool isFinite(double v);

// JSON string escaping (returns the escaped content WITHOUT surrounding quotes).
// Handles " \ and control characters (as \b \f \n \r \t or \u00xx); bytes >= 0x80 are passed through.
void appendEscaped(std::string& out, const char* s);
std::string escape(const char* s);

// Valid JSON number for a finite double (always contains '.' or an exponent).
std::string formatDouble(double v);

// Builds the complete Alpaca response body:
//   {"Value":..,"ClientTransactionID":n,"ServerTransactionID":n,"ErrorNumber":n,"ErrorMessage":".."}
// "Value" is omitted for Kind::None or when errorNumber != 0.
// A non-finite Double is never emitted: it is turned into a ValueNotSet error response.
std::string buildResponse(const Value& value, uint32_t clientTransactionId, uint32_t serverTransactionId,
                          int errorNumber = 0, const char* errorMessage = "");

// ---- strict parameter parsing -------------------------------------------------------------
enum class ParseStatus { Ok, Missing, Invalid };

// All helpers: s == nullptr -> Missing. Output only written on Ok.
ParseStatus parseBool  (const char* s, bool& out);       // "true"/"false", case-insensitive only
ParseStatus parseInt32 (const char* s, int32_t& out);    // [+-]digits, whole string, range checked
ParseStatus parseUInt32(const char* s, uint32_t& out);   // digits only, whole string, 0..4294967295
ParseStatus parseDouble(const char* s, double& out);     // finite decimal number, whole string
// Missing/invalid ClientTransactionID -> 0
uint32_t parseClientTransactionId(const char* s);

// Alpaca parameter-name matching: names in a PUT body (form data) are case-sensitive and
// must match exactly; names in a GET query string are case-insensitive.
bool paramNameMatches(const char* actual, const char* wanted, bool isPut);

// ---- helpers ------------------------------------------------------------------------------
// ISO-8601 UTC "YYYY-MM-DDTHH:MM:SS.sssZ" from unix epoch seconds
std::string formatIsoUtc(int64_t epochSeconds, int millis = 0);

// Builds the DeviceState value: [{"Name":"..","Value":..},...]
class StateList {
public:
    void addBool(const char* name, bool v);
    void addInt(const char* name, int32_t v);
    void addDouble(const char* name, double v);   // non-finite -> entry omitted
    void addString(const char* name, const char* v);
    void addTimeStamp(int64_t epochSeconds, int millis = 0);
    bool empty() const { return _n == 0; }
    std::string json() const { return "[" + _body + "]"; }
private:
    std::string _body;
    int _n = 0;
    void addRaw(const char* name, const std::string& rawValue);
};

// Deterministic UUID-like id ("xxxxxxxx-xxxx-4xxx-xxxx-xxxxxxxxxxxx", lowercase hex) from a seed string.
std::string makeUuid(const char* seed);

// Case-insensitive ASCII equality
bool iequals(const char* a, const char* b);

} // namespace alpaca
