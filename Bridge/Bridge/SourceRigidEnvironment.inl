// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 环境只转换 SDK 数据和回调；每个环境对应真实 Jolt PhysicsSystem。
// Each SDK environment maps to a real Jolt PhysicsSystem through the Blue ABI.
namespace RigidPhysics
{
BlueRigidShape Describe(const CPhysCollide *shape);
class ContactData final : public IPhysicsCollisionData
{
  public:
    BlueRigidContact value{};
    void GetSurfaceNormal(Vector &out) override
    {
        out = Source(value.normal);
    }
    void GetContactPoint(Vector &out) override
    {
        out = Source(value.position);
    }
    void GetContactSpeed(Vector &out) override
    {
        out = -Source(value.relativeVelocity);
    }
};
class Fluid final : public IPhysicsFluidController
{
  public:
    Object *object = nullptr;
    fluidparams_t params{};
    float density = 1000;
    void *data = nullptr;
    std::set<Object *> submerged;
    void SetGameData(void *value) override
    {
        data = value;
    }
    void *GetGameData() const override
    {
        return data;
    }
    void GetSurfacePlane(Vector *normal, float *distance) const override
    {
        if (normal)
            normal->Init(params.surfacePlane.x, params.surfacePlane.y, params.surfacePlane.z);
        if (distance)
            *distance = params.surfacePlane.w;
    }
    float GetDensity() const override
    {
        return density;
    }
    int GetContents() const override
    {
        return params.contents;
    }
    void WakeAllSleepingObjects() override
    {
        for (auto *body : submerged)
            body->Wake();
    }
};
class Motion final : public IPhysicsMotionController
{
  public:
    IMotionEvent *handler = nullptr;
    std::vector<Object *> attached;
    priority_t priority = MEDIUM_PRIORITY;
    void SetEventHandler(IMotionEvent *value) override
    {
        handler = value;
    }
    void AttachObject(IPhysicsObject *value, bool unique) override
    {
        auto *object = dynamic_cast<Object *>(value);
        if (!object || object->IsStatic())
            throw std::invalid_argument("Motion controller requires a movable local object");
        if (!unique || std::find(attached.begin(), attached.end(), object) == attached.end())
            attached.push_back(object);
    }
    void DetachObject(IPhysicsObject *value) override
    {
        attached.erase(std::remove(attached.begin(), attached.end(), value), attached.end());
    }
    int CountObjects() override
    {
        return int(attached.size());
    }
    void GetObjects(IPhysicsObject **output) override
    {
        std::copy(attached.begin(), attached.end(), output);
    }
    void ClearObjects() override
    {
        attached.clear();
    }
    void WakeObjects() override
    {
        for (auto *object : attached)
            object->Wake();
    }
    void SetPriority(priority_t value) override
    {
        priority = value;
    }
    void Step(float seconds)
    {
        if (!handler || seconds <= 0)
            return;
        for (auto *object : attached)
        {
            Vector linear(0, 0, 0), angular(0, 0, 0);
            const auto kind = handler->Simulate(this, object, seconds, linear, angular);
            if (kind == IMotionEvent::SIM_NOTHING)
                continue;
            const bool local =
                kind == IMotionEvent::SIM_LOCAL_ACCELERATION || kind == IMotionEvent::SIM_LOCAL_FORCE;
            const bool acceleration =
                kind == IMotionEvent::SIM_LOCAL_ACCELERATION || kind == IMotionEvent::SIM_GLOBAL_ACCELERATION;
            if (local)
            {
                Vector world;
                object->LocalToWorldVector(&world, linear);
                linear = world;
                object->LocalToWorldVector(&world, angular);
                angular = world;
            }
            if (acceleration)
            {
                linear *= object->GetMass();
                Vector localAngular;
                object->WorldToLocalVector(&localAngular, angular);
                const auto inertia = object->GetInertia();
                for (int i = 0; i < 3; ++i)
                    localAngular[i] *= inertia[i];
                object->LocalToWorldVector(&angular, localAngular);
            }
            object->ApplyForceCenter(linear * seconds);
            object->ApplyTorqueCenter(angular * seconds);
        }
    }
};
#include "SourceRigidVehicle.inl"
#include "SourceRigidConstraints.inl"
class Environment final : public IPhysicsEnvironment
{
  public:
    BlueRigidEnvironment native = nullptr;
    std::map<Object *, std::unique_ptr<Object>> objects;
    std::map<uint64_t,Object*> objectsByHandle;
    mutable std::vector<const IPhysicsObject *> list;
    std::set<Object *> deleting;
    std::map<Fluid *, std::unique_ptr<Fluid>> fluids;
    std::map<Motion *, std::unique_ptr<Motion>> motions;
    std::map<Player *, std::unique_ptr<Player>> players;
    std::map<Shadow *, std::unique_ptr<Shadow>> shadows;
    std::map<Vehicle *, std::unique_ptr<Vehicle>> vehicles;
    std::map<ConstraintGroup *, std::unique_ptr<ConstraintGroup>> groups;
    std::map<Constraint *, std::unique_ptr<Constraint>> constraints;
    Vector gravity{0, 0, -600};
    float air = 1.2f, timestep = .015f, time = 0;
    bool simulating = false, deleteQueue = false, quick = false, constraintNotify = false;
    CreateInterfaceFn debugFactory = nullptr;
    IPhysicsCollisionSolver *solver = nullptr;
    IPhysicsCollisionEvent *collisions = nullptr;
    IPhysicsObjectEvent *events = nullptr;
    IPhysicsConstraintEvent *constraintEvents = nullptr;
    physics_performanceparams_t performance{};
    physics_stats_t stats{};
    Environment()
    {
        Need(Native().Create(nullptr, &native), "Create native Jolt environment");
        performance.Defaults();
        Need(Native().Filter(native, Filter, this), "Install native collision filter");
    }
    ~Environment()
    {
        constraints.clear();
        groups.clear();
        players.clear();
        shadows.clear();
        vehicles.clear();
        motions.clear();
        fluids.clear();
        objects.clear();
        if (native)
            Native().Destroy(native);
    }
    static uint32_t __cdecl Filter(void *context, uint64_t first, uint64_t second)
    {
        auto &environment = *static_cast<Environment *>(context);
        auto *a = environment.Find(first);
        auto *b = environment.Find(second);
        if (!a || !b)
            return 0;
        if (a->fluid || b->fluid)
            return 1;
        return environment.solver ? environment.solver->ShouldCollide(a, b, a->gameData, b->gameData) : 1;
    }
    Object *Find(uint64_t id) const
    {
        const auto found=objectsByHandle.find(id);
        return found==objectsByHandle.end()?nullptr:found->second;
    }
    void Release(Object *object)
    {
        for (auto &entry : shadows)
            if (entry.first->body == object)
                entry.first->Detach();
        for(auto& entry:players)
        {
            if(entry.first->body==object)entry.first->SetObject(nullptr);
            if(entry.first->ground==object)entry.first->ground=nullptr;
        }
        // Source 会先删除底盘，再析构持有控制器的游戏实体。控制器外壳须能晚于底盘释放。
        // Source may destroy a chassis before its owning controller; detach native constraints first.
        for (auto &entry : vehicles)
            if (entry.first->body == object)
            {
                Need(Native().VehicleDestroy(native, entry.first->handle),
                     "Detach destroyed vehicle chassis");
                entry.first->handle = 0;
                entry.first->body = nullptr;
            }
        for (auto &entry : motions)
            entry.first->DetachObject(object);
        for (auto &entry : fluids)
            entry.first->submerged.erase(object);
        objectsByHandle.erase(object->handle);
        objects.erase(object);
    }
    void FluidContacts(const std::vector<BlueRigidContact> &contacts, float seconds)
    {
        for (auto &entry : fluids)
        {
            auto &fluid = *entry.second;
            std::set<Object *> submerged;
            for (const auto &contact : contacts)
            {
                auto *a = Find(contact.first);
                auto *b = Find(contact.second);
                Object *body = a == fluid.object ? b : b == fluid.object ? a : nullptr;
                if (body && !body->IsStatic() && !body->fluid)
                    submerged.insert(body);
            }
            for (auto *body : submerged)
            {
                if (collisions && !fluid.submerged.count(body) && (body->callbacks & CALLBACK_FLUID_TOUCH))
                    collisions->FluidStartTouch(body, &fluid);
                if (body->callbacks & CALLBACK_DO_FLUID_SIMULATION)
                {
                    BlueContactMaterial material{};
                    material.size = sizeof(material);
                    Need(API().ReadSurface(body->material, &material), "Read submerged material");
                    float plane[4]{fluid.params.surfacePlane.x, -fluid.params.surfacePlane.y,
                                   fluid.params.surfacePlane.z, fluid.params.surfacePlane.w};
                    float flow[3];
                    Blue(fluid.params.currentVelocity, flow);
                    const float ratio = fluid.density / (std::max)(1.f, material.physics[2]) * body->buoyancy;
                    Need(Native().Buoyancy(native, body->handle, plane, flow, ratio,
                                           (std::max)(0.f, fluid.params.damping), seconds),
                         "Apply real submerged buoyancy");
                }
            }
            for (auto *body : fluid.submerged)
                if (!submerged.count(body) && collisions && objects.count(body) &&
                    (body->callbacks & CALLBACK_FLUID_TOUCH))
                    collisions->FluidEndTouch(body, &fluid);
            fluid.submerged.swap(submerged);
        }
    }
    Object *Create(const CPhysCollide *collide, float radius, int material, const Vector &position,
                   const QAngle &angles, objectparams_t *params, bool fixed,
                   const BlueRigidShape *providedShape = nullptr)
    {
        if (!params)
            throw std::invalid_argument("Missing rigid object parameters");
        if (!std::isfinite(params->inertia) || params->inertia < 0)
            throw std::invalid_argument("Invalid rigid inertia scale");
        auto object = std::make_unique<Object>();
        object->environment = native;
        object->owner = this;
        object->inSimulation = &simulating;
        object->lookup = [this](uint64_t handle) { return Find(handle); };
        object->gameData = params->pGameData;
        object->name = params->pName ? params->pName : "";
        object->material = material;
        object->radius = radius;
        object->collide = collide;
        object->linearDamping = params->damping;
        object->angularDamping = params->rotdamping;
        object->linearDrag = params->dragCoefficient;
        object->callbacks = CALLBACK_GLOBAL_COLLISION | CALLBACK_GLOBAL_FRICTION | CALLBACK_FLUID_TOUCH |
                            CALLBACK_GLOBAL_TOUCH | CALLBACK_GLOBAL_COLLIDE_STATIC |
                            CALLBACK_DO_FLUID_SIMULATION;
        auto &state = object->snapshot;
        state.size = sizeof(state);
        state.flags = (fixed ? BlueRigidStatic : BlueRigidMotion) | BlueRigidGravity |
                      (params->enableCollisions ? BlueRigidCollision : 0);
        state.contents = CONTENTS_SOLID;
        state.mass = fixed ? 0.f : (std::max)(.001f, params->mass);
        Blue(position, state.position);
        Rotation(angles, state.rotation);
        state.linearDamping = (std::max)(0.f, params->damping);
        state.angularDamping = (std::max)(0.f, params->rotdamping);
        BlueContactMaterial surface{};
        surface.size = sizeof(surface);
        Need(API().ReadSurface(material, &surface), "Read rigid material");
        state.friction = surface.physics[0];
        state.restitution = surface.physics[1];
        BlueRigidShape shape{};
        shape.size = sizeof(shape);
        if (providedShape)
            shape = *providedShape;
        else if (collide)
            shape = Describe(collide);
        else
        {
            shape.kind = BlueRigidSphere;
            shape.radius = radius;
        }
        Need(Native().CreateBody(native, &shape, &state, &object->handle), "Create real Jolt rigid body");
        object->Refresh();
        if (!fixed && params->inertia > 0 && params->inertia != 1.f)
        {
            Vector inertia;
            for (int axis = 0; axis < 3; ++axis)
                inertia[axis] = float((std::min)(double(FLT_MAX),
                    double(object->snapshot.inertia[axis]) * params->inertia));
            object->SetInertia(inertia);
        }
        auto *result = object.get();
        const auto createdHandle=result->handle;
        objectsByHandle.emplace(createdHandle,result);
        try{objects.emplace(result,std::move(object));}
        catch(...){objectsByHandle.erase(createdHandle);throw;}
        return result;
    }
    void SimulateFrame(float seconds)
    {
        using ProfileClock = std::chrono::steady_clock;
        const auto profileStart = ProfileClock::now();
        static double profileMS = 0;
        static uint32_t profileCalls = 0;
        static size_t profileObjects = 0, profileContacts = 0;

        // 分阶段计时：先看这 3.6ms 到底花在 Jolt 本身还是我们的包装上。
        // Phase timing: is the 3.6 ms Jolt itself or our wrapper?
        static double phaseRefresh = 0, phaseMotions = 0, phaseStep = 0, phaseContacts = 0,
                      phaseCallbacks = 0, phaseFinalize = 0;
        auto phaseMark = profileStart;

        if (simulating || !std::isfinite(seconds) || seconds < 0 || seconds > 1)
            throw std::invalid_argument("Invalid/reentrant simulation step");
        for (const auto &item : objects)
            item.first->Refresh();
        phaseRefresh += std::chrono::duration<double, std::milli>(ProfileClock::now() - phaseMark).count();
        phaseMark = ProfileClock::now();

        std::vector<Motion *> ordered;
        for (auto &item : motions)
            ordered.push_back(item.first);
        std::stable_sort(ordered.begin(), ordered.end(),
                         [](const Motion *a, const Motion *b) { return a->priority > b->priority; });
        for (auto *motion : ordered)
            motion->Step(seconds);
        phaseMotions += std::chrono::duration<double, std::milli>(ProfileClock::now() - phaseMark).count();
        phaseMark = ProfileClock::now();

        for(auto& player:players)player.first->Before(seconds);
        for(auto& shadow:shadows)shadow.first->Before(seconds);
        simulating = true;
        struct Guard
        {
            bool &value;
            ~Guard()
            {
                value = false;
            }
        } guard{simulating};
        Need(Native().Step(native, seconds), "Advance actual Jolt simulation");
        for(auto& player:players)player.first->After();
        for(auto& shadow:shadows)shadow.first->After();
        for (auto &vehicle : vehicles)
            vehicle.first->Sync();
        phaseStep += std::chrono::duration<double, std::milli>(ProfileClock::now() - phaseMark).count();
        phaseMark = ProfileClock::now();

        uint32_t count = 0;
        auto result = Native().Contacts(native, nullptr, 0, &count);
        if (result != R::Ok && result != R::BufferTooSmall)
            Need(result, "Count Jolt contacts");
        std::vector<BlueRigidContact> contacts(count);
        Need(Native().Contacts(native, contacts.data(), count, &count), "Read Jolt contacts");
        if (seconds > 0)
            FluidContacts(contacts, seconds);
        phaseContacts += std::chrono::duration<double, std::milli>(ProfileClock::now() - phaseMark).count();
        phaseMark = ProfileClock::now();
        for (const auto &contact : contacts)
        {
            auto *a = Find(contact.first);
            auto *b = Find(contact.second);
            if (!a || !b)
                continue;
            if (a->fluid || b->fluid || a->IsTrigger() || b->IsTrigger())
                continue;
            ContactData data;
            data.value = contact;
            if (collisions && ((a->callbacks | b->callbacks) & CALLBACK_GLOBAL_COLLISION))
            {
                vcollisionevent_t event{};
                event.pObjects[0] = a;
                event.pObjects[1] = b;
                event.surfaceProps[0] = a->material;
                event.surfaceProps[1] = b->material;
                event.isCollision = true;
                event.deltaCollisionTime = seconds;
                event.pInternalData = &data;
                event.collisionSpeed = Source(contact.relativeVelocity).Length();
                collisions->PreCollision(&event);
                a->Refresh();
                b->Refresh();
                collisions->PostCollision(&event);
            }
        }
        phaseCallbacks += std::chrono::duration<double, std::milli>(ProfileClock::now() - phaseMark).count();
        phaseMark = ProfileClock::now();

        for (const auto &item : objects)
        {
            const bool asleep = item.first->snapshot.active == 0;
            item.first->Refresh();
            if (events && asleep != (item.first->snapshot.active == 0))
            {
                if (item.first->snapshot.active)
                    events->ObjectWake(item.first);
                else
                    events->ObjectSleep(item.first);
            }
        }
        phaseFinalize += std::chrono::duration<double, std::milli>(ProfileClock::now() - phaseMark).count();
        stats.collisionPairsTotal += int(count);
        stats.impactCounter += int(count);
        time += seconds;
        // The SDK drains deferred damage here. Reporting an active simulation would
        // enqueue TakeDamage again while that same queue is being drained.
        simulating = false;
        if (collisions)
            collisions->PostSimulationFrame();
        CleanupDeleteList();

        profileMS += std::chrono::duration<double, std::milli>(ProfileClock::now() - profileStart).count();
        profileObjects += objects.size();
        profileContacts += count;

        if (++profileCalls % 60 == 0)
        {
            char text[384] = {};
            std::snprintf(text, sizeof(text),
                          "[PhysicsProfile] steps=%u avg=%.3f ms objects=%.1f contacts=%.1f | "
                          "refresh=%.3f motions=%.3f step=%.3f contacts=%.3f callbacks=%.3f finalize=%.3f",
                          profileCalls, profileMS / profileCalls,
                          double(profileObjects) / profileCalls,
                          double(profileContacts) / profileCalls,
                          phaseRefresh / profileCalls, phaseMotions / profileCalls,
                          phaseStep / profileCalls, phaseContacts / profileCalls,
                          phaseCallbacks / profileCalls, phaseFinalize / profileCalls);
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug, "PhysicsProfile", text);

            profileMS = 0;
            profileCalls = 0;
            profileObjects = 0;
            profileContacts = 0;
            phaseRefresh = phaseMotions = phaseStep = phaseContacts = phaseCallbacks = phaseFinalize = 0;
        }
    }
    void SetDebugOverlay(CreateInterfaceFn debugOverlayFactory) override
    {
        debugFactory = debugOverlayFactory;
    }
    IVPhysicsDebugOverlay *GetDebugOverlay(void) override
    {
        return debugFactory ? static_cast<IVPhysicsDebugOverlay *>(
                                  debugFactory(VPHYSICS_DEBUG_OVERLAY_INTERFACE_VERSION, nullptr))
                            : nullptr;
    }
    void SetGravity(const Vector &gravityVector) override
    {
        gravity = gravityVector;
        float value[3];
        Blue(gravity, value);
        Need(Native().Gravity(native, value), "Set Jolt environment gravity");
    }
    void GetGravity(Vector *pGravityVector) const override
    {
        if (pGravityVector)
            *pGravityVector = gravity;
    }
    void SetAirDensity(float density) override
    {
        if (!std::isfinite(density) || density < 0)
            throw std::invalid_argument("Invalid air density");
        air = density;
    }
    float GetAirDensity(void) const override
    {
        return air;
    }
    IPhysicsObject *CreatePolyObject(const CPhysCollide *pCollisionModel, int materialIndex,
                                     const Vector &position, const QAngle &angles,
                                     objectparams_t *pParams) override
    {
        return Create(pCollisionModel, 0, materialIndex, position, angles, pParams, false);
    }
    IPhysicsObject *CreatePolyObjectStatic(const CPhysCollide *pCollisionModel, int materialIndex,
                                           const Vector &position, const QAngle &angles,
                                           objectparams_t *pParams) override
    {
        return Create(pCollisionModel, 0, materialIndex, position, angles, pParams, true);
    }
    IPhysicsObject *CreateSphereObject(float radius, int materialIndex, const Vector &position,
                                       const QAngle &angles, objectparams_t *pParams, bool isStatic) override
    {
        return Create(nullptr, radius, materialIndex, position, angles, pParams, isStatic);
    }
    void DestroyObject(IPhysicsObject *pObject) override
    {
        if (!pObject)
            return;
        auto *object = dynamic_cast<Object *>(pObject);
        if (!object || !objects.count(object))
            throw std::invalid_argument("Foreign rigid body");
        if (simulating && deleteQueue)
            deleting.insert(object);
        else
            Release(object);
    }
    IPhysicsFluidController *CreateFluidController(IPhysicsObject *pFluidObject,
                                                   fluidparams_t *pParams) override
    {
        auto *object = dynamic_cast<Object *>(pFluidObject);
        if (!object || !objects.count(object) || !pParams)
            throw std::invalid_argument("Invalid fluid controller");
        auto value = std::make_unique<Fluid>();
        value->object = object;
        value->params = *pParams;
        value->data = pParams->pGameData;
        BlueContactMaterial material{};
        material.size = sizeof(material);
        Need(API().ReadSurface(object->material, &material), "Read fluid density");
        value->density = material.physics[2];
        object->fluid = true;
        object->SetContents(pParams->contents);
        object->BecomeTrigger();
        auto *result = value.get();
        fluids.emplace(result, std::move(value));
        return result;
    }
    void DestroyFluidController(IPhysicsFluidController *controller) override
    {
        if (!controller)
            return;
        auto *value = dynamic_cast<Fluid *>(controller);
        if (!value || !fluids.count(value))
            throw std::invalid_argument("Foreign fluid controller");
        value->object->fluid = false;
        value->object->RemoveTrigger();
        fluids.erase(value);
    }
    IPhysicsSpring *CreateSpring(IPhysicsObject *pObjectStart, IPhysicsObject *pObjectEnd,
                                 springparams_t *pParams) override
    {
        Unsupported("IPhysicsEnvironment::CreateSpring");
    }
    void DestroySpring(IPhysicsSpring *) override
    {
        Unsupported("IPhysicsEnvironment::DestroySpring");
    }
    IPhysicsConstraint *CreateRagdollConstraint(IPhysicsObject *pReferenceObject,
                                                IPhysicsObject *pAttachedObject,
                                                IPhysicsConstraintGroup *pGroup,
                                                const constraint_ragdollparams_t &ragdoll) override
    {
        return CreateJoint(pReferenceObject,pAttachedObject,pGroup,ragdoll.constraintToReference,
            ragdoll.constraintToAttached,ragdoll.constraint,ragdoll.axes,ragdoll.onlyAngularLimits,
            ragdoll.useClockwiseRotations,ragdoll.isActive);
    }
    IPhysicsConstraint *CreateHingeConstraint(IPhysicsObject *pReferenceObject,
                                              IPhysicsObject *pAttachedObject,
                                              IPhysicsConstraintGroup *pGroup,
                                              const constraint_hingeparams_t &hinge) override
    {
        Unsupported("IPhysicsEnvironment::CreateHingeConstraint");
    }
    IPhysicsConstraint *CreateFixedConstraint(IPhysicsObject *pReferenceObject,
                                              IPhysicsObject *pAttachedObject,
                                              IPhysicsConstraintGroup *pGroup,
                                              const constraint_fixedparams_t &fixed) override
    {
        matrix3x4_t identity;std::memset(&identity,0,sizeof(identity));
        identity[0][0]=identity[1][1]=identity[2][2]=1;
        return CreateJoint(pReferenceObject,pAttachedObject,pGroup,fixed.attachedRefXform,identity,
            fixed.constraint,nullptr,false,false,true);
    }
    IPhysicsConstraint *CreateSlidingConstraint(IPhysicsObject *pReferenceObject,
                                                IPhysicsObject *pAttachedObject,
                                                IPhysicsConstraintGroup *pGroup,
                                                const constraint_slidingparams_t &sliding) override
    {
        Unsupported("IPhysicsEnvironment::CreateSlidingConstraint");
    }
    IPhysicsConstraint *CreateBallsocketConstraint(IPhysicsObject *pReferenceObject,
                                                   IPhysicsObject *pAttachedObject,
                                                   IPhysicsConstraintGroup *pGroup,
                                                   const constraint_ballsocketparams_t &ballsocket) override
    {
        Unsupported("IPhysicsEnvironment::CreateBallsocketConstraint");
    }
    IPhysicsConstraint *CreatePulleyConstraint(IPhysicsObject *pReferenceObject,
                                               IPhysicsObject *pAttachedObject,
                                               IPhysicsConstraintGroup *pGroup,
                                               const constraint_pulleyparams_t &pulley) override
    {
        Unsupported("IPhysicsEnvironment::CreatePulleyConstraint");
    }
    IPhysicsConstraint *CreateLengthConstraint(IPhysicsObject *pReferenceObject,
                                               IPhysicsObject *pAttachedObject,
                                               IPhysicsConstraintGroup *pGroup,
                                               const constraint_lengthparams_t &length) override
    {
        Unsupported("IPhysicsEnvironment::CreateLengthConstraint");
    }
    void DestroyConstraint(IPhysicsConstraint *pConstraint) override
    {
        if(!pConstraint)return;
        auto *joint=dynamic_cast<Constraint*>(pConstraint);
        if(!joint||!constraints.erase(joint))throw std::invalid_argument("Foreign constraint");
    }
    IPhysicsConstraintGroup *CreateConstraintGroup(const constraint_groupparams_t &groupParams) override
    {
        auto value=std::make_unique<ConstraintGroup>(native,groupParams);auto *result=value.get();
        groups.emplace(result,std::move(value));
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info,"VPhysics","[JointGroup] created native solver group");return result;
    }
    void DestroyConstraintGroup(IPhysicsConstraintGroup *pGroup) override
    {
        if(!pGroup)return;auto *group=dynamic_cast<ConstraintGroup*>(pGroup);
        if(!group||!groups.erase(group))throw std::invalid_argument("Foreign constraint group");
    }
    Constraint *CreateJoint(IPhysicsObject *a,IPhysicsObject *b,IPhysicsConstraintGroup *g,
        const matrix3x4_t &ref,const matrix3x4_t &attached,const constraint_breakableparams_t &p,
        const constraint_axislimit_t *axes,bool freeTranslation,bool clockwise,bool active){
        auto *first=dynamic_cast<Object*>(a),*second=dynamic_cast<Object*>(b);
        auto *group=dynamic_cast<ConstraintGroup*>(g);
        if(!first||!second||!objects.count(first)||!objects.count(second)||(g&&(!group||!groups.count(group))))
            throw std::invalid_argument("Foreign joint endpoint or group");
        auto value=std::make_unique<Constraint>(native,first,second,group,ref,attached,p,axes,freeTranslation,clockwise,active);
        auto *result=value.get();constraints.emplace(result,std::move(value));
        if(axes)BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info,"VPhysics","[RagdollJoint] created native limited joint");
        return result;
    }
    IPhysicsShadowController *CreateShadowController(IPhysicsObject *pObject, bool allowTranslation,
                                                     bool allowRotation) override
    {
        auto *object = dynamic_cast<Object *>(pObject);
        if (!object || !objects.count(object) || object->IsStatic() || object->shadow)
            throw std::invalid_argument("Shadow controller requires an unowned movable local object");
        auto value = std::make_unique<Shadow>(object, allowTranslation, allowRotation);
        auto *result = value.get();
        shadows.emplace(result, std::move(value));
        return result;
    }
    void DestroyShadowController(IPhysicsShadowController *controller) override
    {
        if (!controller) return;
        auto *shadow = dynamic_cast<Shadow *>(controller);
        if (!shadow || !shadows.erase(shadow))
            throw std::invalid_argument("Foreign shadow controller");
    }
    IPhysicsPlayerController *CreatePlayerController(IPhysicsObject *pObject) override
    {
        auto* object=dynamic_cast<Object*>(pObject);
        if(!object || !objects.count(object))throw std::invalid_argument("Foreign player shadow body");
        auto value=std::make_unique<Player>(object);auto* result=value.get();players.emplace(result,std::move(value));return result;
    }
    void DestroyPlayerController(IPhysicsPlayerController *controller) override
    {
        if(!controller)return;auto* player=dynamic_cast<Player*>(controller);
        if(!player || !players.erase(player))throw std::invalid_argument("Foreign player controller");
    }
    IPhysicsMotionController *CreateMotionController(IMotionEvent *pHandler) override
    {
        auto value = std::make_unique<Motion>();
        value->handler = pHandler;
        auto *result = value.get();
        motions.emplace(result, std::move(value));
        return result;
    }
    void DestroyMotionController(IPhysicsMotionController *pController) override
    {
        if (!pController)
            return;
        auto *value = dynamic_cast<Motion *>(pController);
        if (!value || !motions.erase(value))
            throw std::invalid_argument("Foreign motion controller");
    }
    IPhysicsVehicleController *CreateVehicleController(IPhysicsObject *pVehicleBodyObject,
                                                       const vehicleparams_t &params,
                                                       unsigned int nVehicleType,
                                                       IPhysicsGameTrace *pGameTrace) override
    {
        auto *body = dynamic_cast<Object *>(pVehicleBodyObject);
        if (!body || !objects.count(body))
            throw std::invalid_argument("Foreign vehicle body");
        auto value = std::make_unique<Vehicle>();
        value->body = body;
        value->environment = native;
        value->params = params;
        value->type = nVehicleType;
        auto definition = value->Definition();
        Need(Native().VehicleCreate(native, body->handle, &definition, &value->handle),
             "Create actual vehicle constraint");
        for (uint32_t i = 0; i < definition.wheelCount; ++i)
        {
            const auto &axle = params.axles[i / 2];
            const auto &wheel = definition.wheels[i];
            Vector position;
            body->LocalToWorld(&position, Source(wheel.position));
            objectparams_t options{};
            options.mass = wheel.mass;
            options.enableCollisions = false;
            options.pName = "VehicleWheel";
            options.pGameData = body->gameData;
            auto *proxy = Create(nullptr, wheel.radius, axle.wheels.materialIndex, position, QAngle(0, 0, 0),
                                 &options, false);
            proxy->SetGameFlags(body->gameFlags);
            proxy->SetCallbackFlags(CALLBACK_IS_VEHICLE_WHEEL);
            proxy->EnableGravity(false);
            proxy->Option(BlueRigidKinematic, true);
            value->wheels.push_back(proxy);
        }
        auto *result = value.get();
        vehicles.emplace(result, std::move(value));
        return result;
    }
    void DestroyVehicleController(IPhysicsVehicleController *controller) override
    {
        if (!controller)
            return;
        auto *value = dynamic_cast<Vehicle *>(controller);
        if (!value || !vehicles.count(value))
            throw std::invalid_argument("Foreign vehicle controller");
        const auto wheels = value->wheels;
        vehicles.erase(value);
        for (auto *wheel : wheels)
        {
            objectsByHandle.erase(wheel->handle);
            objects.erase(wheel);
        }
    }
    void SetCollisionSolver(IPhysicsCollisionSolver *pSolver) override
    {
        solver = pSolver;
    }
    void Simulate(float deltaTime) override
    {
        SimulateFrame(deltaTime);
    }
    bool IsInSimulation() const override
    {
        return simulating;
    }
    float GetSimulationTimestep() const override
    {
        return timestep;
    }
    void SetSimulationTimestep(float timestep) override
    {
        if (!std::isfinite(timestep) || timestep <= 0 || timestep > 1)
            throw std::invalid_argument("Invalid physics step");
        this->timestep = timestep;
    }
    float GetSimulationTime() const override
    {
        return time;
    }
    void ResetSimulationClock() override
    {
        time = 0;
    }
    float GetNextFrameTime(void) const override
    {
        return time + timestep;
    }
    void SetCollisionEventHandler(IPhysicsCollisionEvent *pCollisionEvents) override
    {
        collisions = pCollisionEvents;
    }
    void SetObjectEventHandler(IPhysicsObjectEvent *pObjectEvents) override
    {
        events = pObjectEvents;
    }
    void SetConstraintEventHandler(IPhysicsConstraintEvent *pConstraintEvents) override
    {
        constraintEvents = pConstraintEvents;
    }
    void SetQuickDelete(bool bQuick) override
    {
        quick = bQuick;
    }
    int GetActiveObjectCount() const override
    {
        int count = 0;
        for (const auto &item : objects)
            if (item.first->IsMoveable() && !item.first->IsAsleep())
                ++count;
        return count;
    }
    void GetActiveObjects(IPhysicsObject **pOutputObjectList) const override
    {
        for (const auto &item : objects)
            if (item.first->IsMoveable() && !item.first->IsAsleep())
                *pOutputObjectList++ = item.first;
    }
    const IPhysicsObject **GetObjectList(int *pOutputObjectCount) const override
    {
        list.clear();
        for (const auto &item : objects)
            list.push_back(item.first);
        if (pOutputObjectCount)
            *pOutputObjectCount = int(list.size());
        return list.data();
    }
    bool TransferObject(IPhysicsObject *pObject, IPhysicsEnvironment *pDestinationEnvironment) override
    {
        return false;
    }
    void CleanupDeleteList(void) override
    {
        for (auto *object : deleting)
            Release(object);
        deleting.clear();
    }
    void EnableDeleteQueue(bool enable) override
    {
        deleteQueue = enable;
        if (!enable && !simulating)
            CleanupDeleteList();
    }
    bool Save(const physsaveparams_t &params) override
    {
        Unsupported("IPhysicsEnvironment::Save");
    }
    void PreRestore(const physprerestoreparams_t &params) override
    {
        Unsupported("IPhysicsEnvironment::PreRestore");
    }
    bool Restore(const physrestoreparams_t &params) override
    {
        Unsupported("IPhysicsEnvironment::Restore");
    }
    void PostRestore() override
    {
        Unsupported("IPhysicsEnvironment::PostRestore");
    }
    bool IsCollisionModelUsed(CPhysCollide *pCollide) const override
    {
        for (const auto &item : objects)
            if (item.first->collide == pCollide)
                return true;
        return false;
    }
    void TraceRay(const Ray_t &ray, unsigned int fMask, IPhysicsTraceFilter *pTraceFilter,
                  trace_t *pTrace) override
    {
        Unsupported("IPhysicsEnvironment::TraceRay");
    }
    void SweepCollideable(const CPhysCollide *pCollide, const Vector &vecAbsStart, const Vector &vecAbsEnd,
                          const QAngle &vecAngles, unsigned int fMask, IPhysicsTraceFilter *pTraceFilter,
                          trace_t *pTrace) override
    {
        Unsupported("IPhysicsEnvironment::SweepCollideable");
    }
    void GetPerformanceSettings(physics_performanceparams_t *pOutput) const override
    {
        if (pOutput)
            *pOutput = performance;
    }
    void SetPerformanceSettings(const physics_performanceparams_t *pSettings) override
    {
        if (!pSettings || pSettings->maxVelocity <= 0 || pSettings->maxAngularVelocity <= 0)
            throw std::invalid_argument("Invalid physics performance settings");
        performance = *pSettings;
    }
    void ReadStats(physics_stats_t *pOutput) override
    {
        if (pOutput)
            *pOutput = stats;
    }
    void ClearStats() override
    {
        stats = {};
    }
    unsigned int GetObjectSerializeSize(IPhysicsObject *pObject) const override
    {
        Unsupported("IPhysicsEnvironment::GetObjectSerializeSize");
    }
    void SerializeObjectToBuffer(IPhysicsObject *pObject, unsigned char *pBuffer,
                                 unsigned int bufferSize) override
    {
        Unsupported("IPhysicsEnvironment::SerializeObjectToBuffer");
    }
    IPhysicsObject *UnserializeObjectFromBuffer(void *pGameData, unsigned char *pBuffer,
                                                unsigned int bufferSize, bool enableCollisions) override
    {
        Unsupported("IPhysicsEnvironment::UnserializeObjectFromBuffer");
    }
    void EnableConstraintNotify(bool bEnable) override
    {
        constraintNotify = bEnable;
    }
    void DebugCheckContacts(void) override
    {
        uint32_t count = 0;
        auto result = Native().Contacts(native, nullptr, 0, &count);
        if (result != R::Ok && result != R::BufferTooSmall)
            Need(result, "Validate native contacts");
    }
};
} // namespace RigidPhysics
