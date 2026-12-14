// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "SoundEmitterSystem/isoundemittersystembase.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <utility>
namespace BlueSource::SoundScript
{
inline std::string Lower(std::string value)
{
    for (auto &c : value)
    {
        if (c == '\\')
            c = '/';
        else if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    }
    return value;
}
inline std::string Trim(std::string value)
{
    auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}
inline float Scalar(const std::string &input)
{
    auto text = Trim(input), key = Lower(text);
    const std::pair<const char *, float> symbols[]{
        {"vol_norm", 1},        {"pitch_norm", 100},     {"pitch_low", 95},       {"pitch_high", 120},
        {"sndlvl_none", 0},     {"sndlvl_idle", 60},     {"sndlvl_static", 66},   {"sndlvl_norm", 75},
        {"sndlvl_talking", 80}, {"sndlvl_gunfire", 140}, {"attn_none", 0},        {"attn_norm", .8f},
        {"attn_idle", 2},       {"attn_static", 1.25f},  {"attn_ricochet", 1.5f}, {"attn_gunfire", .27f}};
    for (auto &s : symbols)
        if (key == s.first)
            return s.second;
    if (key.starts_with("sndlvl_"))
    {
        text = text.substr(7);
        if (text.size() > 2 && Lower(text.substr(text.size() - 2)) == "db")
            text.resize(text.size() - 2);
    }
    char *end = nullptr;
    float value = std::strtof(text.c_str(), &end);
    if (end == text.c_str() || !end || *end || !std::isfinite(value))
        throw std::runtime_error("Invalid sound script scalar: " + input);
    return value;
}
inline std::pair<float, float> Range(const char *input)
{
    if (!input)
        throw std::runtime_error("Null sound interval.");
    std::string value = input;
    auto comma = value.find(',');
    float first = Scalar(value.substr(0, comma)),
          last = comma == std::string::npos ? first : Scalar(value.substr(comma + 1));
    if (last < first)
        std::swap(first, last);
    return {first, last};
}
inline int Channel(const char *input)
{
    if (!input)
        return CHAN_AUTO;
    auto text = Lower(Trim(input));
    const std::pair<const char *, int> names[]{
        {"chan_auto", CHAN_AUTO},          {"chan_weapon", CHAN_WEAPON}, {"chan_voice", CHAN_VOICE},
        {"chan_item", CHAN_ITEM},          {"chan_body", CHAN_BODY},     {"chan_stream", CHAN_STREAM},
        {"chan_static", CHAN_STATIC},      {"chan_voice2", CHAN_VOICE2}, {"chan_replace", CHAN_REPLACE},
        {"chan_user_base", CHAN_USER_BASE}};
    for (auto &n : names)
        if (text == n.first)
            return n.second;
    if (text.starts_with("chan_"))
        throw std::runtime_error("Unknown sound channel: " + text);
    float value = Scalar(text);
    if (value < float(CHAN_REPLACE) || value > 65535 || value != std::floor(value))
        throw std::runtime_error("Invalid sound channel.");
    return int(value);
}
inline std::string Interval(float first, float last)
{
    char text[96];
    if (first == last)
        std::snprintf(text, sizeof(text), "%.6g", first);
    else
        std::snprintf(text, sizeof(text), "%.6g, %.6g", first, last);
    return text;
}
inline std::string Expand(gender_t gender, std::string input)
{
    std::string replacement = gender == GENDER_FEMALE ? "female" : "male";
    size_t at = 0;
    while ((at = Lower(input).find("$gender", at)) != std::string::npos)
    {
        input.replace(at, 7, replacement);
        at += replacement.size();
    }
    return input;
}
inline std::string SoundPath(std::string input)
{
    // Source 的流式/空间化标记不是磁盘文件名的一部分。
    // Streaming/spatial sound control prefixes are not physical filename characters.
    while (!input.empty() && std::string("*#@><^)}?!").find(input.front()) != std::string::npos)
        input.erase(input.begin());
    input = Lower(input);
    if (!input.starts_with("sound/"))
        input = "sound/" + input;
    return input;
}
} // namespace BlueSource::SoundScript
