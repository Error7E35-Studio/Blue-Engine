// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// PHY 只在 Bridge 解码；交给物理模块的是已检查的通用凸包顶点。
// Decode PHY at the SDK boundary; native physics receives validated generic hulls.
struct CollisionGeometry
{
    BlueSource::StaticProps::DecodedScene decoded;
    std::vector<BlueRigidShape> hulls;
    BlueRigidShape Describe()
    {
        hulls.clear();
        hulls.reserve(decoded.hulls.size());
        for (const auto &hull : decoded.hulls)
        {
            BlueRigidShape child{};
            child.size = sizeof(child);
            child.kind = BlueRigidHull;
            child.vertices = decoded.vertices[hull.firstVertex].position;
            child.vertexCount = hull.vertexCount;
            hulls.push_back(child);
        }
        BlueRigidShape shape{};
        shape.size = sizeof(shape);
        shape.kind = BlueRigidCompound;
        shape.children = hulls.data();
        shape.childCount = uint32_t(hulls.size());
        return shape;
    }
};

#include "SourceVehicleParameters.inl"
class PhysicsKeyParser final : public IVPhysicsKeyParser
{
    KeyValues *root = nullptr;
    KeyValues *current = nullptr;
    static void Copy(char *output, size_t capacity, const char *value)
    {
        std::snprintf(output, capacity, "%s", value ? value : "");
    }
    static void Floats(const char *text, float *output, int count)
    {
        if (!text)
            throw std::invalid_argument("Missing physics vector");
        for (int i = 0; i < count; ++i)
        {
            char *end = nullptr;
            output[i] = std::strtof(text, &end);
            if (end == text || !std::isfinite(output[i]))
                throw std::runtime_error("Invalid physics vector");
            text = end;
        }
    }
    template <class Function> void Parse(void *output, IVPhysicsKeyHandler *handler, Function function)
    {
        if (!current || !output)
            throw std::invalid_argument("Invalid physics parse target");
        if (handler)
            handler->SetDefaults(output);
        for (auto *key = current->GetFirstSubKey(); key; key = key->GetNextKey())
            if (!function(Lower(key->GetName()), key) && handler)
                handler->ParseKeyValue(output, key->GetName(), key->GetString());
        current = current->GetNextKey();
    }

  public:
    explicit PhysicsKeyParser(const char *text)
    {
        if (!text)
            throw std::invalid_argument("Missing physics description");
        root = new KeyValues("physics");
        if (!root->LoadFromBuffer("physics-description", text))
        {
            root->deleteThis();
            root = nullptr;
            throw std::runtime_error("Invalid PHY KeyValues");
        }
        current = *text ? root : nullptr;
    }
    ~PhysicsKeyParser() override
    {
        if (root)
            root->deleteThis();
    }
    const char *GetCurrentBlockName() override
    {
        return current ? current->GetName() : nullptr;
    }
    bool Finished() override
    {
        return !current;
    }
    void SkipBlock() override
    {
        if (current)
            current = current->GetNextKey();
    }
    void ParseSolid(solid_t *solid, IVPhysicsKeyHandler *handler) override
    {
        if (!solid)
            throw std::invalid_argument("Missing solid");
        if (!handler)
            std::memset(solid, 0, sizeof(*solid));
        Parse(solid, handler, [&](const std::string &name, KeyValues *key) {
            if (name == "index")
                solid->index = key->GetInt();
            else if (name == "name")
                Copy(solid->name, sizeof(solid->name), key->GetString());
            else if (name == "parent")
                Copy(solid->parent, sizeof(solid->parent), key->GetString());
            else if (name == "surfaceprop")
                Copy(solid->surfaceprop, sizeof(solid->surfaceprop), key->GetString());
            else if (name == "mass")
                solid->params.mass = key->GetFloat();
            else if (name == "damping")
                solid->params.damping = key->GetFloat();
            else if (name == "rotdamping")
                solid->params.rotdamping = key->GetFloat();
            else if (name == "drag")
                solid->params.dragCoefficient = key->GetFloat();
            else if (name == "inertia")
                solid->params.inertia = key->GetFloat();
            else if (name == "rotinertialimit")
                solid->params.rotInertiaLimit = key->GetFloat();
            else if (name == "volume")
                solid->params.volume = key->GetFloat();
            else if (name == "masscenteroverride")
            {
                Floats(key->GetString(), solid->massCenterOverride.Base(), 3);
                solid->params.massCenterOverride = &solid->massCenterOverride;
            }
            else
                return false;
            return true;
        });
    }
    void ParseFluid(fluid_t *fluid, IVPhysicsKeyHandler *handler) override
    {
        if (!fluid)
            throw std::invalid_argument("Missing fluid");
        std::memset(fluid, 0, sizeof(*fluid));
        Copy(fluid->surfaceprop, sizeof(fluid->surfaceprop), "water");
        Parse(fluid, handler, [&](const std::string &name, KeyValues *key) {
            if (name == "index")
                fluid->index = key->GetInt();
            else if (name == "surfaceprop")
                Copy(fluid->surfaceprop, sizeof(fluid->surfaceprop), key->GetString());
            else if (name == "surfaceplane")
                Floats(key->GetString(), fluid->params.surfacePlane.Base(), 4);
            else if (name == "currentvelocity")
                Floats(key->GetString(), fluid->params.currentVelocity.Base(), 3);
            else if (name == "contents")
                fluid->params.contents = key->GetInt();
            else if (name == "damping")
                fluid->params.damping = key->GetFloat();
            else if (name == "torquefactor")
                fluid->params.torqueFactor = key->GetFloat();
            else if (name == "viscosityfactor")
                fluid->params.viscosityFactor = key->GetFloat();
            else
                return false;
            return true;
        });
    }
    void ParseSurfaceTable(int *table, IVPhysicsKeyHandler *handler) override
    {
        Parse(table, handler, [&](const std::string &, KeyValues *key) {
            int index = key->GetInt();
            if (index < 0 || index >= 128)
                throw std::runtime_error("PHY material index exceeds 128");
            int32_t surface = 0;
            Need(API().FindSurface(key->GetName(), &surface), "Resolve world contact material");
            table[index] = int(surface);
            return true;
        });
    }
    void ParseCustom(void *output, IVPhysicsKeyHandler *handler) override
    {
        Parse(output, handler, [](const std::string &, KeyValues *) { return false; });
    }
    void ParseRagdollConstraint(constraint_ragdollparams_t *output, IVPhysicsKeyHandler *handler) override
    {
        if (!output) throw std::invalid_argument("Missing ragdoll constraint");
        if (!handler) { std::memset(output, 0, sizeof(*output)); output->parentIndex = output->childIndex = -1; }
        Parse(output, handler, [&](const std::string &name, KeyValues *key) {
            output->useClockwiseRotations = true;
            if (name == "parent") output->parentIndex = key->GetInt();
            else if (name == "child") output->childIndex = key->GetInt();
            else {
                const int axis = name.empty() ? -1 : name[0] == 'x' ? 0 : name[0] == 'y' ? 1 : name[0] == 'z' ? 2 : -1;
                if (axis < 0) return false;
                const auto property = name.substr(1);
                if (property == "min") output->axes[axis].minRotation = key->GetFloat();
                else if (property == "max") output->axes[axis].maxRotation = key->GetFloat();
                else if (property == "friction") { output->axes[axis].torque = key->GetFloat(); output->axes[axis].angularVelocity = 0; }
                else return false;
            }
            return true;
        });
    }
    void ParseVehicle(vehicleparams_t *output, IVPhysicsKeyHandler *handler) override
    {
        if (!output || !current)
            throw std::invalid_argument("Missing vehicle description");
        if (handler)
            handler->SetDefaults(output);
        else
            std::memset(output, 0, sizeof(*output));
        VehicleParameters::Parse(current, *output, handler);
        current = current->GetNextKey();
    }
};
