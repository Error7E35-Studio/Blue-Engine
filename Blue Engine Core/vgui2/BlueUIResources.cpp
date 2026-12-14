// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 字典查找、别名颜色、占位符替换、比例缩放均由原生 Blue UI 实现。
// Native Blue UI implements dictionary lookup, color aliases, placeholder expansion and scaling.
#include "BlueUIResourcesAPI.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
namespace
{
using R = BlueUIResult;
struct Entry
{
    std::string name, origin;
    std::wstring value;
};
struct Dictionary
{
    std::thread::id owner = std::this_thread::get_id();
    std::map<std::string, uint32_t> lookup;
    std::vector<Entry> entries;
};
std::string Fold(const char *text)
{
    std::string value = text ? text : "";
    for (auto &c : value)
    {
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        if (c == '\\')
            c = '/';
    }
    return value;
}
template <class F> R Use(void *pointer, F fn)
{
    if (!pointer)
        return R::InvalidArgument;
    auto &dictionary = *static_cast<Dictionary *>(pointer);
    if (dictionary.owner != std::this_thread::get_id())
        return R::WrongThread;
    try
    {
        return fn(dictionary);
    }
    catch (...)
    {
        return R::Failed;
    }
}
template <class S, class C> R Copy(const S &value, C *output, uint32_t capacity, uint32_t *required)
{
    if (!required || (!output && capacity))
        return R::InvalidArgument;
    *required = uint32_t(value.size() + 1);
    if (!output && !capacity)
        return R::Ok;
    if (capacity < *required)
    {
        if (capacity)
            *output = 0;
        return R::InvalidArgument;
    }
    std::copy(value.begin(), value.end(), output);
    output[value.size()] = 0;
    return R::Ok;
}
R __cdecl Create(void **output)
{
    if (!output)
        return R::InvalidArgument;
    *output = nullptr;
    try
    {
        *output = new Dictionary;
        return R::Ok;
    }
    catch (...)
    {
        return R::Failed;
    }
}
R __cdecl Destroy(void *value)
{
    if (!value)
        return R::InvalidArgument;
    if (static_cast<Dictionary *>(value)->owner != std::this_thread::get_id())
        return R::WrongThread;
    delete static_cast<Dictionary *>(value);
    return R::Ok;
}
R __cdecl Clear(void *value)
{
    return Use(value, [](Dictionary &d) {
        d.entries.clear();
        d.lookup.clear();
        return R::Ok;
    });
}
R __cdecl Put(void *value, const char *name, const wchar_t *text, const char *origin, uint32_t *index)
{
    return Use(value, [&](Dictionary &d) {
        if (!name || !*name || !text || !index || std::strlen(name) > 4096 || std::wcslen(text) > 1048576)
            return R::InvalidArgument;
        const auto key = Fold(name);
        auto found = d.lookup.find(key);
        if (found != d.lookup.end())
        {
            Entry replacement{d.entries[found->second].name, origin ? origin : "", text};
            d.entries[found->second] = std::move(replacement);
            *index = found->second;
            return R::Ok;
        }
        if (d.entries.size() >= 1048576)
            return R::Failed;
        Entry entry{name, origin ? origin : "", text};
        const auto id = uint32_t(d.entries.size());
        d.entries.push_back(std::move(entry));
        try
        {
            d.lookup.emplace(key, id);
        }
        catch (...)
        {
            d.entries.pop_back();
            throw;
        }
        *index = id;
        return R::Ok;
    });
}
R __cdecl Find(void *value, const char *name, uint32_t *index)
{
    return Use(value, [&](Dictionary &d) {
        if (!name || !index)
            return R::InvalidArgument;
        const auto it = d.lookup.find(Fold(name));
        *index = it == d.lookup.end() ? UINT32_MAX : it->second;
        return R::Ok;
    });
}
R __cdecl Read(void *value, uint32_t index, wchar_t *out, uint32_t capacity, uint32_t *required)
{
    return Use(value, [&](Dictionary &d) {
        return index < d.entries.size() ? Copy(d.entries[index].value, out, capacity, required)
                                        : R::InvalidHandle;
    });
}
R __cdecl Name(void *value, uint32_t index, char *out, uint32_t capacity, uint32_t *required)
{
    return Use(value, [&](Dictionary &d) {
        return index < d.entries.size() ? Copy(d.entries[index].name, out, capacity, required)
                                        : R::InvalidHandle;
    });
}
R __cdecl Origin(void *value, uint32_t index, char *out, uint32_t capacity, uint32_t *required)
{
    return Use(value, [&](Dictionary &d) {
        return index < d.entries.size() ? Copy(d.entries[index].origin, out, capacity, required)
                                        : R::InvalidHandle;
    });
}
R __cdecl Count(void *value, uint32_t *count)
{
    return Use(value, [&](Dictionary &d) {
        if (!count)
            return R::InvalidArgument;
        *count = uint32_t(d.entries.size());
        return R::Ok;
    });
}
R __cdecl Color(void *value, const char *name, uint32_t fallback, uint32_t *output)
{
    return Use(value, [&](Dictionary &d) {
        if (!name || !output)
            return R::InvalidArgument;
        *output = fallback;
        std::string key = Fold(name);
        std::set<std::string> visited;
        for (unsigned depth = 0; depth < 64; ++depth)
        {
            if (!visited.insert(key).second)
                return R::InvalidArgument;
            auto found = d.lookup.find(key);
            if (found == d.lookup.end())
                found = d.lookup.find("colors/" + key);
            if (found == d.lookup.end())
                found = d.lookup.find("basesettings/" + key);
            std::wstring literal;
            if (found == d.lookup.end())
                for (unsigned char c : key)
                {
                    if (c > 127)
                        return R::Ok;
                    literal.push_back(wchar_t(c));
                }
            const auto &text = found == d.lookup.end() ? literal : d.entries[found->second].value;
            int r = 0, g = 0, b = 0, a = 255;
            std::wistringstream components(text);
            bool numeric = bool(components >> r >> g >> b);
            if (numeric)
            {
                components >> std::ws;
                if (!components.eof())
                {
                    numeric = bool(components >> a);
                    components >> std::ws;
                    numeric = numeric && components.eof();
                }
            }
            if (numeric)
            {
                const auto byte = [](int n) { return uint32_t((std::clamp)(n, 0, 255)); };
                *output = byte(r) | (byte(g) << 8) | (byte(b) << 16) | (byte(a) << 24);
                return R::Ok;
            }
            if (found == d.lookup.end())
                return R::Ok;
            std::string alias;
            for (wchar_t c : text)
            {
                if (c > 127)
                    return R::InvalidArgument;
                alias.push_back(char(c));
            }
            key = Fold(alias.c_str());
        }
        return R::InvalidArgument;
    });
}
R __cdecl Scale(int32_t value, int32_t height, uint32_t inverse, int32_t *output)
{
    if (!output || height <= 0 || inverse > 1)
        return R::InvalidArgument;
    const double scaled = double(value) * (inverse ? 480.0 / height : height / 480.0);
    if (scaled < INT32_MIN || scaled > INT32_MAX)
        return R::InvalidArgument;
    *output = int32_t(scaled);
    return R::Ok;
}
R __cdecl Format(const wchar_t *format, const wchar_t *const *names, const wchar_t *const *values,
                 uint32_t count, wchar_t *out, uint32_t capacity, uint32_t *required)
{
    if (!format || (count && (!names || !values)) || count > 4096)
        return R::InvalidArgument;
    try
    {
        std::wstring result;
        for (size_t i = 0; format[i];)
        {
            if (format[i] != L'%')
            {
                result.push_back(format[i++]);
                continue;
            }
            if (format[i + 1] == L'%')
            {
                result.push_back(L'%');
                i += 2;
                continue;
            }
            const auto end = std::wcschr(format + i + 1, L'%');
            if (!end)
            {
                result.append(format + i);
                break;
            }
            const std::wstring token(format + i + 1, end);
            const wchar_t *replacement = nullptr;
            for (uint32_t n = 0; n < count; ++n)
                if (names[n] && values[n] && token == names[n])
                {
                    replacement = values[n];
                    break;
                }
            if (replacement)
                result.append(replacement);
            else
                result.append(format + i, size_t(end - (format + i)) + 1);
            i = size_t(end - format) + 1;
            if (result.size() > 1048576)
                return R::InvalidArgument;
        }
        return Copy(result, out, capacity, required);
    }
    catch (...)
    {
        return R::Failed;
    }
}
const BlueUIResourcesAPI api{1,    sizeof(api), Create, Destroy, Clear, Put,   Find,
                             Read, Name,        Origin, Count,   Color, Scale, Format};
} // namespace
extern "C" __declspec(dllexport)
const BlueUIResourcesAPI *__cdecl BlueVGUI_GetResourcesAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
