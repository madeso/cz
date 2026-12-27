#pragma once

#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>


namespace cz
{

/// A json value. Asking for something that isn't there returns null or the default, so messages can be read without checking everything.
struct Json
{
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>; // in the same order as they were added

    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> value = nullptr;

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool x) : value(x) {}
    Json(int x) : value(static_cast<double>(x)) {}
    Json(std::size_t x) : value(static_cast<double>(x)) {}
    Json(const char* x) : value(std::string{x}) {}
    Json(std::string x) : value(std::move(x)) {}
    Json(Array x) : value(std::move(x)) {}
    Json(Object x) : value(std::move(x)) {}

    static Json object(std::initializer_list<std::pair<std::string, Json>> values);
    static Json array(std::initializer_list<Json> values = {});

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(value); }

    const Json& operator[](std::string_view key) const;

    /// Add to a object or a array, null is changed to one
    void set(std::string key, Json x);
    void add(Json x);

    const Array& items() const; // empty if it isn't a array
    std::string as_string() const; // empty if it isn't a string
    std::size_t as_size() const; // 0 if it isn't a positive number
    bool as_bool() const;

    /// On a single line
    std::string to_string() const;

    bool operator==(const Json&) const = default;
};

/// returns nullopt if it isn't valid
std::optional<Json>
parse_json(std::string_view text);

}
