// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "SourceSoundScriptSupport.h"
#include "tier0/memalloc.h"
#include <cstring>
#include <limits>
#include <new>
using namespace BlueSource::SoundScript;
CSoundParametersInternal::CSoundParametersInternal()
    : m_pSoundNames(nullptr), m_pConvertedNames(nullptr), m_nSoundNames(0), m_nConvertedNames(0),
      channel(CHAN_AUTO), delay_msec(0), play_to_owner_only(false), had_missing_wave_files(false),
      uses_gender_token(false), m_bShouldPreload(false), reserved(0)
{
    SetVolume(1);
    SetPitch(100);
    SetSoundLevel(75);
}
CSoundParametersInternal::CSoundParametersInternal(const CSoundParametersInternal &source)
    : CSoundParametersInternal()
{
    CopyFrom(source);
}
CSoundParametersInternal::~CSoundParametersInternal()
{
    if (m_nSoundNames > 1)
        g_pMemAlloc->Free(m_pSoundNames);
    if (m_nConvertedNames > 1)
        g_pMemAlloc->Free(m_pConvertedNames);
}
void CSoundParametersInternal::AddToTail(SoundFile **output, uint16 *count, const SoundFile &source)
{
    if (*count == 65535)
        throw std::length_error("Too many sound variants.");
    // 与本地 SDK 的单元素内联存储一致；两项起使用 SDK 分配器。
    // Match the SDK's inline single-element representation and allocator ownership.
    if (!*count)
    {
        *output = nullptr;
        memcpy(output, &source, sizeof(source));
        *count = 1;
        return;
    }
    auto *fresh = static_cast<SoundFile *>(g_pMemAlloc->Alloc((size_t(*count) + 1) * sizeof(SoundFile)));
    if (!fresh)
        throw std::bad_alloc();
    memcpy(fresh, *count == 1 ? static_cast<void *>(output) : static_cast<void *>(*output),
           size_t(*count) * sizeof(SoundFile));
    memcpy(fresh + *count, &source, sizeof(source));
    if (*count > 1)
        g_pMemAlloc->Free(*output);
    *output = fresh;
    ++*count;
}
void CSoundParametersInternal::CopyFrom(const CSoundParametersInternal &source)
{
    if (this == &source)
        return;
    CSoundParametersInternal pending;
    for (int i = 0; i < source.NumSoundNames(); ++i)
        pending.AddSoundName(source.GetSoundNames()[i]);
    for (int i = 0; i < source.NumConvertedNames(); ++i)
        pending.AddConvertedName(source.GetConvertedNames()[i]);
    std::swap(m_pSoundNames, pending.m_pSoundNames);
    std::swap(m_pConvertedNames, pending.m_pConvertedNames);
    std::swap(m_nSoundNames, pending.m_nSoundNames);
    std::swap(m_nConvertedNames, pending.m_nConvertedNames);
    volume = source.volume;
    pitch = source.pitch;
    soundlevel = source.soundlevel;
    channel = source.channel;
    delay_msec = source.delay_msec;
    play_to_owner_only = source.play_to_owner_only;
    had_missing_wave_files = source.had_missing_wave_files;
    uses_gender_token = source.uses_gender_token;
    m_bShouldPreload = source.m_bShouldPreload;
    reserved = source.reserved;
}
bool CSoundParametersInternal::operator==(const CSoundParametersInternal &other) const
{
    if (channel != other.channel || float(volume.start) != float(other.volume.start) ||
        float(volume.range) != float(other.volume.range) || pitch.start != other.pitch.start ||
        pitch.range != other.pitch.range || soundlevel.start != other.soundlevel.start ||
        soundlevel.range != other.soundlevel.range || delay_msec != other.delay_msec ||
        play_to_owner_only != other.play_to_owner_only || uses_gender_token != other.uses_gender_token ||
        m_bShouldPreload != other.m_bShouldPreload || m_nSoundNames != other.m_nSoundNames ||
        m_nConvertedNames != other.m_nConvertedNames)
        return false;
    for (int i = 0; i < NumSoundNames(); ++i)
        if (GetSoundNames()[i].symbol != other.GetSoundNames()[i].symbol ||
            GetSoundNames()[i].gender != other.GetSoundNames()[i].gender)
            return false;
    for (int i = 0; i < NumConvertedNames(); ++i)
        if (GetConvertedNames()[i].symbol != other.GetConvertedNames()[i].symbol)
            return false;
    return true;
}
void CSoundParametersInternal::VolumeFromString(const char *text)
{
    auto r = Range(text);
    if (r.first < 0 || r.second > 1)
        throw std::runtime_error("Sound volume must be 0..1.");
    SetVolume(r.first, r.second - r.first);
}
void CSoundParametersInternal::PitchFromString(const char *text)
{
    auto r = Range(text);
    if (r.first < 0 || r.second > 255)
        throw std::runtime_error("Sound pitch must be 0..255.");
    SetPitch(r.first, r.second - r.first);
}
void CSoundParametersInternal::SoundLevelFromString(const char *text)
{
    // Match Source's symbolic lookup and tolerant ReadInterval numeric path.
    if (text && Lower(Trim(text)).starts_with("sndlvl_"))
    {
        SetSoundLevel(float(TextToSoundLevel(text)));
        return;
    }
    std::string value = text ? text : "";
    auto comma = value.find(',');
    const float first = float(std::atof(value.c_str()));
    const float last = comma == std::string::npos ? first : float(std::atof(value.c_str()+comma+1));
    if (!std::isfinite(first) || !std::isfinite(last) || first < 0 || last < 0 || first > 511 || last > 511)
        throw std::runtime_error("Sound level out of range.");
    SetSoundLevel((std::min)(first,last), std::fabs(last-first));
}
void CSoundParametersInternal::ChannelFromString(const char *text)
{
    SetChannel(Channel(text));
}
const char *CSoundParametersInternal::VolumeToString() const
{
    thread_local std::string value;
    value = Interval(float(volume.start), float(volume.start) + float(volume.range));
    return value.c_str();
}
const char *CSoundParametersInternal::PitchToString() const
{
    thread_local std::string value;
    value = Interval(pitch.start, pitch.start + pitch.range);
    return value.c_str();
}
const char *CSoundParametersInternal::SoundLevelToString() const
{
    thread_local std::string value;
    value = Interval(soundlevel.start, soundlevel.start + soundlevel.range);
    return value.c_str();
}
const char *CSoundParametersInternal::ChannelToString() const
{
    return ::ChannelToString(channel);
}
soundlevel_t TextToSoundLevel(const char *text)
{
    try { return soundlevel_t(int(Range(text).first)); }
    catch (const std::exception &) { return SNDLVL_NORM; } // Source defaults unknown symbolic levels to 75dB.
}
int TextToChannel(const char *text)
{
    return Channel(text);
}
const char *ChannelToString(int channel)
{
    switch (channel)
    {
    case CHAN_AUTO:
        return "CHAN_AUTO";
    case CHAN_WEAPON:
        return "CHAN_WEAPON";
    case CHAN_VOICE:
        return "CHAN_VOICE";
    case CHAN_ITEM:
        return "CHAN_ITEM";
    case CHAN_BODY:
        return "CHAN_BODY";
    case CHAN_STREAM:
        return "CHAN_STREAM";
    case CHAN_STATIC:
        return "CHAN_STATIC";
    case CHAN_VOICE2:
        return "CHAN_VOICE2";
    default:
        break;
    }
    thread_local std::string value;
    value = std::to_string(channel);
    return value.c_str();
}
const char *SoundLevelToString(soundlevel_t level)
{
    thread_local std::string text;
    text = std::to_string(int(level));
    return text.c_str();
}
const char *VolumeToString(float value)
{
    thread_local std::string text;
    text = Interval(value, value);
    return text.c_str();
}
const char *PitchToString(float value)
{
    thread_local std::string text;
    text = Interval(value, value);
    return text.c_str();
}
