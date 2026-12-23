#include "messages.h"
#include "host_locale.h"

#include <algorithm>
#include <stdexcept>

namespace launcher {

std::span<const Message> catalog()
{
    static constexpr Message entries[] = {
#include "messages.inc"
    };
    return entries;
}

bool chinese_locale(std::string_view name)
{
    auto tag = name.substr(0, name.find_first_of("-_.@"));
    return tag == "zh" || tag == "ZH" || tag == "zH" || tag == "Zh";
}

bool use_chinese()
{
    static const bool chinese = [] {
        char name[HOST_LOCALE_CAP];
        return chinese_locale(host_ui_locale(name));
    }();
    return chinese;
}

static const Message *lookup(std::string_view key)
{
    auto entries = catalog();
    auto it = std::lower_bound(entries.begin(), entries.end(), key,
                               [](const Message &m, std::string_view k) { return m.key < k; });
    return it != entries.end() && it->key == key ? &*it : nullptr;
}

const char *tr(std::string_view key, bool chinese)
{
    const auto *m = lookup(key);
    if (!m)
        throw std::logic_error("Unknown message: " + std::string(key));
    return chinese && *m->chinese ? m->chinese : m->english;
}

std::string label(std::string_view kind, std::string_view code)
{
    auto key = std::string(kind) + "." + std::string(code);
    return lookup(key) ? tr(key) : std::string(code);
}

std::string format(std::string_view key, std::initializer_list<Field> fields)
{
    // Only parse the template. A profile name may itself contain braces.
    std::string_view rest = tr(key);
    std::string result;
    for (;;) {
        size_t begin = rest.find('{');
        if (begin == rest.npos)
            break;
        auto end = rest.find('}', begin);
        if (end == rest.npos)
            throw std::logic_error("Unterminated message field");
        auto name = rest.substr(begin + 1, end - begin - 1);
        auto field =
            std::find_if(fields.begin(), fields.end(), [name](auto &f) { return f.first == name; });
        if (field == fields.end())
            throw std::logic_error("Missing message field: " + std::string(name));
        result.append(rest.substr(0, begin));
        result += field->second;
        rest.remove_prefix(end + 1);
    }
    return result.append(rest);
}

std::string number(uint64_t value)
{
    auto digits = std::to_string(value);
    for (size_t i = digits.size(); i > 3; i -= 3)
        digits.insert(i - 3, 1, ',');
    return digits;
}

} // namespace launcher
