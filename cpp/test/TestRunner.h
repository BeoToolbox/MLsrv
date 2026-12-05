// C++ port: minimal self-registering test runner that replaces xUnit (no C# original for this file).
// TEST(Suite, Name) registers a test; CHECK / CHECK_EQ throw on failure; THROWS(Type, expr) returns the caught exception.
// A [Theory] becomes one TEST that loops over its cases.
#pragma once

#include <algorithm>
#include <cstdint>
#include <exception>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace testrunner {

struct TestCase
{
    const char* Suite;
    const char* Name;
    void (*Function)();
};

inline std::vector<TestCase>& Registry()
{
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar
{
    Registrar(const char* suite, const char* name, void (*function)()) { Registry().push_back({suite, name, function}); }
};

/// <summary>Thrown by a failed check; ends the running test.</summary>
struct CheckFailure : std::exception
{
    std::string Message;
    explicit CheckFailure(std::string message) : Message(std::move(message)) {}
    const char* what() const noexcept override { return Message.c_str(); }
};

[[noreturn]] inline void Fail(const char* file, int line, const std::string& message)
{
    throw CheckFailure(std::string(file) + ":" + std::to_string(line) + ": " + message);
}

// ---- value text for failure messages ----

template <class T, class = void>
struct Streamable : std::false_type
{
};

template <class T>
struct Streamable<T, std::void_t<decltype(std::declval<std::ostream&>() << std::declval<const T&>())>> : std::true_type
{
};

template <class T>
std::string ToText(const T& value);

template <class T>
std::string ToText(const std::vector<T>& values)
{
    std::string text = "[";
    for (size_t i = 0; i < values.size(); i++)
        text += (i > 0 ? ", " : "") + ToText(values[i]);
    return text + "]";
}

template <class T>
std::string ToText(const std::optional<T>& value)
{
    return value ? ToText(*value) : std::string("null");
}

template <class A, class B>
std::string ToText(const std::pair<A, B>& value)
{
    return "(" + ToText(value.first) + ", " + ToText(value.second) + ")";
}

template <class T>
std::string ToText(const T& value)
{
    if constexpr (std::is_same_v<T, bool>)
        return value ? "true" : "false";
    else if constexpr (std::is_enum_v<T>)
        return std::to_string(static_cast<long long>(value));
    else if constexpr (std::is_integral_v<T>)
        return std::to_string(static_cast<long long>(value));
    else if constexpr (Streamable<T>::value)
    {
        std::ostringstream stream;
        stream << value;
        return stream.str();
    }
    else
        return "?";
}

template <class E, class F>
E Throws(F&& function, const char* file, int line, const char* text)
{
    try
    {
        function();
    }
    catch (const E& e)
    {
        return e;
    }
    catch (const std::exception& e)
    {
        Fail(file, line, std::string("THROWS: ") + text + " threw another exception: " + e.what());
    }
    Fail(file, line, std::string("THROWS: ") + text + " threw nothing");
}

// ---- helpers of the C# tests ----

/// <summary>Convert.ToHexString: upper case, no separators.</summary>
inline std::string Hex(const std::vector<uint8_t>& bytes)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string text;
    for (auto b : bytes)
    {
        text += digits[b >> 4];
        text += digits[b & 0x0F];
    }
    return text;
}

/// <summary>Convert.FromHexString(hex.Replace(" ", "")).</summary>
inline std::vector<uint8_t> FromHex(const std::string& hex)
{
    std::string text;
    for (auto c : hex)
    {
        if (c != ' ')
            text += c;
    }
    std::vector<uint8_t> bytes;
    for (size_t i = 0; i + 1 < text.size(); i += 2)
        bytes.push_back(static_cast<uint8_t>(std::stoi(text.substr(i, 2), nullptr, 16)));
    return bytes;
}

inline bool StartsWith(const std::string& text, const std::string& prefix)
{
    return text.compare(0, prefix.size(), prefix) == 0;
}

template <class T, class V>
bool Contains(const std::vector<T>& values, const V& value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

/// <summary>Assert.Single(collection, value): exactly one element equals value.</summary>
template <class T, class V>
bool Single(const std::vector<T>& values, const V& value)
{
    return std::count(values.begin(), values.end(), value) == 1;
}

/// <summary>list[^fromEnd] (throws std::out_of_range like C# IndexOutOfRange instead of undefined behaviour).</summary>
template <class T>
const T& Last(const std::vector<T>& values, size_t fromEnd = 1)
{
    if (fromEnd == 0 || fromEnd > values.size())
        throw std::out_of_range("index from end out of range");
    return values[values.size() - fromEnd];
}

/// <summary>bytes[..count] / bytes.Take(count).</summary>
inline std::vector<uint8_t> Head(const std::vector<uint8_t>& bytes, size_t count)
{
    return std::vector<uint8_t>(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(std::min(count, bytes.size())));
}

/// <summary>(byte)bytes.Take(count).Sum(b => b).</summary>
inline uint8_t SumOf(const std::vector<uint8_t>& bytes, size_t count)
{
    unsigned sum = 0;
    for (size_t i = 0; i < count && i < bytes.size(); i++)
        sum += bytes[i];
    return static_cast<uint8_t>(sum);
}

} // namespace testrunner

#define TESTRUNNER_CONCAT2(a, b) a##b
#define TESTRUNNER_CONCAT(a, b) TESTRUNNER_CONCAT2(a, b)

#define TEST(Suite, Name)                                                                                                      \
    static void Suite##_##Name();                                                                                              \
    static const testrunner::Registrar TESTRUNNER_CONCAT(Suite##_##Name, _registrar)(#Suite, #Name, &Suite##_##Name);         \
    static void Suite##_##Name()

#define CHECK(condition)                                                                                                       \
    do                                                                                                                         \
    {                                                                                                                          \
        if (!(condition))                                                                                                      \
            testrunner::Fail(__FILE__, __LINE__, "CHECK(" #condition ")");                                                    \
    } while (0)

#define CHECK_EQ(expected, actual)                                                                                             \
    do                                                                                                                         \
    {                                                                                                                          \
        const auto testrunner_expected = (expected);                                                                            \
        const auto testrunner_actual = (actual);                                                                              \
        if (!(testrunner_expected == testrunner_actual))                                                                       \
            testrunner::Fail(__FILE__, __LINE__,                                                                               \
                "CHECK_EQ(" #expected ", " #actual "): expected " + testrunner::ToText(testrunner_expected) + ", actual " +     \
                    testrunner::ToText(testrunner_actual));                                                                    \
    } while (0)

#define THROWS(Type, expression) testrunner::Throws<Type>([&] { (void)(expression); }, __FILE__, __LINE__, #expression)
