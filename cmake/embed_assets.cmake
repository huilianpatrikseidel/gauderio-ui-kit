# Generates embedded C++ byte arrays + DLL-safe span getters for bundled fonts (Jost & Space Mono),
# locales (en-US, pt-BR), and centralized SVG icons so every app using guik_core.dll is 100% portable!
# Usage: cmake -DASSETS_DIR=... -DOUT_HPP=... -DOUT_CPP=... -P cmake/embed_assets.cmake

cmake_minimum_required(VERSION 3.24)

function(guik_append_binary_asset func_name var_name file_path out_cpp_var out_hpp_var)
    file(READ "${file_path}" hex_data HEX)
    string(LENGTH "${hex_data}" hex_len)
    math(EXPR byte_len "${hex_len} / 2")

    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," c_bytes "${hex_data}")

    set(hpp_decl "std::span<const uint8_t> ${func_name}() noexcept;\n")
    set(cpp_def  "namespace {\nalignas(16) const uint8_t ${var_name}[] = {\n${c_bytes}\n};\n} // namespace\nstd::span<const uint8_t> ${func_name}() noexcept { return {${var_name}, ${byte_len}u}; }\n\n")

    set(${out_hpp_var} "${${out_hpp_var}}${hpp_decl}" PARENT_SCOPE)
    set(${out_cpp_var} "${${out_cpp_var}}${cpp_def}" PARENT_SCOPE)
endfunction()

set(HPP_BODY "#pragma once\n#include <cstddef>\n#include <cstdint>\n#include <span>\n#include <string_view>\n\nnamespace gauderio::ui::embedded {\n\n")
set(CPP_BODY "#include \"guik_embedded_assets.hpp\"\n\nnamespace gauderio::ui::embedded {\n\n")

guik_append_binary_asset("jostRegular"      "kJostRegular"      "${ASSETS_DIR}/fonts/jost/Jost-Regular.ttf"           CPP_BODY HPP_BODY)
guik_append_binary_asset("jostMedium"       "kJostMedium"       "${ASSETS_DIR}/fonts/jost/Jost-Medium.ttf"            CPP_BODY HPP_BODY)
guik_append_binary_asset("jostSemiBold"     "kJostSemiBold"     "${ASSETS_DIR}/fonts/jost/Jost-SemiBold.ttf"          CPP_BODY HPP_BODY)
guik_append_binary_asset("jostBold"         "kJostBold"         "${ASSETS_DIR}/fonts/jost/Jost-Bold.ttf"              CPP_BODY HPP_BODY)
guik_append_binary_asset("spaceMonoRegular" "kSpaceMonoRegular" "${ASSETS_DIR}/fonts/space-mono/SpaceMono-Regular.ttf" CPP_BODY HPP_BODY)
guik_append_binary_asset("spaceMonoBold"    "kSpaceMonoBold"    "${ASSETS_DIR}/fonts/space-mono/SpaceMono-Bold.ttf"    CPP_BODY HPP_BODY)
guik_append_binary_asset("localeEnUs"       "kLocaleEnUs"       "${ASSETS_DIR}/locales/en-US.json"                     CPP_BODY HPP_BODY)
guik_append_binary_asset("localePtBr"       "kLocalePtBr"       "${ASSETS_DIR}/locales/pt-BR.json"                     CPP_BODY HPP_BODY)

# Embed all centralized SVG icons from assets/icons/*.svg
file(GLOB ICON_SVG_FILES "${ASSETS_DIR}/icons/*.svg")
list(SORT ICON_SVG_FILES)

set(ICON_ENTRY_DEFS "")
set(ICON_NAME_DEFS "")
set(ICON_IDX 0)
foreach(svg_path IN LISTS ICON_SVG_FILES)
    get_filename_component(icon_name "${svg_path}" NAME_WE)
    file(READ "${svg_path}" hex_data HEX)
    string(LENGTH "${hex_data}" hex_len)
    math(EXPR byte_len "${hex_len} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," c_bytes "${hex_data}")
    string(APPEND CPP_BODY "namespace {\nconst uint8_t kIconSvg_${ICON_IDX}[] = {${c_bytes}0x00};\n} // namespace\n")
    string(APPEND ICON_ENTRY_DEFS "    {\"${icon_name}\", std::string_view(reinterpret_cast<const char*>(kIconSvg_${ICON_IDX}), ${byte_len}u)},\n")
    string(APPEND ICON_NAME_DEFS "    \"${icon_name}\",\n")
    math(EXPR ICON_IDX "${ICON_IDX} + 1")
endforeach()

string(APPEND HPP_BODY "std::string_view findEmbeddedIconSvg(std::string_view name) noexcept;\n")
string(APPEND HPP_BODY "std::span<const std::string_view> embeddedIconNames() noexcept;\n")
string(APPEND HPP_BODY "\n} // namespace gauderio::ui::embedded\n")

string(APPEND CPP_BODY "namespace {\nstruct EmbeddedIconEntry { std::string_view name; std::string_view svg; };\n")
string(APPEND CPP_BODY "const EmbeddedIconEntry kEmbeddedIcons[] = {\n${ICON_ENTRY_DEFS}};\n")
string(APPEND CPP_BODY "const std::string_view kEmbeddedIconNames[] = {\n${ICON_NAME_DEFS}};\n} // namespace\n\n")
string(APPEND CPP_BODY "std::string_view findEmbeddedIconSvg(std::string_view name) noexcept {\n")
string(APPEND CPP_BODY "    for (const auto& e : kEmbeddedIcons) {\n")
string(APPEND CPP_BODY "        if (e.name == name) return e.svg;\n")
string(APPEND CPP_BODY "    }\n")
string(APPEND CPP_BODY "    return {};\n}\n\n")
string(APPEND CPP_BODY "std::span<const std::string_view> embeddedIconNames() noexcept {\n")
string(APPEND CPP_BODY "    return kEmbeddedIconNames;\n}\n")
string(APPEND CPP_BODY "} // namespace gauderio::ui::embedded\n")

get_filename_component(OUT_DIR "${OUT_HPP}" DIRECTORY)
file(MAKE_DIRECTORY "${OUT_DIR}")
file(WRITE "${OUT_HPP}" "${HPP_BODY}")
file(WRITE "${OUT_CPP}" "${CPP_BODY}")
