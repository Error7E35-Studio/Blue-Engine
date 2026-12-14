// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueStaticPropAPI.h"
#include "BlueWorldServicesInternal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    using Result = BlueEntityResult;
    constexpr double kEpsilon = 1e-7;
    constexpr uint32_t kMaximumProps = 65534;
    constexpr uint32_t kMaximumVertices = 4u * 1024u * 1024u;
    constexpr uint32_t kMaximumIndices = 12u * 1024u * 1024u;

    struct InvalidData {};

    // 几何计算使用 double，公共边界仍使用固定布局的 float 数据。
    // Use doubles internally; the public ABI remains fixed-layout float data.
    struct Vec
    {
        double x = 0;
        double y = 0;
        double z = 0;
        Vec operator+(const Vec& b) const { return {x + b.x, y + b.y, z + b.z}; }
        Vec operator-(const Vec& b) const { return {x - b.x, y - b.y, z - b.z}; }
        Vec operator*(double scale) const { return {x * scale, y * scale, z * scale}; }
    };

    double Dot(const Vec& a, const Vec& b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
    Vec Cross(const Vec& a, const Vec& b)
    {
        return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
    }

    Vec ReadVector(const float* value)
    {
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(value[axis])) throw InvalidData{};
        return {value[0], value[1], value[2]};
    }

    Vec Transform(const BlueStaticProp& prop, const Vec& local)
    {
        const float* m = prop.localToWorld;
        return {
            m[0]*local.x + m[1]*local.y + m[2]*local.z + m[3],
            m[4]*local.x + m[5]*local.y + m[6]*local.z + m[7],
            m[8]*local.x + m[9]*local.y + m[10]*local.z + m[11]
        };
    }

    void AddAxis(std::vector<Vec>& axes, Vec axis)
    {
        const double lengthSquared = Dot(axis, axis);
        if (lengthSquared < 1e-16) return;
        axis = axis * (1.0 / std::sqrt(lengthSquared));
        for (const Vec& existing : axes)
            if (std::abs(Dot(existing, axis)) > 1.0 - 1e-8) return;
        axes.push_back(axis);
    }

    struct Projection
    {
        Vec axis;
        double minimum = 0;
        double maximum = 0;
    };

    struct Convex
    {
        std::vector<Projection> projections;
    };

    struct Prop
    {
        BlueStaticProp info{};
        Vec boxCenter;
        std::array<Vec, 3> boxAxes;
        std::vector<Convex> hulls;
    };

    struct SceneData
    {
        std::vector<Prop> props;
        std::vector<BlueStaticVertex> collisionVertices;
        std::vector<uint32_t> collisionIndices;
        uint32_t hullCount = 0;
        bool physicsReady = false;
    };

    struct Scene
    {
        std::thread::id owner = std::this_thread::get_id();
        SceneData data;
    };

    struct Registry
    {
        std::mutex mutex;
        uint64_t next = 1;
        std::map<BlueStaticScene, std::shared_ptr<Scene>> scenes;
    };

    Registry& Store() { static Registry registry; return registry; }

    template<class Function>
    Result WithScene(BlueStaticScene handle, Function&& function)
    {
        try
        {
            std::shared_ptr<Scene> scene;
            {
                auto& registry = Store();
                std::lock_guard<std::mutex> lock(registry.mutex);
                const auto found = registry.scenes.find(handle);
                if (found == registry.scenes.end()) return Result::InvalidHandle;
                scene = found->second;
            }
            if (scene->owner != std::this_thread::get_id()) return Result::WrongThread;
            return function(*scene);
        }
        catch (const InvalidData&) { return Result::InvalidArgument; }
        catch (const std::bad_alloc&) { return Result::AllocationFailed; }
        catch (...) { return Result::InternalError; }
    }

    void CheckRange(uint32_t first, uint32_t count, uint32_t total)
    {
        if (first > total || count > total - first) throw InvalidData{};
    }

    // 为每个凸体建立完整 SAT 轴：面法线、盒体轴和边叉积轴。
    // Face planes alone are insufficient for an exact swept AABB/convex test.
    Convex BuildConvex(
        const BlueStaticSceneDefinition& input,
        const BlueStaticHull& hull,
        const BlueStaticProp& prop,
        SceneData& output)
    {
        CheckRange(hull.firstVertex, hull.vertexCount, input.vertexCount);
        CheckRange(hull.firstIndex, hull.indexCount, input.indexCount);
        if (hull.vertexCount < 4 || hull.vertexCount > 8192 ||
            hull.indexCount < 12 || hull.indexCount > 49152 || hull.indexCount % 3)
        {
            throw InvalidData{};
        }

        std::vector<Vec> points;
        Vec centroid;
        for (uint32_t index = 0; index < hull.vertexCount; ++index)
        {
            const Vec point = Transform(prop, ReadVector(input.vertices[hull.firstVertex + index].position));
            constexpr double maximumFloat = (std::numeric_limits<float>::max)();
            if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z) ||
                std::abs(point.x) > maximumFloat || std::abs(point.y) > maximumFloat ||
                std::abs(point.z) > maximumFloat)
                throw InvalidData{};
            points.push_back(point);
            centroid = centroid + point;
        }
        centroid = centroid * (1.0 / hull.vertexCount);

        std::vector<Vec> axes{{1,0,0}, {0,1,0}, {0,0,1}};
        std::vector<std::array<uint32_t, 3>> triangles;
        double volumeTimesSix = 0;
        for (uint32_t index = 0; index < hull.indexCount; index += 3)
        {
            std::array<uint32_t, 3> triangle{};
            for (int corner = 0; corner < 3; ++corner)
            {
                const uint32_t vertex = input.indices[hull.firstIndex + index + corner];
                if (vertex < hull.firstVertex || vertex - hull.firstVertex >= hull.vertexCount)
                    throw InvalidData{};
                triangle[corner] = vertex - hull.firstVertex;
            }

            const Vec a = points[triangle[0]];
            const Vec b = points[triangle[1]];
            const Vec c = points[triangle[2]];
            Vec normal = Cross(b - a, c - a);
            const double lengthSquared = Dot(normal, normal);
            if (lengthSquared < 1e-16) continue;
            if (Dot(normal, a - centroid) < 0)
            {
                std::swap(triangle[1], triangle[2]);
                normal = normal * -1;
            }

            // 不接受把非凸网格伪装成凸体；.phy 解码器应逐个提交凸分块。
            // Validate convex faces before publishing any geometry.
            const double length = std::sqrt(lengthSquared);
            for (const Vec& point : points)
                if (Dot(normal, point - a) > length * 0.002) throw InvalidData{};

            AddAxis(axes, normal);
            volumeTimesSix += std::abs(Dot(normal, a - centroid));
            for (int edge = 0; edge < 3; ++edge)
            {
                const Vec direction = points[triangle[(edge + 1) % 3]] - points[triangle[edge]];
                AddAxis(axes, Cross(direction, {1,0,0}));
                AddAxis(axes, Cross(direction, {0,1,0}));
                AddAxis(axes, Cross(direction, {0,0,1}));
            }
            triangles.push_back(triangle);
        }
        // 共面三角形没有实体体积，不能作为静态凸体发布。
        // A coplanar triangle set is not a solid convex collision shape.
        if (triangles.size() < 4 || volumeTimesSix < 1e-10) throw InvalidData{};

        Convex convex;
        for (const Vec& axis : axes)
        {
            Projection projection{axis, Dot(points.front(), axis), Dot(points.front(), axis)};
            for (const Vec& point : points)
            {
                const double value = Dot(point, axis);
                projection.minimum = (std::min)(projection.minimum, value);
                projection.maximum = (std::max)(projection.maximum, value);
            }
            convex.projections.push_back(projection);
        }

        if (points.size() > kMaximumVertices - output.collisionVertices.size() ||
            triangles.size() * 3 > kMaximumIndices - output.collisionIndices.size())
        {
            throw InvalidData{};
        }
        const uint32_t base = static_cast<uint32_t>(output.collisionVertices.size());
        for (const Vec& point : points)
            output.collisionVertices.push_back({{float(point.x), float(point.y), float(point.z)}});
        for (const auto& triangle : triangles)
            for (uint32_t vertex : triangle) output.collisionIndices.push_back(base + vertex);

        return convex;
    }

    SceneData BuildScene(const BlueStaticSceneDefinition& input)
    {
        if (input.propCount > kMaximumProps || input.vertexCount > kMaximumVertices ||
            input.indexCount > kMaximumIndices || input.hullCount > 65536 ||
            (input.propCount && !input.props) || (input.hullCount && !input.hulls) ||
            (input.vertexCount && !input.vertices) || (input.indexCount && !input.indices))
        {
            throw InvalidData{};
        }

        SceneData output;
        for (uint32_t index = 0; index < input.propCount; ++index)
        {
            Prop prop;
            prop.info = input.props[index];
            if (prop.info.size != sizeof(BlueStaticProp)) throw InvalidData{};
            CheckRange(prop.info.firstHull, prop.info.hullCount, input.hullCount);
            // Core 的候选包围盒也覆盖实际凸体，不依赖适配器先修正边界。
            // Native broad-phase bounds must enclose every imported hull point.
            ReadVector(prop.info.localMins);
            ReadVector(prop.info.localMaxs);
            for (int axis = 0; axis < 3; ++axis)
                if (prop.info.localMins[axis] > prop.info.localMaxs[axis]) throw InvalidData{};
            for (uint32_t hullIndex = 0; hullIndex < prop.info.hullCount; ++hullIndex)
            {
                const auto& hull = input.hulls[prop.info.firstHull + hullIndex];
                CheckRange(hull.firstVertex, hull.vertexCount, input.vertexCount);
                for (uint32_t vertexIndex = 0; vertexIndex < hull.vertexCount; ++vertexIndex)
                {
                    const auto& vertex = input.vertices[hull.firstVertex + vertexIndex];
                    ReadVector(vertex.position);
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        prop.info.localMins[axis] = (std::min)(prop.info.localMins[axis], vertex.position[axis]);
                        prop.info.localMaxs[axis] = (std::max)(prop.info.localMaxs[axis], vertex.position[axis]);
                    }
                }
            }
            const Vec minimum = ReadVector(prop.info.localMins);
            const Vec maximum = ReadVector(prop.info.localMaxs);
            if (minimum.x > maximum.x || minimum.y > maximum.y || minimum.z > maximum.z)
                throw InvalidData{};
            for (float value : prop.info.localToWorld) if (!std::isfinite(value)) throw InvalidData{};
            for (float value : prop.info.angles) if (!std::isfinite(value)) throw InvalidData{};

            const Vec half = (maximum - minimum) * 0.5;
            const float* m = prop.info.localToWorld;
            prop.boxCenter = Transform(prop.info, (minimum + maximum) * 0.5);
            prop.boxAxes = {{{m[0]*half.x,m[4]*half.x,m[8]*half.x},
                {m[1]*half.y,m[5]*half.y,m[9]*half.y},
                {m[2]*half.z,m[6]*half.z,m[10]*half.z}}};

            for (uint32_t hull = 0; hull < prop.info.hullCount; ++hull)
            {
                prop.hulls.push_back(BuildConvex(input, input.hulls[prop.info.firstHull + hull], prop.info, output));
                ++output.hullCount;
            }
            output.props.push_back(std::move(prop));
        }
        return output;
    }

    bool BoxesOverlap(const Prop& prop, const BlueStaticBoxQuery& query)
    {
        const Vec center = ReadVector(query.center);
        const std::array<Vec, 3> boxAxes{
            ReadVector(query.halfAxes), ReadVector(query.halfAxes + 3), ReadVector(query.halfAxes + 6)};
        std::vector<Vec> axes;
        for (int axis = 0; axis < 3; ++axis)
        {
            AddAxis(axes, Cross(prop.boxAxes[(axis+1)%3], prop.boxAxes[(axis+2)%3]));
            AddAxis(axes, Cross(boxAxes[(axis+1)%3], boxAxes[(axis+2)%3]));
            AddAxis(axes, prop.boxAxes[axis]);
            AddAxis(axes, boxAxes[axis]);
            for (const Vec& other : boxAxes) AddAxis(axes, Cross(prop.boxAxes[axis], other));
        }
        if (axes.empty()) axes = {{1,0,0},{0,1,0},{0,0,1}};
        for (const Vec& axis : axes)
        {
            double radius = 0;
            for (const Vec& half : prop.boxAxes) radius += std::abs(Dot(half, axis));
            for (const Vec& half : boxAxes) radius += std::abs(Dot(half, axis));
            if (std::abs(Dot(center - prop.boxCenter, axis)) > radius + kEpsilon) return false;
        }
        return true;
    }

    struct Interval
    {
        double enter = 0;
        double leave = 1;
        bool startInside = true;
        Vec normal;
        double plane = 0;
    };

    bool CastConvex(const Convex& convex, const Vec& start, const Vec& delta,
        const Vec& extents, Interval& interval)
    {
        for (const Projection& projection : convex.projections)
        {
            const Vec& axis = projection.axis;
            const double radius = std::abs(axis.x)*extents.x + std::abs(axis.y)*extents.y + std::abs(axis.z)*extents.z;
            const double low = projection.minimum - radius;
            const double high = projection.maximum + radius;
            const double position = Dot(start, axis);
            const double velocity = Dot(delta, axis);
            if (position <= low + kEpsilon || position >= high - kEpsilon)
                interval.startInside = false;
            if (std::abs(velocity) < 1e-15)
            {
                if (position < low - kEpsilon || position > high + kEpsilon) return false;
                continue;
            }
            double enter = (low - position) / velocity;
            double leave = (high - position) / velocity;
            Vec normal = axis * -1;
            double plane = -projection.minimum;
            if (enter > leave)
            {
                std::swap(enter, leave);
                normal = axis;
                plane = projection.maximum;
            }
            if (enter > interval.enter ||
                (std::abs(enter - interval.enter) < kEpsilon && Dot(interval.normal, interval.normal) == 0))
            {
                interval.enter = enter;
                interval.normal = normal;
                interval.plane = plane;
            }
            interval.leave = (std::min)(interval.leave, leave);
            if (interval.enter > interval.leave + kEpsilon) return false;
        }
        // 从接触面向外移动没有进入实体；不能在 t=0 把玩家重新挡住。
        // Touching a surface while departing must not become a zero-time block.
        if (!interval.startInside && interval.leave <= 0) return false;
        return interval.leave >= 0 && interval.enter <= 1;
    }

    Result __cdecl Create(BlueStaticScene* output)
    {
        if (!output) return Result::InvalidArgument;
        *output = 0;
        try
        {
            auto scene = std::make_shared<Scene>();
            auto& registry = Store();
            std::lock_guard<std::mutex> lock(registry.mutex);
            if (!registry.next) return Result::InternalError;
            const auto id = registry.next;
            registry.scenes.emplace(id, std::move(scene));
            ++registry.next;
            *output = id;
            return Result::Ok;
        }
        catch (...) { return Result::AllocationFailed; }
    }

    Result __cdecl Destroy(BlueStaticScene scene)
    {
        const auto result = WithScene(scene, [](Scene&) { return Result::Ok; });
        if (result != Result::Ok) return result;
        auto& registry = Store();
        std::lock_guard<std::mutex> lock(registry.mutex);
        registry.scenes.erase(scene);
        return Result::Ok;
    }

    Result __cdecl Import(BlueStaticScene scene, const BlueStaticSceneDefinition* input)
    {
        if (!input || input->size != sizeof(*input)) return Result::InvalidArgument;
        return WithScene(scene, [&](Scene& value)
        {
            // 全部校验和构建成功后再替换，失败保留原场景。
            // Build before commit so a failed import preserves the previous scene.
            SceneData pending = BuildScene(*input);
            value.data = std::move(pending);
            return Result::Ok;
        });
    }

    Result __cdecl Status(BlueStaticScene scene, BlueStaticSceneStatus* output)
    {
        if (!output || output->size != sizeof(*output)) return Result::InvalidArgument;
        return WithScene(scene, [&](Scene& value)
        {
            const auto& data = value.data;
            *output = {sizeof(*output), uint32_t(data.props.size()), data.hullCount,
                uint32_t(data.collisionVertices.size()), uint32_t(data.collisionIndices.size()), data.physicsReady ? 1u : 0u};
            return Result::Ok;
        });
    }

    Result __cdecl ReadProp(BlueStaticScene scene, uint32_t index, BlueStaticProp* output)
    {
        if (!output || output->size != sizeof(*output)) return Result::InvalidArgument;
        return WithScene(scene, [&](Scene& value)
        {
            if (index >= value.data.props.size()) return Result::InvalidArgument;
            *output = value.data.props[index].info;
            return Result::Ok;
        });
    }

    Result __cdecl QueryBox(BlueStaticScene scene, const BlueStaticBoxQuery* query,
        uint32_t* output, uint32_t capacity, uint32_t* count)
    {
        if (!query || query->size != sizeof(*query) || !count || (!output && capacity))
            return Result::InvalidArgument;
        return WithScene(scene, [&](Scene& value)
        {
            ReadVector(query->center);
            for (int axis = 0; axis < 3; ++axis) ReadVector(query->halfAxes + axis*3);
            std::vector<uint32_t> matches;
            for (uint32_t index = 0; index < value.data.props.size(); ++index)
                if (BoxesOverlap(value.data.props[index], *query)) matches.push_back(index);
            *count = static_cast<uint32_t>(matches.size());
            if (capacity < *count) return Result::BufferTooSmall;
            if (*count) std::memcpy(output, matches.data(), *count * sizeof(uint32_t));
            return Result::Ok;
        });
    }

    Result __cdecl Cast(BlueStaticScene scene, const BlueStaticCast* query, BlueStaticHit* output)
    {
        if (!query || query->size != sizeof(*query) || !output || output->size != sizeof(*output))
            return Result::InvalidArgument;
        return WithScene(scene, [&](Scene& value)
        {
            if (query->propIndex >= value.data.props.size()) return Result::InvalidArgument;
            const Vec start = ReadVector(query->start);
            const Vec end = ReadVector(query->end);
            const Vec extents = ReadVector(query->halfExtents);
            if (extents.x < 0 || extents.y < 0 || extents.z < 0) return Result::InvalidArgument;
            BlueStaticHit hit{};
            hit.size = sizeof(hit);
            hit.fraction = 1;
            const Prop& prop = value.data.props[query->propIndex];
            std::vector<Interval> intervals;
            if (prop.info.collisionBits & query->collisionMask)
                for (const Convex& hull : prop.hulls)
                {
                    Interval interval;
                    if (CastConvex(hull, start, end-start, extents, interval)) intervals.push_back(interval);
                }
            if (!intervals.empty())
            {
                std::sort(intervals.begin(), intervals.end(), [](const Interval& a, const Interval& b) { return a.enter < b.enter; });
                hit.hit = 1;
                bool startInside = false;
                for (const auto& interval : intervals) startInside = startInside || interval.startInside;
                if (startInside)
                {
                    hit.flags = BLUE_STATIC_START_SOLID;
                    double covered = 0;
                    for (const auto& interval : intervals)
                    {
                        if (interval.enter > covered + kEpsilon) break;
                        covered = (std::max)(covered, interval.leave);
                    }
                    hit.exitFraction = float((std::clamp)(covered, 0.0, 1.0));
                    if (covered >= 1-kEpsilon) { hit.flags |= BLUE_STATIC_ALL_SOLID; hit.fraction = 0; }
                }
                else
                {
                    const auto& first = intervals.front();
                    hit.fraction = float((std::clamp)(first.enter, 0.0, 1.0));
                    hit.flags = Dot(first.normal, first.normal) > 0 ? BLUE_STATIC_HAS_NORMAL : 0;
                    hit.normal[0] = float(first.normal.x);
                    hit.normal[1] = float(first.normal.y);
                    hit.normal[2] = float(first.normal.z);
                    hit.planeDistance = float(first.plane);
                }
            }
            *output = hit;
            return Result::Ok;
        });
    }

    Result __cdecl ReadCollision(BlueStaticScene scene, BlueStaticVertex* vertices, uint32_t vertexCapacity,
        uint32_t* indices, uint32_t indexCapacity, uint32_t* vertexCount, uint32_t* indexCount)
    {
        if (!vertexCount || !indexCount || (!vertices && vertexCapacity) || (!indices && indexCapacity))
            return Result::InvalidArgument;
        return WithScene(scene, [&](Scene& value)
        {
            const auto& data = value.data;
            *vertexCount = uint32_t(data.collisionVertices.size());
            *indexCount = uint32_t(data.collisionIndices.size());
            if (vertexCapacity < *vertexCount || indexCapacity < *indexCount) return Result::BufferTooSmall;
            if (*vertexCount) std::memcpy(vertices, data.collisionVertices.data(), *vertexCount*sizeof(BlueStaticVertex));
            if (*indexCount) std::memcpy(indices, data.collisionIndices.data(), *indexCount*sizeof(uint32_t));
            return Result::Ok;
        });
    }

    Result __cdecl SetPhysicsReady(BlueStaticScene scene, uint32_t ready)
    {
        if (ready > 1) return Result::InvalidArgument;
        return WithScene(scene, [&](Scene& value) { value.data.physicsReady = ready != 0; return Result::Ok; });
    }

    Result __cdecl Clear(BlueStaticScene scene)
    {
        return WithScene(scene, [](Scene& value) { value.data = SceneData{}; return Result::Ok; });
    }

    const BlueStaticPropAPI g_api{
        sizeof(BlueStaticPropAPI), 1, Create, Destroy, Import, Status, ReadProp,
        QueryBox, Cast, ReadCollision, SetPhysicsReady, Clear
    };
}

BLUE_WORLD_SERVICE_EXPORT const BlueStaticPropAPI* __cdecl
BlueEngine_GetStaticPropAPI(uint32_t version, uint32_t size)
{
    return version == g_api.version && size == g_api.size ? &g_api : nullptr;
}

void BlueResetStaticProps()
{
    auto& registry = Store();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.scenes.clear();
}
