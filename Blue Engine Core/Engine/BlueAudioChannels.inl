// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 仅由 BlueAudioService.cpp 在其内部命名空间中包含。
// Included only inside BlueAudioService.cpp's private namespace.

R ChannelRecipient(const Context &context, BlueHostClient client)
{
    BlueGameHostInfo host{};
    host.size = sizeof(host);
    const auto status = Hosts().ReadHost(context.host, &host);
    if (status != R::Ok)
        return status;
    for (uint32_t slot = 0; slot < host.maxClients; ++slot)
    {
        BlueHostClientInfo peer{};
        peer.size = sizeof(peer);
        const auto read = Hosts().ReadClient(context.host, slot, &peer);
        if (read == R::NotReady)
            continue;
        if (read != R::Ok)
            return read;
        if (peer.client == client)
        {
            if (peer.flags & BLUE_HOST_CLIENT_FAKE)
                return R::InvalidArgument;
            // 当前后端代表本地输出；远程传输没有接通时明确失败。
            // Reject remote delivery until a real packet transport is connected.
            return (peer.flags & BLUE_HOST_CLIENT_LOCAL) ? R::Ok : R::NotReady;
        }
    }
    return R::InvalidHandle;
}

R __cdecl ChannelCache(uint64_t context, const char *clip, uint32_t action, uint32_t *pinned)
{
    if (!pinned || action > 1)
        return R::InvalidArgument;
    return Call(context, [&] {
        auto *value = Get(context);
        if (!value)
            return R::InvalidHandle;
        const auto found = value->clips.find(Key(clip));
        if (found == value->clips.end())
            return R::NotReady;
        if (action)
            found->second->pinned = true;
        *pinned = found->second->pinned ? 1u : 0u;
        return R::Ok;
    });
}

bool ChannelMatches(const Emission &emission, const BlueAudioChannelControl &query)
{
    return emission.managed && emission.owner == query.owner &&
           (query.channel < 0 || query.channel == emission.channel) &&
           (!query.clip || emission.name == query.clip);
}

R EmitChannel(uint64_t context, const BlueAudioChannelEmission *input, uint64_t *voice,const BlueAudioLayerEmission *layers)
{
    constexpr uint32_t allowed = BLUE_AUDIO_INITIAL | BLUE_AUDIO_PAUSABLE | BLUE_AUDIO_KEEP_CHANNEL |
                                 BLUE_AUDIO_FOLLOW_OWNER | BLUE_AUDIO_REPLACE_SAMPLE | BLUE_AUDIO_SPATIAL_STEREO;
    if (!input || input->size != sizeof(*input) || !voice || !input->owner || input->channel < 0 ||
        input->channel > 255 || (input->flags & ~allowed) || input->recipientCount > 256 ||
        (input->recipientCount && !input->recipients) || !Finite3(input->position) ||
        !Finite3(input->ownerPosition) || !std::isfinite(input->volume) || input->volume < 0 ||
        input->volume > 1 || !std::isfinite(input->pitch) || input->pitch < .01f || input->pitch > 2.55f ||
        !std::isfinite(input->attenuation) || input->attenuation < 0 || !std::isfinite(input->delay) ||
        input->delay < 0 || input->delay > 3600)
        return R::InvalidArgument;
    *voice = 0;
    return Call(context, [&] {
        auto *value = Get(context);
        if (!value)
            return R::InvalidHandle;
        const auto name = Key(input->clip);
        const auto clip = value->clips.find(name);
        if (clip == value->clips.end())
            return R::NotReady;
        if(!Resident(*value,clip->second))return R::NotReady;
        // 先验证整个接收集合，再改变声道，避免混合本地/远程过滤器造成部分提交。
        // Validate the complete audience before mutating any existing channel.
        std::vector<BlueHostClient> recipients;
        for (uint32_t index = 0; index < input->recipientCount; ++index)
        {
            const auto recipient = input->recipients[index];
            const auto status = ChannelRecipient(*value, recipient);
            if (status != R::Ok)
                return status;
            if (std::find(recipients.begin(), recipients.end(), recipient) == recipients.end())
                recipients.push_back(recipient);
        }
        const bool initial = (input->flags & BLUE_AUDIO_INITIAL) != 0;
        if (recipients.empty() && !initial)
            return R::Ok; // Empty audience, not a delivered sound.
        // Tick 回收确实结束的 OpenAL voice，不用估算时长猜测是否仍在播放。
        // Reap genuinely completed sources before enforcing the voice limit.
        Tick(*value, Now());
        std::vector<decltype(value->emitters)::iterator> replaced;
        for (auto current = value->emitters.begin(); current != value->emitters.end(); ++current)
        {
            const auto &old = *current->second;
            if (!old.managed || old.owner != input->owner)
                continue;
            const bool same = (input->flags & BLUE_AUDIO_REPLACE_SAMPLE)
                                  ? old.name == name
                                  : input->channel != 0 && old.channel == input->channel;
            if (!same)
                continue;
            if (input->flags & BLUE_AUDIO_KEEP_CHANNEL)
                return R::Ok;
            replaced.push_back(current);
        }
        if (value->emitters.size() - replaced.size() >= 128)
            return R::NotReady;
        if (value->nextVoice >= (uint64_t(1) << 63))
            return R::InternalError;
        const uint64_t id = (uint64_t(1) << 63) | value->nextVoice;
        auto pending = std::make_unique<Emission>();
        pending->managed = true;
        pending->owner = input->owner;
        pending->channel = input->channel;
        pending->channelFlags = input->flags;
        pending->recipients = std::move(recipients);
        pending->emitter = id;
        pending->name = name;
        pending->clip = clip->second;
        pending->volume = input->volume;
        pending->pitch = input->pitch;
        pending->attenuation = input->attenuation;
        pending->start = Now() + input->delay;
        pending->initial = initial;
        pending->shouldPause = (input->flags & BLUE_AUDIO_PAUSABLE) != 0;
        if(layers){pending->layerMode=uint32_t(layers->mode);pending->nearDistance=layers->nearDistance;pending->farDistance=layers->farDistance;
            std::copy_n(layers->direction,3,pending->layerDirection);}
        for (int axis = 0; axis < 3; ++axis)
        {
            pending->position[axis] = input->position[axis];
            pending->offset[axis] = input->position[axis] - input->ownerPosition[axis];
        }
        // map 插入先于释放旧声道；分配失败保留旧的实际声音。
        // Allocate first so failure preserves the previous audible channel.
        value->emitters.emplace(std::make_pair(id, name), std::move(pending));
        for (auto old : replaced)
            value->emitters.erase(old);
        ++value->nextVoice;
        *voice = id;
        return R::Ok;
    });
}
R __cdecl ChannelEmit(uint64_t context,const BlueAudioChannelEmission *input,uint64_t *voice){return EmitChannel(context,input,voice,nullptr);}
R __cdecl LayerEmit(uint64_t context,const BlueAudioLayerEmission *input,uint64_t *voice){
    if(!input||input->size!=sizeof(*input)||uint32_t(input->mode)<1||uint32_t(input->mode)>3||!Finite3(input->direction)||
       !std::isfinite(input->nearDistance)||!std::isfinite(input->farDistance)||input->nearDistance<0||input->farDistance<=input->nearDistance)return R::InvalidArgument;
    return EmitChannel(context,input->sound,voice,input);
}

R __cdecl ChannelControl(uint64_t context, const BlueAudioChannelControl *query)
{
    constexpr uint32_t allowed =
        BLUE_AUDIO_STOP | BLUE_AUDIO_EXIT_LOOP | BLUE_AUDIO_VOLUME | BLUE_AUDIO_PITCH;
    if (!query || query->size != sizeof(*query) || !query->owner || query->channel < -1 ||
        query->channel > 255 || !query->flags || (query->flags & ~allowed) ||
        ((query->flags & BLUE_AUDIO_VOLUME) &&
         (!std::isfinite(query->volume) || query->volume < 0 || query->volume > 1)) ||
        ((query->flags & BLUE_AUDIO_PITCH) &&
         (!std::isfinite(query->pitch) || query->pitch < .01f || query->pitch > 2.55f)))
        return R::InvalidArgument;
    return Call(context, [&] {
        auto *value = Get(context);
        if (!value)
            return R::InvalidHandle;
        const std::string name = query->clip ? Key(query->clip) : std::string{};
        BlueAudioChannelControl normalized = *query;
        normalized.clip = query->clip ? name.c_str() : nullptr;
        uint32_t matches = 0;
        for (auto current = value->emitters.begin(); current != value->emitters.end();)
        {
            auto &emission = *current->second;
            if (!ChannelMatches(emission, normalized))
            {
                ++current;
                continue;
            }
            ++matches;
            if (query->flags & BLUE_AUDIO_STOP)
            {
                current = value->emitters.erase(current);
                continue;
            }
            if (query->flags & BLUE_AUDIO_VOLUME)
                emission.volume = query->volume;
            if (query->flags & BLUE_AUDIO_PITCH)
                emission.pitch = query->pitch;
            if ((query->flags & BLUE_AUDIO_EXIT_LOOP) && emission.clip->looped)
            {
                emission.stopLoop = true;
                if (emission.voice)
                    value->backend.ExitLoop(emission.voice);
                if(emission.secondVoice)value->backend.ExitLoop(emission.secondVoice);
            }
            ++current;
        }
        // 停止一个已结束的声音是幂等操作；修改不存在的声音应报告未就绪。
        // Stops are idempotent; changing an absent voice is not successful playback.
        return matches || (query->flags & (BLUE_AUDIO_STOP | BLUE_AUDIO_EXIT_LOOP)) ? R::Ok : R::NotReady;
    });
}

R __cdecl ChannelMove(uint64_t context, uint64_t owner, const float *position)
{
    if (!owner || !position || !Finite3(position))
        return R::InvalidArgument;
    return Call(context, [&] {
        auto *value = Get(context);
        if (!value)
            return R::InvalidHandle;
        for (auto &entry : value->emitters)
        {
            auto &emission = *entry.second;
            if (emission.managed && emission.owner == owner &&
                (emission.channelFlags & BLUE_AUDIO_FOLLOW_OWNER))
                for (int axis = 0; axis < 3; ++axis)
                    emission.position[axis] = position[axis] + emission.offset[axis];
        }
        return R::Ok;
    });
}

R __cdecl ChannelRead(uint64_t context, BlueAudioChannelVoice *output, uint32_t capacity, uint32_t *count)
{
    if (!count || (capacity && !output))
        return R::InvalidArgument;
    *count = 0;
    return Call(context, [&] {
        auto *value = Get(context);
        if (!value)
            return R::InvalidHandle;
        Tick(*value, Now());
        for (const auto &entry : value->emitters)
            if (entry.second->managed)
                ++*count;
        if (capacity < *count)
            return R::BufferTooSmall;
        uint32_t index = 0;
        for (const auto &entry : value->emitters)
        {
            const auto &emission = *entry.second;
            if (!emission.managed)
                continue;
            BlueAudioChannelVoice info{};
            info.size = sizeof(info);
            info.voice = emission.emitter;
            info.owner = emission.owner;
            info.channel = emission.channel;
            info.flags = emission.channelFlags;
            info.started = emission.started ? 1u : 0u;
            std::memcpy(info.position, emission.position, sizeof(info.position));
            info.volume = emission.volume;
            info.pitch = emission.pitch;
            std::memcpy(info.clip, emission.name.c_str(), emission.name.size() + 1);
            output[index++] = info;
        }
        return R::Ok;
    });
}

R __cdecl ChannelSequence(uint64_t context, const char *name, const BlueAudioSegment *segments,
                          uint32_t count, BlueAudioClipInfo *output)
{
    if (!segments || !count || count > 256 || !output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call(context, [&] {
        auto *value = Get(context);
        if (!value)
            return R::InvalidHandle;
        const auto key = Key(name);
        const auto existing = value->clips.find(key);
        if (existing != value->clips.end() && (!existing->second->pcm.empty() || !existing->second->encoded.empty()))
        {
            *output = Info(*existing->second);
            return R::Ok;
        }
        auto pending = std::make_shared<Clip>();
        pending->rate = 44100;
        pending->channels = 1;
        // 片段在 Core 中裁剪、调速和下混为单声道，生成实际可空间化的 PCM。
        // Trim/resample/downmix segments into genuine spatializable PCM in Core.
        for (uint32_t index = 0; index < count; ++index)
        {
            const auto &segment = segments[index];
            if (!std::isfinite(segment.beginFraction) || !std::isfinite(segment.endFraction) ||
                segment.beginFraction < 0 || segment.endFraction > 1 ||
                segment.beginFraction >= segment.endFraction || !std::isfinite(segment.speed) ||
                segment.speed < .01f || segment.speed > 2.55f || !std::isfinite(segment.volume) ||
                segment.volume < 0 || segment.volume > 1)
                return R::InvalidArgument;
            const auto found = value->clips.find(Key(segment.clip));
            if (found == value->clips.end())
                return R::NotReady;
            if(!Resident(*value,found->second))return R::NotReady;
            const Clip &source = *found->second;
            const uint64_t begin = uint64_t(segment.beginFraction * source.frames);
            const uint64_t end = uint64_t(segment.endFraction * source.frames);
            if (begin >= end)
                return R::InvalidArgument;
            const double step = double(source.rate) * segment.speed / pending->rate;
            const uint64_t frames = uint64_t(std::ceil(double(end - begin) / step));
            if (frames > (Budget - pending->pcm.size()) / sizeof(float))
                return R::AllocationFailed;
            const size_t offset = pending->pcm.size();
            pending->pcm.resize(offset + size_t(frames) * sizeof(float));
            auto sample = [&](uint64_t frame) {
                float result = 0;
                for (uint32_t channel = 0; channel < source.channels; ++channel)
                {
                    float input = 0;
                    std::memcpy(&input,
                                source.pcm.data() + (frame * source.channels + channel) * sizeof(float),
                                sizeof(float));
                    result += input / source.channels;
                }
                return result;
            };
            for (uint64_t frame = 0; frame < frames; ++frame)
            {
                const double position = (std::min)(double(end - 1), double(begin) + frame * step);
                const uint64_t first = uint64_t(position), second = (std::min)(end - 1, first + 1);
                const float ratio = float(position - first);
                const float a = sample(first), b = sample(second);
                const float mixed = std::clamp((a + (b - a) * ratio) * segment.volume, -1.f, 1.f);
                std::memcpy(pending->pcm.data() + offset + frame * sizeof(float), &mixed, sizeof(mixed));
            }
        }
        if (!Room(*value,pending->pcm.size(),false))
            return R::AllocationFailed;
        pending->frames = pending->pcm.size() / sizeof(float);
        pending->age = ++value->age;
        if(existing!=value->clips.end())pending->pinned=existing->second->pinned;
        value->clips[key]=pending;
        *output = Info(*pending);
        return R::Ok;
    });
}

R __cdecl ChannelUpdate(uint64_t context)
{
    return Call(context, [&] {
        auto *value = Get(context);
        if (!value)
            return R::InvalidHandle;
        Tick(*value, Now());
        return R::Ok;
    });
}
const BlueAudioChannelAPI channelAPI{sizeof(BlueAudioChannelAPI),
                                     1,
                                     ChannelCache,
                                     ChannelEmit,
                                     ChannelControl,
                                     ChannelMove,
                                     ChannelRead,
                                     ChannelSequence,
                                     ChannelUpdate};
