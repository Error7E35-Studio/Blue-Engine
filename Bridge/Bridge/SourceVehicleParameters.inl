// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 车辆脚本只在 SDK 边界转换为参数；不在 Core 引入 KeyValues。
// Translate vehicle scripts at the SDK boundary; Core never includes KeyValues.
namespace VehicleParameters
{
bool Read(KeyValues *key, vehicle_bodyparams_t &value)
{
    const auto name = Lower(key->GetName());
    if (name == "masscenteroverride")
    {
        if (std::sscanf(key->GetString(), "%f %f %f", &value.massCenterOverride.x,
                        &value.massCenterOverride.y, &value.massCenterOverride.z) != 3)
            throw std::runtime_error("Invalid vehicle vector");
        return true;
    }
    if (name == "massoverride")
    {
        value.massOverride = key->GetFloat();
        return true;
    }
    if (name == "addgravity")
    {
        value.addGravity = key->GetFloat();
        return true;
    }
    if (name == "tiltforce")
    {
        value.tiltForce = key->GetFloat();
        return true;
    }
    if (name == "tiltforceheight")
    {
        value.tiltForceHeight = key->GetFloat();
        return true;
    }
    if (name == "countertorquefactor")
    {
        value.counterTorqueFactor = key->GetFloat();
        return true;
    }
    if (name == "keepuprighttorque")
    {
        value.keepUprightTorque = key->GetFloat();
        return true;
    }
    if (name == "maxangularvelocity")
    {
        value.maxAngularVelocity = key->GetFloat();
        return true;
    }
    return false;
}
bool Read(KeyValues *key, vehicle_wheelparams_t &value)
{
    const auto name = Lower(key->GetName());
    if (name == "radius")
    {
        value.radius = key->GetFloat();
        return true;
    }
    if (name == "mass")
    {
        value.mass = key->GetFloat();
        return true;
    }
    if (name == "inertia" || name == "intertia")
    {
        value.inertia = key->GetFloat();
        return true;
    }
    if (name == "damping")
    {
        value.damping = key->GetFloat();
        return true;
    }
    if (name == "rotdamping" || name == "rotdamping")
    {
        value.rotdamping = key->GetFloat();
        return true;
    }
    if (name == "frictionscale")
    {
        value.frictionScale = key->GetFloat();
        return true;
    }
    if (name == "material")
    {
        int32_t surface = 0;
        Need(API().FindSurface(key->GetString(), &surface), "Resolve vehicle material");
        value.materialIndex = surface;
        return true;
    }
    if (name == "brakematerial")
    {
        int32_t surface = 0;
        Need(API().FindSurface(key->GetString(), &surface), "Resolve vehicle material");
        value.brakeMaterialIndex = surface;
        return true;
    }
    if (name == "skidmaterial")
    {
        int32_t surface = 0;
        Need(API().FindSurface(key->GetString(), &surface), "Resolve vehicle material");
        value.skidMaterialIndex = surface;
        return true;
    }
    if (name == "springadditionallength")
    {
        value.springAdditionalLength = key->GetFloat();
        return true;
    }
    return false;
}
bool Read(KeyValues *key, vehicle_suspensionparams_t &value)
{
    const auto name = Lower(key->GetName());
    if (name == "springconstant")
    {
        value.springConstant = key->GetFloat();
        return true;
    }
    if (name == "springdamping")
    {
        value.springDamping = key->GetFloat();
        return true;
    }
    if (name == "stabilizerconstant")
    {
        value.stabilizerConstant = key->GetFloat();
        return true;
    }
    if (name == "springdampingcompression")
    {
        value.springDampingCompression = key->GetFloat();
        return true;
    }
    if (name == "maxbodyforce")
    {
        value.maxBodyForce = key->GetFloat();
        return true;
    }
    return false;
}
bool Read(KeyValues *key, vehicle_steeringparams_t &value)
{
    const auto name = Lower(key->GetName());
    if (name == "degreesslow")
    {
        value.degreesSlow = key->GetFloat();
        return true;
    }
    if (name == "degreesfast")
    {
        value.degreesFast = key->GetFloat();
        return true;
    }
    if (name == "degreesboost")
    {
        value.degreesBoost = key->GetFloat();
        return true;
    }
    if (name == "steeringrateslow")
    {
        value.steeringRateSlow = key->GetFloat();
        return true;
    }
    if (name == "steeringratefast")
    {
        value.steeringRateFast = key->GetFloat();
        return true;
    }
    if (name == "steeringrestrateslow")
    {
        value.steeringRestRateSlow = key->GetFloat();
        return true;
    }
    if (name == "steeringrestratefast")
    {
        value.steeringRestRateFast = key->GetFloat();
        return true;
    }
    if (name == "speedslow")
    {
        value.speedSlow = key->GetFloat();
        return true;
    }
    if (name == "speedfast")
    {
        value.speedFast = key->GetFloat();
        return true;
    }
    if (name == "turnthrottlereduceslow")
    {
        value.turnThrottleReduceSlow = key->GetFloat();
        return true;
    }
    if (name == "turnthrottlereducefast")
    {
        value.turnThrottleReduceFast = key->GetFloat();
        return true;
    }
    if (name == "brakesteeringratefactor")
    {
        value.brakeSteeringRateFactor = key->GetFloat();
        return true;
    }
    if (name == "throttlesteeringrestratefactor")
    {
        value.throttleSteeringRestRateFactor = key->GetFloat();
        return true;
    }
    if (name == "powerslideaccel")
    {
        value.powerSlideAccel = key->GetFloat();
        return true;
    }
    if (name == "booststeeringrestratefactor")
    {
        value.boostSteeringRestRateFactor = key->GetFloat();
        return true;
    }
    if (name == "booststeeringratefactor")
    {
        value.boostSteeringRateFactor = key->GetFloat();
        return true;
    }
    if (name == "steeringexponent")
    {
        value.steeringExponent = key->GetFloat();
        return true;
    }
    if (name == "isskidallowed")
    {
        value.isSkidAllowed = key->GetInt();
        return true;
    }
    if (name == "dustcloud")
    {
        value.dustCloud = key->GetInt();
        return true;
    }
    return false;
}
bool Read(KeyValues *key, vehicle_engineparams_t &value)
{
    const auto name = Lower(key->GetName());
    if (name == "horsepower")
    {
        value.horsepower = key->GetFloat();
        return true;
    }
    if (name == "maxspeed")
    {
        value.maxSpeed = key->GetFloat();
        return true;
    }
    if (name == "maxrevspeed" || name == "maxreversespeed")
    {
        value.maxRevSpeed = key->GetFloat();
        return true;
    }
    if (name == "maxrpm")
    {
        value.maxRPM = key->GetFloat();
        return true;
    }
    if (name == "axleratio")
    {
        value.axleRatio = key->GetFloat();
        return true;
    }
    if (name == "throttletime")
    {
        value.throttleTime = key->GetFloat();
        return true;
    }
    if (name == "gearcount")
    {
        value.gearCount = key->GetInt();
        return true;
    }
    if (name == "shiftuprpm")
    {
        value.shiftUpRPM = key->GetFloat();
        return true;
    }
    if (name == "shiftdownrpm")
    {
        value.shiftDownRPM = key->GetFloat();
        return true;
    }
    if (name == "boostforce")
    {
        value.boostForce = key->GetFloat();
        return true;
    }
    if (name == "boostduration")
    {
        value.boostDuration = key->GetFloat();
        return true;
    }
    if (name == "boostdelay")
    {
        value.boostDelay = key->GetFloat();
        return true;
    }
    if (name == "boostmaxspeed")
    {
        value.boostMaxSpeed = key->GetFloat();
        return true;
    }
    if (name == "autobrakespeedgain")
    {
        value.autobrakeSpeedGain = key->GetFloat();
        return true;
    }
    if (name == "autobrakespeedfactor")
    {
        value.autobrakeSpeedFactor = key->GetFloat();
        return true;
    }
    if (name == "torqueboost")
    {
        value.torqueBoost = key->GetInt();
        return true;
    }
    if (name == "isautotransmission")
    {
        value.isAutoTransmission = key->GetInt();
        return true;
    }
    return false;
}

void Parse(KeyValues *root, vehicleparams_t &vehicle, IVPhysicsKeyHandler *handler)
{
    auto unknown = [&](KeyValues *key) {
        if (handler)
            handler->ParseKeyValue(&vehicle, key->GetName(), key->GetString());
    };
    auto fields = [&](KeyValues *block, auto &target) {
        for (auto *key = block->GetFirstSubKey(); key; key = key->GetNextKey())
            if (!Read(key, target))
                unknown(key);
    };
    for (auto *block = root->GetFirstSubKey(); block; block = block->GetNextKey())
    {
        const auto name = Lower(block->GetName());
        if (name == "body")
            fields(block, vehicle.body);
        else if (name == "steering")
            fields(block, vehicle.steering);
        else if (name == "wheelsperaxle")
            vehicle.wheelsPerAxle = block->GetInt();
        else if (name == "engine")
        {
            for (auto *key = block->GetFirstSubKey(); key; key = key->GetNextKey())
            {
                const auto field = Lower(key->GetName());
                if (field == "gear")
                {
                    if (vehicle.engine.gearCount >= VEHICLE_MAX_GEAR_COUNT)
                        throw std::runtime_error("Vehicle gear count exceeds SDK capacity");
                    vehicle.engine.gearRatio[vehicle.engine.gearCount++] = key->GetFloat();
                }
                else if (field == "boost")
                {
                    for (auto *boost = key->GetFirstSubKey(); boost; boost = boost->GetNextKey())
                    {
                        const auto option = Lower(boost->GetName());
                        if (option == "force")
                            vehicle.engine.boostForce = boost->GetFloat();
                        else if (option == "duration")
                            vehicle.engine.boostDuration = boost->GetFloat();
                        else if (option == "delay")
                            vehicle.engine.boostDelay = boost->GetFloat();
                        else if (option == "maxspeed")
                            vehicle.engine.boostMaxSpeed = boost->GetFloat();
                        else if (option == "torqueboost")
                            vehicle.engine.torqueBoost = boost->GetInt() != 0;
                        else
                            unknown(boost);
                    }
                }
                else if (!Read(key, vehicle.engine))
                    unknown(key);
            }
        }
        else if (name == "axle")
        {
            if (vehicle.axleCount >= VEHICLE_MAX_AXLE_COUNT)
                throw std::runtime_error("Vehicle axle count exceeds SDK capacity");
            auto &axle = vehicle.axles[vehicle.axleCount++];
            for (auto *key = block->GetFirstSubKey(); key; key = key->GetNextKey())
            {
                const auto field = Lower(key->GetName());
                if (field == "wheel")
                    fields(key, axle.wheels);
                else if (field == "suspension")
                    fields(key, axle.suspension);
                else if (field == "torquefactor")
                    axle.torqueFactor = key->GetFloat();
                else if (field == "brakefactor")
                    axle.brakeFactor = key->GetFloat();
                else
                {
                    Vector *value = field == "offset"                 ? &axle.offset
                                    : field == "wheeloffset"          ? &axle.wheelOffset
                                    : field == "raytracecenteroffset" ? &axle.raytraceCenterOffset
                                    : field == "raytraceoffset"       ? &axle.raytraceOffset
                                                                      : nullptr;
                    if (value)
                    {
                        if (std::sscanf(key->GetString(), "%f %f %f", &value->x, &value->y, &value->z) != 3)
                            throw std::runtime_error("Invalid vehicle axle vector");
                    }
                    else
                        unknown(key);
                }
            }
        }
        else
            unknown(block);
    }
}
} // namespace VehicleParameters
