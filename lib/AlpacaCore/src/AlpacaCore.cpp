#include "AlpacaCore.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>

namespace alpaca {

bool isFinite(double v) { return !(v != v) && v <= 1.7976931348623157e308 && v >= -1.7976931348623157e308; }

void appendEscaped(std::string& out, const char* s)
{
    if (!s) return;
    for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
        switch (*p) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (*p < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", (unsigned)*p);
                    out += buf;
                } else {
                    out += (char)*p;
                }
        }
    }
}

std::string escape(const char* s) { std::string o; appendEscaped(o, s); return o; }

std::string formatDouble(double v)
{
    char buf[40];
    snprintf(buf, sizeof(buf), "%.8g", v);
    std::string s(buf);
    if (s.find_first_of(".eE") == std::string::npos) s += ".0";
    return s;
}

static void appendQuoted(std::string& out, const std::string& s)
{
    out += '"';
    appendEscaped(out, s.c_str());
    out += '"';
}

std::string buildResponse(const Value& value, uint32_t clientTransactionId, uint32_t serverTransactionId,
                          int errorNumber, const char* errorMessage)
{
    Value v = value;
    const char* msg = errorMessage ? errorMessage : "";
    if (errorNumber == 0 && v.kind == Value::Double && !isFinite(v.d)) {
        errorNumber = ErrValueNotSet;
        msg = "Value not set";
    }
    if (errorNumber != 0) v = Value::none();

    std::string out;
    out.reserve(160 + v.s.size());
    out += '{';
    char buf[48];
    switch (v.kind) {
        case Value::None: break;
        case Value::Bool:   out += "\"Value\":"; out += v.b ? "true" : "false"; out += ','; break;
        case Value::Int32:  snprintf(buf, sizeof(buf), "\"Value\":%ld,", (long)v.i); out += buf; break;
        case Value::UInt32: snprintf(buf, sizeof(buf), "\"Value\":%lu,", (unsigned long)v.u); out += buf; break;
        case Value::Double: out += "\"Value\":"; out += formatDouble(v.d); out += ','; break;
        case Value::String: out += "\"Value\":"; appendQuoted(out, v.s); out += ','; break;
        case Value::StringArray: {
            out += "\"Value\":[";
            for (size_t k = 0; k < v.arr.size(); k++) {
                if (k) out += ',';
                appendQuoted(out, v.arr[k]);
            }
            out += "],";
            break;
        }
        case Value::Raw: out += "\"Value\":"; out += v.s; out += ','; break;
    }
    snprintf(buf, sizeof(buf), "\"ClientTransactionID\":%lu,", (unsigned long)clientTransactionId);
    out += buf;
    snprintf(buf, sizeof(buf), "\"ServerTransactionID\":%lu,", (unsigned long)serverTransactionId);
    out += buf;
    snprintf(buf, sizeof(buf), "\"ErrorNumber\":%d,", errorNumber);
    out += buf;
    out += "\"ErrorMessage\":";
    appendQuoted(out, msg);
    out += '}';
    return out;
}

bool iequals(const char* a, const char* b)
{
    if (!a || !b) return false;
    for (; *a && *b; ++a, ++b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return *a == *b;
}

ParseStatus parseBool(const char* s, bool& out)
{
    if (!s) return ParseStatus::Missing;
    if (iequals(s, "true"))  { out = true;  return ParseStatus::Ok; }
    if (iequals(s, "false")) { out = false; return ParseStatus::Ok; }
    return ParseStatus::Invalid;
}

ParseStatus parseInt32(const char* s, int32_t& out)
{
    if (!s) return ParseStatus::Missing;
    const char* p = s;
    bool neg = false;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); ++p; }
    if (!*p) return ParseStatus::Invalid;
    int64_t acc = 0;
    for (; *p; ++p) {
        if (*p < '0' || *p > '9') return ParseStatus::Invalid;
        acc = acc * 10 + (*p - '0');
        if (acc > 2147483648LL) return ParseStatus::Invalid;
    }
    if (neg) acc = -acc;
    if (acc > 2147483647LL || acc < -2147483648LL) return ParseStatus::Invalid;
    out = (int32_t)acc;
    return ParseStatus::Ok;
}

ParseStatus parseUInt32(const char* s, uint32_t& out)
{
    if (!s) return ParseStatus::Missing;
    const char* p = s;
    if (!*p) return ParseStatus::Invalid;
    uint64_t acc = 0;
    for (; *p; ++p) {
        if (*p < '0' || *p > '9') return ParseStatus::Invalid;
        acc = acc * 10 + (uint64_t)(*p - '0');
        if (acc > 4294967295ULL) return ParseStatus::Invalid;
    }
    out = (uint32_t)acc;
    return ParseStatus::Ok;
}

ParseStatus parseDouble(const char* s, double& out)
{
    if (!s) return ParseStatus::Missing;
    if (!*s) return ParseStatus::Invalid;
    bool digit = false;
    for (const char* p = s; *p; ++p) {              // whitelist: rejects nan/inf/hex/whitespace
        char c = *p;
        if (c >= '0' && c <= '9') digit = true;
        else if (c != '+' && c != '-' && c != '.' && c != 'e' && c != 'E') return ParseStatus::Invalid;
    }
    if (!digit) return ParseStatus::Invalid;
    char* end = nullptr;
    errno = 0;
    double v = strtod(s, &end);
    if (end == s || *end != '\0' || !isFinite(v)) return ParseStatus::Invalid;
    out = v;
    return ParseStatus::Ok;
}

uint32_t parseClientTransactionId(const char* s)
{
    uint32_t v = 0;
    return parseUInt32(s, v) == ParseStatus::Ok ? v : 0;
}

bool paramNameMatches(const char* actual, const char* wanted, bool isPut)
{
    if (!actual || !wanted) return false;
    if (isPut) return strcmp(actual, wanted) == 0;
    for (; *actual && *wanted; ++actual, ++wanted) {
        if (tolower((unsigned char)*actual) != tolower((unsigned char)*wanted)) return false;
    }
    return *actual == *wanted;
}

std::string formatIsoUtc(int64_t t, int millis)
{
    int64_t days = t / 86400;
    int64_t rem = t % 86400;
    if (rem < 0) { rem += 86400; days -= 1; }
    // civil-from-days (Howard Hinnant)
    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t d = doy - (153 * mp + 2) / 5 + 1;
    int64_t m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y += 1;
    if (millis < 0) millis = 0;
    if (millis > 999) millis = 999;
    char buf[40];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", (int)y, (int)m, (int)d,
             (int)(rem / 3600), (int)((rem % 3600) / 60), (int)(rem % 60), millis);
    return buf;
}

void StateList::addRaw(const char* name, const std::string& rawValue)
{
    if (_n++) _body += ',';
    _body += "{\"Name\":\"";
    appendEscaped(_body, name);
    _body += "\",\"Value\":";
    _body += rawValue;
    _body += '}';
}
void StateList::addBool(const char* name, bool v) { addRaw(name, v ? "true" : "false"); }
void StateList::addInt(const char* name, int32_t v)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%ld", (long)v);
    addRaw(name, buf);
}
void StateList::addDouble(const char* name, double v) { if (isFinite(v)) addRaw(name, formatDouble(v)); }
void StateList::addString(const char* name, const char* v) { addRaw(name, "\"" + escape(v) + "\""); }
void StateList::addTimeStamp(int64_t epochSeconds, int millis)
{
    addString("TimeStamp", formatIsoUtc(epochSeconds, millis).c_str());
}

std::string makeUuid(const char* seed)
{
    uint64_t h[2] = { 0xcbf29ce484222325ULL, 0x84222325cbf29ce4ULL };
    for (int k = 0; k < 2; k++) {
        for (const unsigned char* p = (const unsigned char*)(seed ? seed : ""); *p; ++p) {
            h[k] ^= *p;
            h[k] *= 0x100000001b3ULL;
        }
        h[k] ^= (uint64_t)(k + 1);
        h[k] *= 0x100000001b3ULL;
    }
    char hex[33];
    snprintf(hex, sizeof(hex), "%08x%08x%08x%08x",
             (unsigned)(h[0] >> 32), (unsigned)(h[0] & 0xffffffffu),
             (unsigned)(h[1] >> 32), (unsigned)(h[1] & 0xffffffffu));
    hex[12] = '4';                       // version nibble (UUID-like)
    std::string s(hex, 8);
    s += '-'; s.append(hex + 8, 4);
    s += '-'; s.append(hex + 12, 4);
    s += '-'; s.append(hex + 16, 4);
    s += '-'; s.append(hex + 20, 12);
    return s;
}

} // namespace alpaca
