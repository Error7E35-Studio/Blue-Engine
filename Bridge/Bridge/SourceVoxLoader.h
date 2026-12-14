// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "../../Blue Engine Core/Engine/BlueAudioChannelAPI.h"
#include "SourceSoundFile.h"
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace BlueSource::Vox
{
struct Word
{
    std::string clip;
    float begin = 0, end = 1, volume = 1, speed = 1;
};
struct Parameters
{
    float begin = 0, end = 1, volume = 1, speed = 1;
};

inline void Modifiers(const std::string &text, size_t &cursor, Parameters &values)
{
    ++cursor; // Skip opening parenthesis / 跳过左括号。
    while (cursor < text.size())
    {
        while (cursor < text.size() && (text[cursor] == ' ' || text[cursor] == '\t'))
            ++cursor;
        if (cursor < text.size() && text[cursor] == ')')
        {
            ++cursor;
            return;
        }
        if (cursor == text.size())
            break;
        const char code = text[cursor++];
        const char *first = text.c_str() + cursor;
        char *last = nullptr;
        const float value = std::strtof(first, &last);
        if (last == first || !std::isfinite(value))
            throw std::runtime_error("Invalid VOX parameter value.");
        cursor = size_t(last - text.c_str());
        switch (code)
        {
        case 'v':
            values.volume = value / 100;
            break;
        case 'p':
            values.speed = value / 100;
            break;
        case 's':
            values.begin = value / 100;
            break;
        case 'e':
            values.end = value / 100;
            break;
        default:
            throw std::runtime_error(
                "VOX time compression/unknown parameters require an additional decoder.");
        }
        if (values.volume < 0 || values.volume > 1 || values.speed < .01f || values.speed > 2.55f ||
            values.begin < 0 || values.end > 1 || values.begin >= values.end)
            throw std::runtime_error("VOX parameter range is invalid.");
    }
    throw std::runtime_error("Unterminated VOX parameter list.");
}

// 仅转换句法和片段描述；PCM 裁剪、重采样与混合在 Engine 内完成。
// Decode syntax only. Engine performs PCM trimming, resampling and mixing.
inline std::vector<Word> Decode(const std::string &definition)
{
    if (definition.empty() || definition.size() > 8192 || definition.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid VOX sentence definition.");
    std::vector<Word> words;
    std::string folder = "vox/";
    Parameters defaults;
    size_t cursor = 0;
    while (cursor < definition.size())
    {
        while (cursor < definition.size() && uint8_t(definition[cursor]) <= 32)
            ++cursor;
        if (cursor == definition.size())
            break;
        if (definition[cursor] == '(')
        {
            Modifiers(definition, cursor, defaults);
            continue;
        }
        const size_t first = cursor;
        while (cursor < definition.size() && uint8_t(definition[cursor]) > 32 && definition[cursor] != '(')
            ++cursor;
        std::string token = definition.substr(first, cursor - first);
        if (token.find_first_of(",;)") != std::string::npos || token.back() == '.')
            throw std::runtime_error(
                "VOX punctuation timing is not connected; refusing to omit it silently.");
        Parameters values = defaults;
        if (cursor < definition.size() && definition[cursor] == '(')
            Modifiers(definition, cursor, values);
        const auto slash = token.find_last_of('/');
        if (slash != std::string::npos)
        {
            folder = token.substr(0, slash + 1);
            token.erase(0, slash + 1);
        }
        if (token.empty())
            throw std::runtime_error("VOX word is empty.");
        std::string clip = folder + token;
        if (token.find('.') == std::string::npos)
            clip += ".wav";
        words.push_back(
            {SoundFile::ParseName(clip.c_str()).key, values.begin, values.end, values.volume, values.speed});
        if (words.size() > 256)
            throw std::runtime_error("VOX sentence exceeds 256 segments.");
    }
    if (words.empty())
        throw std::runtime_error("VOX sentence has no waveform segments.");
    return words;
}
} // namespace BlueSource::Vox
