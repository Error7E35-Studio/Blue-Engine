// 使用 Jolt 原生轮胎、悬挂和传动约束；协议中的距离单位为英寸。
// Use real Jolt wheel/suspension/drivetrain constraints; protocol distances are inches.
R __cdecl VehicleCreate(void *value, uint64_t bodyHandle, const BlueVehicleDefinition *input,
                        uint64_t *output)
{
    if (!input || input->size != sizeof(*input) || !output || input->wheelCount < 2 ||
        input->wheelCount > 8 || input->wheelCount % 2 || input->gearCount > 6)
        return R::InvalidArgument;
    *output = 0;
    return Use(value, [&](World &w) {
        auto body = w.bodies.find(bodyHandle);
        if (body == w.bodies.end() || body->second.state.flags & BlueRigidStatic)
            return R::InvalidHandle;
        JPH::VehicleConstraintSettings settings;
        settings.mUp = {0, 0, 1};
        settings.mForward = {0, -1, 0};
        auto controller = new JPH::WheeledVehicleControllerSettings();
        settings.mController = controller;
        controller->mEngine.mMaxRPM = (std::max)(1001.f, input->maxRPM);
        // 公制功率转为 kg*inch^2/s^3；使用峰值转速估算最大扭矩。
        // Convert horsepower to kg*inch^2/s^3, then derive peak torque at rated RPM.
        controller->mEngine.mMaxTorque = (std::max)(1.f, input->horsepower) * 745.699872f /
                                         (.0254f * .0254f) /
                                         (controller->mEngine.mMaxRPM * 3.14159265358979323846f / 30.f);
        controller->mEngine.mInertia = 500;
        controller->mTransmission.mGearRatios.clear();
        for (uint32_t i = 0; i < input->gearCount; ++i)
            if (input->gears[i] > 0)
                controller->mTransmission.mGearRatios.push_back(input->gears[i]);
        if (controller->mTransmission.mGearRatios.empty())
            controller->mTransmission.mGearRatios.push_back(1);
        controller->mTransmission.mShiftUpRPM =
            input->shiftUpRPM > 0 ? input->shiftUpRPM : controller->mEngine.mMaxRPM * .9f;
        controller->mTransmission.mShiftDownRPM =
            input->shiftDownRPM > 0 ? input->shiftDownRPM : controller->mEngine.mMaxRPM * .25f;
        for (uint32_t i = 0; i < input->wheelCount; ++i)
        {
            const auto &wheel = input->wheels[i];
            if (wheel.radius <= 0 || wheel.mass <= 0)
                return R::InvalidArgument;
            auto native = new JPH::WheelSettingsWV();
            settings.mWheels.push_back(native);
            native->mPosition = Vector(wheel.position);
            native->mSuspensionDirection = {0, 0, -1};
            native->mSteeringAxis = {0, 0, 1};
            native->mWheelUp = {0, 0, 1};
            native->mWheelForward = {0, -1, 0};
            native->mRadius = wheel.radius;
            native->mWidth = wheel.radius * .5f;
            native->mInertia = .5f * wheel.mass * wheel.radius * wheel.radius;
            native->mMaxSteerAngle = wheel.steering;
            native->mSuspensionMinLength = 0;
            native->mSuspensionMaxLength = (std::max)(.01f, wheel.springLength);
            native->mSuspensionSpring.mMode = JPH::ESpringMode::StiffnessAndDamping;
            native->mSuspensionSpring.mStiffness = (std::max)(1.f, wheel.stiffness * body->second.state.mass);
            native->mSuspensionSpring.mDamping = (std::max)(0.f, wheel.damping * body->second.state.mass);
            native->mLateralFriction.Clear();
            native->mLongitudinalFriction.Clear();
            native->mLateralFriction.AddPoint(0, (std::max)(.01f, wheel.friction));
            native->mLongitudinalFriction.AddPoint(0, (std::max)(.01f, wheel.friction));
            native->mMaxBrakeTorque =
                wheel.brake * .5f * w.physics.GetGravity().Length() * body->second.state.mass * wheel.radius;
            native->mMaxHandBrakeTorque = native->mMaxBrakeTorque * 2;
            if (i % 2 == 0)
            {
                JPH::VehicleDifferentialSettings differential;
                differential.mLeftWheel = i;
                differential.mRightWheel = i + 1;
                differential.mDifferentialRatio = input->axleRatio > 0 ? input->axleRatio : 1;
                differential.mEngineTorqueRatio = wheel.torque;
                controller->mDifferentials.push_back(differential);
            }
        }
        JPH::BodyLockWrite lock(w.physics.GetBodyLockInterface(), body->second.native);
        if (!lock.Succeeded())
            return R::InvalidHandle;
        Vehicle vehicle;
        vehicle.body = bodyHandle;
        vehicle.constraint = new JPH::VehicleConstraint(lock.GetBody(), settings);
        vehicle.tester = new JPH::VehicleCollisionTesterRay(1, JPH::Vec3(0, 0, 1));
        vehicle.constraint->SetVehicleCollisionTester(vehicle.tester);
        w.physics.AddConstraint(vehicle.constraint);
        w.physics.AddStepListener(vehicle.constraint);
        *output = w.nextVehicle++;
        w.vehicles.emplace(*output, std::move(vehicle));
        return R::Ok;
    });
}
R __cdecl VehicleDestroy(void *value, uint64_t handle)
{
    return Use(value, [&](World &w) {
        auto i = w.vehicles.find(handle);
        if (i == w.vehicles.end())
            return R::InvalidHandle;
        w.physics.RemoveStepListener(i->second.constraint);
        w.physics.RemoveConstraint(i->second.constraint);
        w.vehicles.erase(i);
        return R::Ok;
    });
}
R __cdecl VehicleInput(void *value, uint64_t handle, float throttle, float steering, float brake,
                       float handbrake)
{
    return Use(value, [&](World &w) {
        auto i = w.vehicles.find(handle);
        if (i == w.vehicles.end())
            return R::InvalidHandle;
        if (!std::isfinite(throttle) || !std::isfinite(steering) || !std::isfinite(brake) ||
            !std::isfinite(handbrake))
            return R::InvalidArgument;
        auto *controller =
            static_cast<JPH::WheeledVehicleController *>(i->second.constraint->GetController());
        controller->SetDriverInput((std::clamp)(throttle, -1.f, 1.f), (std::clamp)(steering, -1.f, 1.f),
                                   (std::clamp)(brake, 0.f, 1.f), (std::clamp)(handbrake, 0.f, 1.f));
        if (throttle || steering || brake || handbrake)
            w.physics.GetBodyInterface().ActivateBody(w.bodies.at(i->second.body).native);
        return R::Ok;
    });
}
R __cdecl VehicleRead(void *value, uint64_t handle, BlueVehicleState *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        auto i = w.vehicles.find(handle);
        if (i == w.vehicles.end())
            return R::InvalidHandle;
        const auto *controller =
            static_cast<JPH::WheeledVehicleController *>(i->second.constraint->GetController());
        output->rpm = controller->GetEngine().GetCurrentRPM();
        output->gear = controller->GetTransmission().GetCurrentGear();
        output->contacts = 0;
        output->steering = 0;
        for (const auto &wheel : i->second.constraint->GetWheels())
        {
            if (wheel->HasContact())
                ++output->contacts;
            if (std::abs(wheel->GetSteerAngle()) > std::abs(output->steering))
                output->steering = wheel->GetSteerAngle();
        }
        auto id = w.bodies.at(i->second.body).native;
        auto &api = w.physics.GetBodyInterface();
        output->speed = api.GetLinearVelocity(id).Dot(api.GetRotation(id) * JPH::Vec3(0, -1, 0));
        return R::Ok;
    });
}
R __cdecl VehicleWheel(void *value, uint64_t handle, uint32_t index, BlueVehicleWheelState *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        auto i = w.vehicles.find(handle);
        if (i == w.vehicles.end())
            return R::InvalidHandle;
        if (index >= i->second.constraint->GetWheels().size())
            return R::InvalidArgument;
        const auto transform =
            i->second.constraint->GetWheelWorldTransform(index, JPH::Vec3(1, 0, 0), JPH::Vec3(0, 0, 1));
        Vector(JPH::Vec3(transform.GetTranslation()), output->position);
        auto q = transform.GetQuaternion();
        output->rotation[0] = q.GetX();
        output->rotation[1] = q.GetY();
        output->rotation[2] = q.GetZ();
        output->rotation[3] = q.GetW();
        auto *wheel = i->second.constraint->GetWheels()[index];
        output->contact = wheel->HasContact();
        output->steering = wheel->GetSteerAngle();
        Vector(output->contact ? JPH::Vec3(wheel->GetContactPosition()) : JPH::Vec3::sZero(),
               output->contactPoint);
        return R::Ok;
    });
}
R __cdecl VehicleTuneWheel(void *value, uint64_t handle, uint32_t index, float length, float friction)
{
    return Use(value, [&](World &w) {
        auto i = w.vehicles.find(handle);
        if (i == w.vehicles.end())
            return R::InvalidHandle;
        if (index >= i->second.constraint->GetWheels().size())
            return R::InvalidArgument;
        auto *wheel = const_cast<JPH::WheelSettingsWV *>(static_cast<const JPH::WheelSettingsWV *>(
            i->second.constraint->GetWheels()[index]->GetSettings()));
        if (length >= 0)
            wheel->mSuspensionMaxLength = (std::max)(.01f, length);
        if (friction >= 0)
        {
            wheel->mLateralFriction.Clear();
            wheel->mLongitudinalFriction.Clear();
            wheel->mLateralFriction.AddPoint(0, friction);
            wheel->mLongitudinalFriction.AddPoint(0, friction);
        }
        return R::Ok;
    });
}
