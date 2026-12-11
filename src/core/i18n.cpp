#include "guik/core/i18n.hpp"

#include <fstream>
#include <nlohmann/json.hpp>

namespace gauderio::ui {

bool StringTable::loadFromJsonFile(std::string_view file_path) {
    std::ifstream ifs(std::string(file_path), std::ios::binary);
    if (!ifs.is_open()) return false;
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return loadFromJsonString(content);
}

bool StringTable::loadFromJsonString(std::string_view json_content) {
    try {
        auto j = nlohmann::json::parse(json_content);
        if (!j.is_object()) return false;
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (it.value().is_string()) {
                entries_[it.key()] = it.value().get<std::string>();
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace gauderio::ui
