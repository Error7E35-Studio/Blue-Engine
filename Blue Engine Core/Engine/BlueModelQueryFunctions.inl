// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 与几何目录使用同一互斥量和共享 Asset，不另建模型真值副本。
// Share the geometry registry/mutex/Asset rather than duplicate authoritative models.
Resource *ResourceFor(uint32_t handle, std::shared_ptr<Asset> &asset)
{
    auto found = Store().resources.find(handle);
    if (found == Store().resources.end())
        return nullptr;
    asset = found->second.asset.lock();
    if (!asset || !asset->details)
        return nullptr;
    auto &resource = found->second;
    if (Store().frameDepth)
    {
        if (Store().frameOwner != std::this_thread::get_id())
            return nullptr;
        if(!resource.frame)Store().frameResources.push_back(&resource);
        resource.frame = true;
        resource.pin = asset;
    }
    return &resource;
}
void UpdatePin(Resource &resource, const std::shared_ptr<Asset> &asset)
{
    resource.pin = (resource.references || resource.locks || resource.frame) ? asset : nullptr;
}

R __cdecl DetailedAdd(uint64_t catalog, const BlueModelDefinition *definition,
                      const BlueModelDetails *details, uint32_t *output)
{
    if (!definition || !details || !output || definition->size != sizeof(*definition) ||
        details->size != sizeof(*details))
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        auto *target = Find(catalog);
        if (!target)
            return R::InvalidHandle;
        const auto key = Key(definition->name);
        const auto existing = target->names.find(key);
        if (existing != target->names.end())
        {
            auto &asset = target->assets[existing->second - 1];
            if (!asset->details)
                asset->details = std::make_unique<ModelDetails>(*details);
            *output = existing->second;
            return R::Ok;
        }
        Need(target->assets.size() < 65535);
        auto pending = std::make_shared<Asset>(*definition);
        pending->details = std::make_unique<ModelDetails>(*details);
        const auto index = uint32_t(target->assets.size() + 1);
        pending->info.index = index;
        target->assets.reserve(target->assets.size() + 1);
        target->names.emplace(key, index);
        target->assets.push_back(std::move(pending));
        *output = index;
        return R::Ok;
    });
}
R __cdecl ResourceAcquire(uint64_t catalog, uint32_t index, uint32_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        auto *owner = Find(catalog);
        if (!owner)
            return R::InvalidHandle;
        if (!index || index > owner->assets.size())
            return R::InvalidArgument;
        auto asset = owner->assets[index - 1];
        if (!asset->details)
            return R::NotReady;
        if (!asset->details->resource)
        {
            if (Store().nextResource >= 65535)
                return R::NotReady;
            const uint32_t handle = Store().nextResource;
            Resource resource;
            resource.asset = asset;
            Store().resources.emplace(handle, std::move(resource));
            asset->details->resource = handle;
            ++Store().nextResource;
        }
        *output = asset->details->resource;
        std::shared_ptr<Asset> retained;
        return ResourceFor(*output, retained) ? R::Ok : R::WrongThread;
    });
}
R __cdecl ResourceInfo(uint32_t handle, BlueModelQueryInfo *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call([&] {
        std::shared_ptr<Asset> asset;
        auto *resource = ResourceFor(handle, asset);
        if (!resource)
            return R::InvalidHandle;
        const auto &metadata = *asset->details;
        BlueModelQueryInfo info{};
        info.size = sizeof(info);
        info.resource = handle;
        info.asset = asset->info;
        info.kind = metadata.kind;
        info.frames = metadata.frames;
        info.width = metadata.width;
        info.height = metadata.height;
        info.collisionBits = metadata.contents;
        info.flags = metadata.flags;
        info.references = resource->references;
        info.locks = resource->locks;
        info.dynamic = resource->dynamic ? 1u : 0u;
        std::copy(metadata.illumination, metadata.illumination + 3, info.illumination);
        double radiusSquared = 0;
        for (int axis = 0; axis < 3; ++axis)
        {
            const double extent = (std::max)(std::abs(double(asset->info.renderBounds.mins[axis])),
                                             std::abs(double(asset->info.renderBounds.maxs[axis])));
            radiusSquared += extent * extent;
        }
        const double radius = std::sqrt(radiusSquared);
        Need(radius <= (std::numeric_limits<float>::max)());
        info.radius = float(radius);
        *output = info;
        return R::Ok;
    });
}
R __cdecl ResourceRead(uint32_t handle, uint32_t part, void *output, uint32_t capacity, uint32_t *count)
{
    if (!count || (capacity && !output) || part > BLUE_MODEL_AUTOPLAY)
        return R::InvalidArgument;
    *count = 0;
    return Call([&] {
        std::shared_ptr<Asset> asset;
        if (!ResourceFor(handle, asset))
            return R::InvalidHandle;
        const auto &metadata = *asset->details;
        const void *data = nullptr;
        size_t bytes = 0;
        switch (part)
        {
        case BLUE_MODEL_TEXT:
            data = metadata.text.c_str();
            bytes = metadata.text.size() + 1;
            break;
        case BLUE_MODEL_ADAPTER_IMAGE:
            data = metadata.adapter.data();
            bytes = metadata.adapter.size();
            break;
        case BLUE_MODEL_VERTEX_IMAGE:
            data = metadata.vertex.data();
            bytes = metadata.vertex.size();
            break;
        case BLUE_MODEL_STREAM_IMAGE:
            data = metadata.stream.data();
            bytes = metadata.stream.size();
            break;
        case BLUE_MODEL_PLANES:
            data = metadata.planes.data();
            bytes = metadata.planes.size() * sizeof(BlueModelPlane);
            break;
        case BLUE_MODEL_AUTOPLAY:
            data = metadata.autoplay.data();
            bytes = metadata.autoplay.size() * sizeof(uint16_t);
            break;
        }
        *count = uint32_t(bytes);
        if (capacity < bytes)
            return R::BufferTooSmall;
        if (bytes)
            std::memcpy(output, data, bytes);
        return R::Ok;
    });
}
R ResourceCount(uint32_t handle, int32_t delta, uint32_t *output, bool lock)
{
    if (!output)
        return R::InvalidArgument;
    return Call([&] {
        std::shared_ptr<Asset> asset;
        auto *resource = ResourceFor(handle, asset);
        if (!resource)
            return R::InvalidHandle;
        auto &value = lock ? resource->locks : resource->references;
        const int64_t next = int64_t(value) + delta;
        if (next < 0 || next > INT_MAX)
            return R::InvalidArgument;
        value = uint32_t(next);
        UpdatePin(*resource, asset);
        *output = value;
        return R::Ok;
    });
}
R __cdecl ResourceReference(uint32_t handle, int32_t delta, uint32_t *output)
{
    return ResourceCount(handle, delta, output, false);
}
R __cdecl ResourceLock(uint32_t handle, int32_t delta, uint32_t *output)
{
    return ResourceCount(handle, delta, output, true);
}
R __cdecl ResourceDynamic(uint32_t handle, uint32_t enabled)
{
    if (enabled > 1)
        return R::InvalidArgument;
    return Call([&] {
        std::shared_ptr<Asset> asset;
        auto *entry = ResourceFor(handle, asset);
        if (!entry)
            return R::InvalidHandle;
        entry->dynamic = enabled != 0;
        return R::Ok;
    });
}
R __cdecl ResourceFrame(uint32_t action, BlueModelCacheStatus *output)
{
    if (action > 5 || !output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call([&] {
        auto &registry = Store();
        if (registry.frameDepth && registry.frameOwner != std::this_thread::get_id())
            return R::WrongThread;
        const bool lightweight=action>=4;
        const auto operation=lightweight?action-4:action;
        if (operation == 0)
        {
            if (registry.frameDepth == INT_MAX)
                return R::InvalidArgument;
            registry.frameOwner = std::this_thread::get_id();
            ++registry.frameDepth;
        }
        if (operation == 1)
        {
            if (!registry.frameDepth)
                return R::InvalidArgument;
            if (!--registry.frameDepth)
            {
                // 只归还本帧实际碰过的 pin，不在每次短暂加锁时遍历全部模型。
                // Release only touched pins rather than scan the catalog on each short lock.
                for(auto* entry:registry.frameResources){auto asset=entry->asset.lock();entry->frame=false;UpdatePin(*entry,asset);}
                registry.frameResources.clear();
                registry.unlockCounter = (registry.unlockCounter + 1) & INT_MAX;
            }
        }
        if (action == 3)
            registry.unlockCounter = (registry.unlockCounter + 1) & INT_MAX;
        BlueModelCacheStatus status{};
        status.size = sizeof(status);
        status.frameDepth = registry.frameDepth;
        status.unlockCounter = registry.unlockCounter;
        if(!lightweight)for (const auto &entry : registry.resources)
            if (auto asset = entry.second.asset.lock())
            {
                ++status.resources;
                status.bytes += asset->details->Bytes();
            }
        *output = status;
        return R::Ok;
    });
}
R __cdecl ResourceFindDynamic(const char *name, uint32_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        const auto key = Key(name);
        for (auto &entry : Store().resources)
            if (entry.second.dynamic)
                if (auto asset = entry.second.asset.lock())
                    if (key == asset->info.name)
                    {
                        *output = entry.first;
                        return R::Ok;
                    }
        return R::NotReady;
    });
}
const BlueModelQueryAPI queryAPI{sizeof(BlueModelQueryAPI),
                                 1,
                                 DetailedAdd,
                                 ResourceAcquire,
                                 ResourceInfo,
                                 ResourceRead,
                                 ResourceReference,
                                 ResourceLock,
                                 ResourceDynamic,
                                 ResourceFrame,
                                 ResourceFindDynamic};
