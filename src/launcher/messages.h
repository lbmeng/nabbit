#pragma once

#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace launcher {

struct Message {
    std::string_view key;
    const char *english;
    const char *chinese;
};

std::span<const Message> catalog();
bool chinese_locale(std::string_view name);
// Select once during startup, before launching worker threads
void set_display_locale(std::string_view name);
bool use_chinese();
const char *tr(std::string_view key, bool chinese = use_chinese());
std::string label(std::string_view kind, std::string_view code);
using Field = std::pair<std::string_view, std::string>;
std::string format(std::string_view key, std::initializer_list<Field> fields);
std::string number(uint64_t value);

} // namespace launcher
