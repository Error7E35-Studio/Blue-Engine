// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 由 BlueModelAssetService.cpp 的内部命名空间包含，不作为独立 cpp 编译。
// Included inside BlueModelAssetService.cpp's private namespace only.
struct ModelDetails
{
    uint32_t kind = 0, frames = 0, width = 0, height = 0, contents = 0, flags = 0, resource = 0;
    float illumination[3]{};
    std::string text;
    std::vector<BlueModelPlane> planes;
    std::vector<uint16_t> autoplay;
    std::vector<uint8_t> adapter, vertex, stream;
    explicit ModelDetails(const BlueModelDetails &input)
    {
        Need(input.size == sizeof(input) && input.kind >= BLUE_MODEL_MESH &&
             input.kind <= BLUE_MODEL_BILLBOARD);
        Need(input.frames > 0 && input.frames <= 1048576 && input.width <= 65536 && input.height <= 65536);
        Need(!(input.flags & ~uint32_t(63)));
        Finite(input.illumination, 3);
        kind = input.kind;
        frames = input.frames;
        width = input.width;
        height = input.height;
        contents = input.collisionBits;
        flags = input.flags;
        std::copy(input.illumination, input.illumination + 3, illumination);
        if (input.text)
        {
            size_t length = 0;
            while (length <= 16u * 1024u * 1024u && input.text[length])
                ++length;
            Need(length <= 16u * 1024u * 1024u);
            text.assign(input.text, length);
        }
        planes = Copy(input.planes, input.planeCount, 1048576);
        autoplay = Copy(input.autoplay, input.autoplayCount, 65535);
        adapter = Copy(input.adapterImage, input.adapterBytes, 256u * 1024u * 1024u);
        vertex = Copy(input.vertexImage, input.vertexBytes, 256u * 1024u * 1024u);
        stream = Copy(input.streamImage, input.streamBytes, 256u * 1024u * 1024u);
        for (const auto &plane : planes)
        {
            Finite(plane.normal, 3);
            Finite(plane.origin, 3);
            Need(std::isfinite(plane.distance));
            double length = 0;
            for (float n : plane.normal)
                length += double(n) * n;
            Need(std::abs(length - 1) < .01);
        }
        Need(Bytes() <= 512ull * 1024 * 1024);
    }
    uint64_t Bytes() const
    {
        return text.size() + 1 + planes.size() * sizeof(BlueModelPlane) + autoplay.size() * 2 +
               adapter.size() + vertex.size() + stream.size();
    }
};
