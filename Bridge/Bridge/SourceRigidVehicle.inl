// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 车辆参数和虚拟轮外壳只在 Bridge；接触、传动和悬挂由 Jolt 计算。
// SDK parameters/wheel shells stay in Bridge; Jolt calculates contacts and drivetrain.
class Vehicle final : public IPhysicsVehicleController
{
  public:
    Object *body = nullptr;
    BlueRigidEnvironment environment = nullptr;
    uint64_t handle = 0;
    std::vector<Object *> wheels;
    vehicleparams_t params{};
    vehicle_operatingparams_t operating{};
    vehicle_controlparams_t controls{};
    bool disabled = false;
    unsigned type = 0;
    float boostRemaining = 0, boostDelay = 0;
    ~Vehicle()
    {
        if (handle)
            Native().VehicleDestroy(environment, handle);
    }
    BlueVehicleDefinition Definition() const
    {
        BlueVehicleDefinition result{};
        result.size = sizeof(result);
        if (params.axleCount < 1 || params.axleCount > 4 || params.wheelsPerAxle != 2)
            throw std::invalid_argument("Vehicle requires 1..4 paired axles");
        result.wheelCount = params.axleCount * params.wheelsPerAxle;
        result.gearCount = uint32_t(params.engine.gearCount);
        result.horsepower = params.engine.horsepower;
        result.maxRPM = params.engine.maxRPM;
        result.shiftUpRPM = params.engine.shiftUpRPM;
        result.shiftDownRPM = params.engine.shiftDownRPM;
        result.axleRatio = params.engine.axleRatio;
        std::copy(std::begin(params.engine.gearRatio), std::end(params.engine.gearRatio), result.gears);
        for (unsigned i = 0; i < result.wheelCount; ++i)
        {
            const auto &axle = params.axles[i / 2];
            auto &wheel = result.wheels[i];
            const auto position = axle.offset + (i % 2 ? axle.wheelOffset : -axle.wheelOffset);
            Blue(position, wheel.position);
            wheel.radius = axle.wheels.radius;
            wheel.mass = axle.wheels.mass;
            wheel.friction = axle.wheels.frictionScale;
            wheel.springLength = axle.wheels.springAdditionalLength;
            wheel.stiffness = axle.suspension.springConstant;
            wheel.damping = axle.suspension.springDamping;
            wheel.steering =
                i < 2 ? (std::max)(params.steering.degreesSlow, params.steering.degreesFast) * Pi / 180 : 0;
            wheel.brake = axle.brakeFactor;
            wheel.torque = axle.torqueFactor;
        }
        return result;
    }
    BlueVehicleWheelState Wheel(int index) const
    {
        if (index < 0 || size_t(index) >= wheels.size())
            throw std::invalid_argument("Invalid vehicle wheel");
        BlueVehicleWheelState state{};
        state.size = sizeof(state);
        Need(Native().VehicleWheel(body->environment, handle, index, &state), "Read real suspension wheel");
        return state;
    }
    void Sync()
    {
        BlueVehicleState state{};
        state.size = sizeof(state);
        Need(Native().VehicleRead(body->environment, handle, &state), "Read actual vehicle dynamics");
        operating.speed = state.speed;
        operating.engineRPM = state.rpm;
        operating.gear = state.gear;
        operating.steeringAngle = -state.steering * 180 / Pi;
        operating.wheelsInContact = state.contacts;
        operating.wheelsNotInContact = int(wheels.size()) - int(state.contacts);
        operating.boostDelay = boostDelay;
        operating.boostTimeLeft =
            params.engine.boostDuration > 0 ? int(100 * boostRemaining / params.engine.boostDuration) : 0;
        operating.isTorqueBoosting = boostRemaining > 0;
        for (size_t i = 0; i < wheels.size(); ++i)
        {
            const auto wheel = Wheel(int(i));
            auto &target = wheels[i]->snapshot;
            std::copy(std::begin(wheel.position), std::end(wheel.position), target.position);
            std::copy(std::begin(wheel.rotation), std::end(wheel.rotation), target.rotation);
            wheels[i]->Write(BlueRigidPose);
        }
    }
    void Update(float dt, vehicle_controlparams_t &input) override
    {
        if (!std::isfinite(dt) || dt < 0)
            throw std::invalid_argument("Invalid vehicle update interval");
        controls = input;
        UpdateBooster(dt);
        if (input.boost > 0 && boostDelay <= 0)
        {
            boostRemaining = params.engine.boostDuration;
            boostDelay = boostRemaining + params.engine.boostDelay;
        }
        const float throttle = disabled || input.handbrake ? 0 : input.throttle;
        Need(Native().VehicleInput(body->environment, handle, throttle, input.steering, input.brake,
                                   input.handbrake ? 1.f : 0.f),
             "Apply real vehicle input");
        Sync();
    }
    const vehicle_operatingparams_t &GetOperatingParams() override
    {
        Sync();
        return operating;
    }
    const vehicleparams_t &GetVehicleParams() override
    {
        return params;
    }
    vehicleparams_t &GetVehicleParamsForChange() override
    {
        return params;
    }
    float UpdateBooster(float dt) override
    {
        boostRemaining = (std::max)(0.f, boostRemaining - dt);
        boostDelay = (std::max)(0.f, boostDelay - dt);
        return boostDelay;
    }
    int GetWheelCount() override
    {
        return int(wheels.size());
    }
    IPhysicsObject *GetWheel(int index) override
    {
        return index >= 0 && size_t(index) < wheels.size() ? wheels[index] : nullptr;
    }
    bool GetWheelContactPoint(int index, Vector *point, int *material) override
    {
        const auto state = Wheel(index);
        if (point)
            *point = Source(state.contactPoint);
        if (material)
            *material = wheels[index]->material;
        return state.contact != 0;
    }
    void SetSpringLength(int index, float length) override
    {
        Wheel(index);
        Need(Native().VehicleTuneWheel(body->environment, handle, index, length, -1),
             "Set actual suspension length");
    }
    void SetWheelFriction(int index, float friction) override
    {
        Wheel(index);
        Need(Native().VehicleTuneWheel(body->environment, handle, index, -1, friction),
             "Set actual wheel friction");
    }
    void OnVehicleEnter() override
    {
        float damping = 0;
        body->SetDamping(&damping, &damping);
    }
    void OnVehicleExit() override
    {
        controls = {};
        disabled = false;
        Need(Native().VehicleInput(body->environment, handle, 0, 0, 0, 0), "Release vehicle input");
        if (type == VEHICLE_TYPE_AIRBOAT_RAYCAST)
        {
            float damping = 1;
            body->SetDamping(&damping, &damping);
        }
    }
    void SetEngineDisabled(bool value) override
    {
        disabled = value;
    }
    bool IsEngineDisabled() override
    {
        return disabled;
    }
    void GetCarSystemDebugData(vehicle_debugcarsystem_t &debug) override
    {
        debug = {};
        for (size_t i = 0; i < wheels.size() && i < VEHICLE_DEBUGRENDERDATA_MAX_WHEELS; ++i)
        {
            auto wheel = Wheel(int(i));
            debug.vecWheelPos[i] = Source(wheel.position);
            debug.vecWheelRaycastImpacts[i] = Source(wheel.contactPoint);
            debug.vecWheelRaycasts[i][0] = debug.vecWheelPos[i];
            debug.vecWheelRaycasts[i][1] =
                debug.vecWheelPos[i] - Vector(0, 0, params.axles[i / 2].wheels.springAdditionalLength);
        }
        for (int i = 0; i < params.axleCount && i < VEHICLE_DEBUGRENDERDATA_MAX_AXLES; ++i)
            body->LocalToWorld(&debug.vecAxlePos[i], params.axles[i].offset);
    }
    void VehicleDataReload() override
    {
        auto definition = Definition();
        uint64_t replacement = 0;
        Need(Native().VehicleCreate(body->environment, body->handle, &definition, &replacement),
             "Rebuild vehicle dynamics");
        Native().VehicleDestroy(body->environment, handle);
        handle = replacement;
    }
};
