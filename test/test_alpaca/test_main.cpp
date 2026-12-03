// Native tests for AlpacaCore (pure C++14, no Arduino).
#include <unity.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "AlpacaCore.h"

using namespace alpaca;

void setUp(void) {}
void tearDown(void) {}

static void show(const char* what, const std::string& s) { printf("EXAMPLE %-34s %s\n", what, s.c_str()); }

void test_error_numbers_positive()
{
    TEST_ASSERT_EQUAL_INT(1024, ErrNotImplemented);
    TEST_ASSERT_EQUAL_INT(1025, ErrInvalidValue);
    TEST_ASSERT_EQUAL_INT(1026, ErrValueNotSet);
    TEST_ASSERT_EQUAL_INT(1031, ErrNotConnected);
    TEST_ASSERT_EQUAL_INT(1032, ErrInvalidWhileParked);
    TEST_ASSERT_EQUAL_INT(1033, ErrInvalidWhileSlaved);
    TEST_ASSERT_EQUAL_INT(1035, ErrInvalidOperation);
    TEST_ASSERT_EQUAL_INT(1036, ErrActionNotImplemented);
    TEST_ASSERT_EQUAL_INT(1279, ErrUnspecified);
    TEST_ASSERT_EQUAL_INT(0x500, ErrDriverBase);
    TEST_ASSERT_EQUAL_INT(0xFFF, ErrDriverMax);
}

void test_escape()
{
    TEST_ASSERT_EQUAL_STRING("a\\\"b\\\\c", escape("a\"b\\c").c_str());
    TEST_ASSERT_EQUAL_STRING("l1\\nl2\\r\\t", escape("l1\nl2\r\t").c_str());
    TEST_ASSERT_EQUAL_STRING("\\u0001\\u001f", escape("\x01\x1f").c_str());
    TEST_ASSERT_EQUAL_STRING("plain", escape("plain").c_str());
    TEST_ASSERT_EQUAL_STRING("", escape(nullptr).c_str());
}

void test_response_string_is_always_quoted_and_escaped()
{
    // a string that looks like a number / bool / array must stay a string
    std::string r = buildResponse(Value::fromString("123"), 1, 2);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"Value\":\"123\""));
    r = buildResponse(Value::fromString("true"), 1, 2);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"Value\":\"true\""));
    r = buildResponse(Value::fromString("say \"hi\"\n"), 1, 2);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"Value\":\"say \\\"hi\\\"\\n\""));
}

void test_response_no_truncation()
{
    std::string big(5000, 'x');
    std::string r = buildResponse(Value::fromString(big), 1, 2);
    TEST_ASSERT_TRUE(r.size() > 5000);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ErrorNumber\":0"));
    TEST_ASSERT_EQUAL_CHAR('}', r[r.size() - 1]);
}

void test_response_types()
{
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::fromBool(true), 0, 1).find("\"Value\":true,"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::fromBool(false), 0, 1).find("\"Value\":false,"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::fromInt(-5), 0, 1).find("\"Value\":-5,"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::fromUInt(4000000000u), 0, 1).find("\"Value\":4000000000,"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::fromDouble(21.5), 0, 1).find("\"Value\":21.5,"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::fromDouble(0.0), 0, 1).find("\"Value\":0.0,"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::fromDouble(1013.25), 0, 1).find("\"Value\":1013.25,"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::raw("{\"a\":1}"), 0, 1).find("\"Value\":{\"a\":1},"));
    std::vector<std::string> arr; arr.push_back("A\"x"); arr.push_back("B");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, buildResponse(Value::fromStringArray(arr), 0, 1).find("\"Value\":[\"A\\\"x\",\"B\"],"));
    std::string empty = buildResponse(Value::fromStringArray(std::vector<std::string>()), 0, 1);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, empty.find("\"Value\":[],"));
    // no Value for None
    TEST_ASSERT_EQUAL(std::string::npos, buildResponse(Value::none(), 0, 1).find("Value\":"));
}

void test_nan_inf_become_value_not_set()
{
    std::string r = buildResponse(Value::fromDouble(NAN), 7, 8);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ErrorNumber\":1026"));
    TEST_ASSERT_EQUAL(std::string::npos, r.find("\"Value\""));
    TEST_ASSERT_EQUAL(std::string::npos, r.find("nan"));
    r = buildResponse(Value::fromDouble(INFINITY), 7, 8);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ErrorNumber\":1026"));
    r = buildResponse(Value::fromDouble(-INFINITY), 7, 8);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ErrorNumber\":1026"));
    TEST_ASSERT_FALSE(isFinite(NAN));
    TEST_ASSERT_TRUE(isFinite(-3.5));
    show("GET temperature (NaN)", buildResponse(Value::fromDouble(NAN), 1, 5));
}

void test_error_responses()
{
    std::string r = buildResponse(Value::fromBool(true), 3, 4, ErrNotImplemented, "nope");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ErrorNumber\":1024"));
    TEST_ASSERT_EQUAL(std::string::npos, r.find("-"));         // no negative / HRESULT numbers
    TEST_ASSERT_EQUAL(std::string::npos, r.find("\"Value\""));  // value dropped on error
    r = buildResponse(Value::none(), 3, 4, ErrInvalidOperation, "bad \"quote\" \\ and\nnewline");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ErrorNumber\":1035"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ErrorMessage\":\"bad \\\"quote\\\" \\\\ and\\nnewline\""));
    show("GET skyquality", buildResponse(Value::none(), 1, 6, ErrNotImplemented, "SkyQuality is not implemented"));
    show("PUT openshutter (unsafe)", buildResponse(Value::none(), 1, 7, ErrInvalidOperation, "Unsafe conditions; opening blocked"));
}

void test_transaction_ids()
{
    std::string r = buildResponse(Value::fromBool(true), 4294967295u, 4294967294u);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ClientTransactionID\":4294967295"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("\"ServerTransactionID\":4294967294"));
    TEST_ASSERT_EQUAL(std::string::npos, r.find("-"));
    TEST_ASSERT_EQUAL_UINT32(4294967295u, parseClientTransactionId("4294967295"));
    TEST_ASSERT_EQUAL_UINT32(0, parseClientTransactionId("4294967296"));
    TEST_ASSERT_EQUAL_UINT32(0, parseClientTransactionId("-1"));
    TEST_ASSERT_EQUAL_UINT32(0, parseClientTransactionId("abc"));
    TEST_ASSERT_EQUAL_UINT32(0, parseClientTransactionId(nullptr));
    TEST_ASSERT_EQUAL_UINT32(42, parseClientTransactionId("42"));
}

void test_param_name_casing()
{
    // GET: case-insensitive
    TEST_ASSERT_TRUE(paramNameMatches("clienttransactionid", "ClientTransactionID", false));
    TEST_ASSERT_TRUE(paramNameMatches("ClientTransactionID", "ClientTransactionID", false));
    // PUT: exact
    TEST_ASSERT_TRUE(paramNameMatches("AveragePeriod", "AveragePeriod", true));
    TEST_ASSERT_FALSE(paramNameMatches("averageperiod", "AveragePeriod", true));
    TEST_ASSERT_FALSE(paramNameMatches("clienttransactionid", "ClientTransactionID", true));
    // prefixes and nulls never match
    TEST_ASSERT_FALSE(paramNameMatches("Slave", "Slaved", false));
    TEST_ASSERT_FALSE(paramNameMatches("Slaved2", "Slaved", false));
    TEST_ASSERT_FALSE(paramNameMatches(nullptr, "Slaved", false));
}

void test_parse_bool()
{
    bool b = false;
    TEST_ASSERT_TRUE(parseBool("true", b) == ParseStatus::Ok && b);
    TEST_ASSERT_TRUE(parseBool("True", b) == ParseStatus::Ok && b);
    TEST_ASSERT_TRUE(parseBool("FALSE", b) == ParseStatus::Ok && !b);
    TEST_ASSERT_TRUE(parseBool("false", b) == ParseStatus::Ok && !b);
    b = true;
    TEST_ASSERT_TRUE(parseBool("1", b) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseBool("yes", b) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseBool("", b) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseBool("true ", b) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseBool(nullptr, b) == ParseStatus::Missing);
    TEST_ASSERT_TRUE(b);   // untouched on failure
    show("PUT connected (no param)", std::string("HTTP 400 text/plain: Missing parameter 'Connected'"));
}

void test_parse_int32()
{
    int32_t v = 0;
    TEST_ASSERT_TRUE(parseInt32("42", v) == ParseStatus::Ok && v == 42);
    TEST_ASSERT_TRUE(parseInt32("-2147483648", v) == ParseStatus::Ok && v == INT32_MIN);
    TEST_ASSERT_TRUE(parseInt32("2147483647", v) == ParseStatus::Ok && v == INT32_MAX);
    TEST_ASSERT_TRUE(parseInt32("+7", v) == ParseStatus::Ok && v == 7);
    TEST_ASSERT_TRUE(parseInt32("2147483648", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseInt32("-2147483649", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseInt32("12abc", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseInt32("1.5", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseInt32("", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseInt32("-", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseInt32(" 1", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseInt32(nullptr, v) == ParseStatus::Missing);
}

void test_parse_uint32()
{
    uint32_t v = 0;
    TEST_ASSERT_TRUE(parseUInt32("0", v) == ParseStatus::Ok && v == 0);
    TEST_ASSERT_TRUE(parseUInt32("4294967295", v) == ParseStatus::Ok && v == 4294967295u);
    TEST_ASSERT_TRUE(parseUInt32("4294967296", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseUInt32("99999999999999999999999", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseUInt32("-1", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseUInt32("+1", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseUInt32("1x", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseUInt32("", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseUInt32(nullptr, v) == ParseStatus::Missing);
}

void test_parse_double()
{
    double v = 0;
    TEST_ASSERT_TRUE(parseDouble("0", v) == ParseStatus::Ok && v == 0.0);
    TEST_ASSERT_TRUE(parseDouble("-12.5", v) == ParseStatus::Ok && v == -12.5);
    TEST_ASSERT_TRUE(parseDouble("1e3", v) == ParseStatus::Ok && v == 1000.0);
    TEST_ASSERT_TRUE(parseDouble(".5", v) == ParseStatus::Ok && v == 0.5);
    TEST_ASSERT_TRUE(parseDouble("nan", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseDouble("inf", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseDouble("0x10", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseDouble("1e999", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseDouble("1.2.3", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseDouble("5 ", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseDouble("e", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseDouble("", v) == ParseStatus::Invalid);
    TEST_ASSERT_TRUE(parseDouble(nullptr, v) == ParseStatus::Missing);
}

void test_state_list()
{
    StateList l;
    l.addBool("IsSafe", true);
    l.addDouble("Temperature", NAN);      // omitted
    l.addDouble("Humidity", 55.5);
    l.addInt("ShutterStatus", 1);
    l.addTimeStamp(0);
    TEST_ASSERT_EQUAL_STRING(
        "[{\"Name\":\"IsSafe\",\"Value\":true},{\"Name\":\"Humidity\",\"Value\":55.5},"
        "{\"Name\":\"ShutterStatus\",\"Value\":1},{\"Name\":\"TimeStamp\",\"Value\":\"1970-01-01T00:00:00.000Z\"}]",
        l.json().c_str());
    StateList e;
    TEST_ASSERT_TRUE(e.empty());
    TEST_ASSERT_EQUAL_STRING("[]", e.json().c_str());
}

void test_iso_time()
{
    TEST_ASSERT_EQUAL_STRING("2024-02-29T12:34:56.000Z", formatIsoUtc(1709210096).c_str());
    TEST_ASSERT_EQUAL_STRING("2000-01-01T00:00:00.250Z", formatIsoUtc(946684800, 250).c_str());
}

void test_uuid_stable()
{
    std::string a = makeUuid("safetymonitor#AABBCCDDEEFF#0");
    std::string b = makeUuid("safetymonitor#AABBCCDDEEFF#0");
    std::string c = makeUuid("observingconditions#AABBCCDDEEFF#0");
    TEST_ASSERT_EQUAL_STRING(a.c_str(), b.c_str());
    TEST_ASSERT_TRUE(a != c);
    TEST_ASSERT_EQUAL(36, (int)a.size());
    TEST_ASSERT_EQUAL_CHAR('-', a[8]);
    TEST_ASSERT_EQUAL_CHAR('4', a[14]);
}

void test_examples()
{
    show("GET interfaceversion (SM)", buildResponse(Value::fromInt(3), 1, 1));
    std::vector<std::string> acts; acts.push_back("SetSafetyOverride"); acts.push_back("GetSafetyOverride");
    std::string r = buildResponse(Value::fromStringArray(acts), 1, 2);
    show("GET supportedactions (dome)", r);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, r.find("[\"SetSafetyOverride\",\"GetSafetyOverride\"]"));
}

int main(int, char**)
{
    UNITY_BEGIN();
    RUN_TEST(test_error_numbers_positive);
    RUN_TEST(test_escape);
    RUN_TEST(test_response_string_is_always_quoted_and_escaped);
    RUN_TEST(test_response_no_truncation);
    RUN_TEST(test_response_types);
    RUN_TEST(test_nan_inf_become_value_not_set);
    RUN_TEST(test_error_responses);
    RUN_TEST(test_transaction_ids);
    RUN_TEST(test_parse_bool);
    RUN_TEST(test_parse_int32);
    RUN_TEST(test_parse_uint32);
    RUN_TEST(test_parse_double);
    RUN_TEST(test_state_list);
    RUN_TEST(test_iso_time);
    RUN_TEST(test_uuid_stable);
    RUN_TEST(test_examples);
    RUN_TEST(test_param_name_casing);
    return UNITY_END();
}
