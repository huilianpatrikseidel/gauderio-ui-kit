#pragma once

#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gauderio::ui {

enum class TextDirection : uint8_t {
    LTR = 0,
    RTL = 1
};

/// Lightweight i18n StringTable (loads assets/locales/*.json, zero ICU dependency!).
class StringTable {
public:
    bool loadFromJsonFile(std::string_view file_path);
    bool loadFromJsonString(std::string_view json_content);

    void setLocale(std::string locale_tag, TextDirection dir = TextDirection::LTR) {
        locale_ = std::move(locale_tag);
        direction_ = dir;
    }

    void setEntry(std::string key, std::string value) {
        entries_[std::move(key)] = std::move(value);
    }

    [[nodiscard]] std::string translate(std::string_view key,
                                        std::string_view fallback = {}) const {
        auto it = entries_.find(key);
        if (it != entries_.end()) return it->second;
        return fallback.empty() ? std::string(key) : std::string(fallback);
    }

    /// Formats positional placeholders {0}, {1}, ...
    [[nodiscard]] std::string format(std::string_view key,
                                     const std::vector<std::string>& args) const {
        std::string text = translate(key);
        for (size_t i = 0; i < args.size(); ++i) {
            const std::string token = "{" + std::to_string(i) + "}";
            size_t pos = 0;
            while ((pos = text.find(token, pos)) != std::string::npos) {
                text.replace(pos, token.size(), args[i]);
                pos += args[i].size();
            }
        }
        return text;
    }

    [[nodiscard]] std::string formatDecimal(double value, int precision = 1) const {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(precision) << value;
        std::string s = oss.str();
        if (locale_.rfind("pt", 0) == 0 || locale_.rfind("de", 0) == 0 || locale_.rfind("fr", 0) == 0) {
            for (char& c : s) if (c == '.') c = ',';
        }
        return s;
    }

    [[nodiscard]] const std::string& locale() const noexcept { return locale_; }
    [[nodiscard]] TextDirection direction() const noexcept { return direction_; }

private:
    struct TransparentStringHash {
        using is_transparent = void;
        size_t operator()(std::string_view sv) const noexcept {
            return std::hash<std::string_view>{}(sv);
        }
    };
    struct TransparentStringEqual {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const noexcept {
            return a == b;
        }
    };

    std::string locale_{"pt-BR"};
    TextDirection direction_{TextDirection::LTR};
    std::unordered_map<std::string, std::string, TransparentStringHash, TransparentStringEqual> entries_;
};

} // namespace gauderio::ui

namespace guik = gauderio::ui;
