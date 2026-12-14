// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 物理对象只是 ABI 外壳；形状、质量、速度和积分均由原生 Jolt 服务持有。
// SDK objects are ABI shells; native Jolt owns shape, mass, motion and integration.
namespace RigidPhysics
{
constexpr float Pi = 3.14159265358979323846f;
const BlueRigidBodyAPI &Native()
{
    return BlueWorldServiceBinding::Acquire<BlueRigidBodyAPI>("BlueEngine_GetRigidBodyAPI", 1);
}
const BlueRigidJointAPI &JointAPI()
{
    return BlueWorldServiceBinding::Acquire<BlueRigidJointAPI>("BlueEngine_GetRigidJointAPI", 1);
}
void Blue(const Vector &value, float *result)
{
    result[0] = value.x;
    result[1] = -value.y;
    result[2] = value.z;
}
Vector Source(const float *value)
{
    return Vector(value[0], -value[1], value[2]);
}
void Angular(const Vector &value, float *result)
{
    result[0] = -value.x * Pi / 180;
    result[1] = value.y * Pi / 180;
    result[2] = -value.z * Pi / 180;
}
Vector SourceAngular(const float *value)
{
    return Vector(-value[0], value[1], -value[2]) * (180.f / Pi);
}
void Rotation(const QAngle &angles, float *out)
{
    const float p = angles.x * Pi / 360, y = angles.y * Pi / 360, r = angles.z * Pi / 360;
    const float sp = std::sin(p), cp = std::cos(p), sy = std::sin(y), cy = std::cos(y), sr = std::sin(r),
                cr = std::cos(r);
    out[0] = -(sr * cp * cy - cr * sp * sy);
    out[1] = cr * sp * cy + sr * cp * sy;
    out[2] = -(cr * cp * sy - sr * sp * cy);
    out[3] = cr * cp * cy + sr * sp * sy;
}
QAngle Angles(const float *q)
{
    const float x = -q[0], y = q[1], z = -q[2], w = q[3];
    return QAngle(std::asin((std::clamp)(2 * (w * y - z * x), -1.f, 1.f)) * 180 / Pi,
                  std::atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z)) * 180 / Pi,
                  std::atan2(2 * (w * x + y * z), 1 - 2 * (x * x + y * y)) * 180 / Pi);
}
void Matrix(const BlueRigidBodyState &state, matrix3x4_t &matrix)
{
    const float x = -state.rotation[0], y = state.rotation[1], z = -state.rotation[2], w = state.rotation[3];
    matrix[0][0] = 1 - 2 * (y * y + z * z);
    matrix[0][1] = 2 * (x * y - z * w);
    matrix[0][2] = 2 * (x * z + y * w);
    matrix[1][0] = 2 * (x * y + z * w);
    matrix[1][1] = 1 - 2 * (x * x + z * z);
    matrix[1][2] = 2 * (y * z - x * w);
    matrix[2][0] = 2 * (x * z - y * w);
    matrix[2][1] = 2 * (y * z + x * w);
    matrix[2][2] = 1 - 2 * (x * x + y * y);
    const auto p = Source(state.position);
    for (int i = 0; i < 3; ++i)
        matrix[i][3] = p[i];
}
QAngle MatrixAngles(const matrix3x4_t &m)
{
    return QAngle(std::atan2(-m[2][0], std::sqrt(m[0][0] * m[0][0] + m[1][0] * m[1][0])) * 180 / Pi,
                  std::atan2(m[1][0], m[0][0]) * 180 / Pi, std::atan2(m[2][1], m[2][2]) * 180 / Pi);
}
void Rotate(const Vector &input, const BlueRigidBodyState &state, Vector &output, bool inverse)
{
    matrix3x4_t m;
    Matrix(state, m);
    for (int i = 0; i < 3; ++i)
        output[i] = inverse ? m[0][i] * input.x + m[1][i] * input.y + m[2][i] * input.z
                            : m[i][0] * input.x + m[i][1] * input.y + m[i][2] * input.z;
}
class Object final : public IPhysicsObject
{
  public:
    BlueRigidEnvironment environment = nullptr;
    IPhysicsEnvironment *owner = nullptr;
    uint64_t handle = 0;
    mutable BlueRigidBodyState snapshot{};
    bool *inSimulation = nullptr;
    void *gameData = nullptr;
    uint16_t gameFlags = 0, gameIndex = 0, callbacks = 0;
    const CPhysCollide *collide = nullptr;
    std::string name;
    int material = 0;
    float radius = 0, linearDamping = 0, angularDamping = 0, linearDrag = 0, angularDrag = 0, buoyancy = 1;
    bool drag = true, fluid = false, servoReported = false;
    IPhysicsShadowController *shadow = nullptr;
    std::function<Object *(uint64_t)> lookup;
    ~Object()
    {
        if (!handle)
            return;
        const auto result = Native().DestroyBody(environment, handle);
        if (result != R::Ok)
        {
            const auto message = std::string("Destroy rigid body ") + name +
                                 ": native status=" + std::to_string(uint32_t(result));
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "VPhysics cleanup", message.c_str());
        }
    }
    BlueRigidBodyState Read() const
    {
        if (!inSimulation || !*inSimulation)
            Need(Native().ReadBody(environment, handle, &snapshot), "Read native rigid body");
        return snapshot;
    }
    void Refresh()
    {
        Need(Native().ReadBody(environment, handle, &snapshot), "Synchronize rigid body");
    }
    void Write(uint32_t fields)
    {
        Need(Native().WriteBody(environment, handle, fields, &snapshot), "Update native rigid body");
    }
    void Option(uint32_t flag, bool enable)
    {
        if (enable)
            snapshot.flags |= flag;
        else
            snapshot.flags &= ~flag;
        Write(BlueRigidOptions);
    }
    void Damping()
    {
        snapshot.linearDamping = (std::max)(0.f, linearDamping + (drag ? linearDrag : 0));
        snapshot.angularDamping = (std::max)(0.f, angularDamping + (drag ? angularDrag : 0));
        Write(BlueRigidProperties);
    }
    bool IsStatic() const override
    {
        return (snapshot.flags & BlueRigidStatic) != 0;
    }
    bool IsAsleep() const override
    {
        return !Read().active;
    }
    bool IsTrigger() const override
    {
        return (snapshot.flags & BlueRigidSensor) != 0;
    }
    bool IsFluid() const override
    {
        return fluid;
    }
    bool IsHinged() const override
    {
        return false;
    }
    bool IsCollisionEnabled() const override
    {
        return (snapshot.flags & BlueRigidCollision) != 0;
    }
    bool IsGravityEnabled() const override
    {
        return (snapshot.flags & BlueRigidGravity) != 0;
    }
    bool IsDragEnabled() const override
    {
        return drag;
    }
    bool IsMotionEnabled() const override
    {
        return !IsStatic() && (snapshot.flags & BlueRigidMotion) != 0;
    }
    bool IsMoveable() const override
    {
        return IsMotionEnabled();
    }
    bool IsAttachedToConstraint(bool bExternalOnly) const override
    {
        return false;
    }
    void EnableCollisions(bool enable) override
    {
        Option(BlueRigidCollision, enable);
    }
    void EnableGravity(bool enable) override
    {
        Option(BlueRigidGravity, enable);
    }
    void EnableDrag(bool enable) override
    {
        drag = enable;
        Damping();
    }
    void EnableMotion(bool enable) override
    {
        Option(BlueRigidMotion, enable);
    }
    void SetGameData(void *pGameData) override
    {
        gameData = pGameData;
    }
    void *GetGameData(void) const override
    {
        return gameData;
    }
    void SetGameFlags(unsigned short userFlags) override
    {
        gameFlags = userFlags;
    }
    unsigned short GetGameFlags(void) const override
    {
        return gameFlags;
    }
    void SetGameIndex(unsigned short gameIndex) override
    {
        this->gameIndex = gameIndex;
    }
    unsigned short GetGameIndex(void) const override
    {
        return this->gameIndex;
    }
    void SetCallbackFlags(unsigned short callbackflags) override
    {
        this->callbacks = callbackflags;
    }
    unsigned short GetCallbackFlags(void) const override
    {
        return callbacks;
    }
    void Wake(void) override
    {
        Write(BlueRigidWake);
    }
    void Sleep(void) override
    {
        Write(BlueRigidSleep);
    }
    void RecheckCollisionFilter() override
    {
        Write(BlueRigidOptions);
    }
    void RecheckContactPoints() override
    {
        Write(BlueRigidOptions);
    }
    void SetMass(float mass) override
    {
        if (!std::isfinite(mass) || mass <= 0)
            throw std::invalid_argument("Invalid mass");
        snapshot.mass = mass;
        Write(BlueRigidProperties);
    }
    float GetMass(void) const override
    {
        return IsStatic() ? 0.f : Read().mass;
    }
    float GetInvMass(void) const override
    {
        return GetMass() > 0 ? 1.f / GetMass() : 0;
    }
    Vector GetInertia(void) const override
    {
        const auto value = Read();
        return Vector(value.inertia[0], value.inertia[1], value.inertia[2]);
    }
    Vector GetInvInertia(void) const override
    {
        auto v = GetInertia();
        for (int i = 0; i < 3; ++i)
            v[i] = v[i] > 0 ? 1.f / v[i] : 0;
        return v;
    }
    void SetInertia(const Vector &inertia) override
    {
        for (int i = 0; i < 3; ++i)
            snapshot.inertia[i] = inertia[i];
        Write(BlueRigidInertia);
    }
    void SetDamping(const float *speed, const float *rot) override
    {
        if (speed)
            linearDamping = *speed;
        if (rot)
            angularDamping = *rot;
        Damping();
    }
    void GetDamping(float *speed, float *rot) const override
    {
        if (speed)
            *speed = linearDamping;
        if (rot)
            *rot = angularDamping;
    }
    void SetDragCoefficient(float *pDrag, float *pAngularDrag) override
    {
        if (pDrag)
            linearDrag = *pDrag;
        if (pAngularDrag)
            angularDrag = *pAngularDrag;
        Damping();
    }
    void SetBuoyancyRatio(float ratio) override
    {
        buoyancy = ratio;
    }
    int GetMaterialIndex() const override
    {
        return material;
    }
    void SetMaterialIndex(int materialIndex) override
    {
        material = materialIndex;
        BlueContactMaterial value{};
        value.size = sizeof(value);
        Need(API().ReadSurface(material, &value), "Read rigid contact material");
        snapshot.friction = value.physics[0];
        snapshot.restitution = value.physics[1];
        Write(BlueRigidProperties);
        if (shadow) shadow->ObjectMaterialChanged(materialIndex);
    }
    unsigned int GetContents() const override
    {
        return snapshot.contents;
    }
    void SetContents(unsigned int contents) override
    {
        snapshot.contents = contents;
        Write(BlueRigidOptions);
    }
    float GetSphereRadius() const override
    {
        return radius;
    }
    float GetEnergy() const override
    {
        const auto value = Read();
        float energy = 0;
        for (int i = 0; i < 3; ++i)
            energy += value.mass * value.velocity[i] * value.velocity[i] +
                      value.inertia[i] * value.angularVelocity[i] * value.angularVelocity[i];
        return .5f * energy;
    }
    Vector GetMassCenterLocalSpace() const override
    {
        return Source(Read().center);
    }
    void SetPosition(const Vector &worldPosition, const QAngle &angles, bool isTeleport) override
    {
        Blue(worldPosition, snapshot.position);
        Rotation(angles, snapshot.rotation);
        Write(BlueRigidPose);
        if (!IsStatic())
            Wake();
    }
    void SetPositionMatrix(const matrix3x4_t &matrix, bool isTeleport) override
    {
        QAngle angles = MatrixAngles(matrix);
        SetPosition(Vector(matrix[0][3], matrix[1][3], matrix[2][3]), angles, isTeleport);
    }
    void GetPosition(Vector *worldPosition, QAngle *angles) const override
    {
        const auto value = Read();
        if (worldPosition)
            *worldPosition = Source(value.position);
        if (angles)
            *angles = Angles(value.rotation);
    }
    void GetPositionMatrix(matrix3x4_t *positionMatrix) const override
    {
        if (positionMatrix)
            Matrix(Read(), *positionMatrix);
    }
    void SetVelocity(const Vector *velocity, const AngularImpulse *angularVelocity) override
    {
        // Refresh once, before writing either component. Rotate must not read back
        // the old native velocity over the newly supplied linear velocity.
        const auto current = Read();
        if (velocity)
            Blue(*velocity, snapshot.velocity);
        if (angularVelocity)
        {
            Vector world;
            Rotate(*angularVelocity, current, world, false);
            Angular(world, snapshot.angularVelocity);
        }
        Write(BlueRigidVelocity);
        Wake();
    }
    void SetVelocityInstantaneous(const Vector *velocity, const AngularImpulse *angularVelocity) override
    {
        SetVelocity(velocity, angularVelocity);
    }
    void GetVelocity(Vector *velocity, AngularImpulse *angularVelocity) const override
    {
        const auto value = Read();
        if (velocity)
            *velocity = Source(value.velocity);
        if (angularVelocity)
        {
            const auto world = SourceAngular(value.angularVelocity);
            Rotate(world, value, *angularVelocity, true);
        }
    }
    void AddVelocity(const Vector *velocity, const AngularImpulse *angularVelocity) override
    {
        Vector v, a;
        GetVelocity(&v, &a);
        if (velocity)
            v += *velocity;
        if (angularVelocity)
            a += *angularVelocity;
        SetVelocity(&v, &a);
    }
    void GetVelocityAtPoint(const Vector &worldPosition, Vector *pVelocity) const override
    {
        const auto value = Read();
        const auto delta = worldPosition - Source(value.position);
        const auto angular = SourceAngular(value.angularVelocity) * (Pi / 180.f);
        Vector cross;
        CrossProduct(angular, delta, cross);
        if (pVelocity)
            *pVelocity = Source(value.velocity) + cross;
    }
    void GetImplicitVelocity(Vector *velocity, AngularImpulse *angularVelocity) const override
    {
        GetVelocity(velocity, angularVelocity);
    }
    void LocalToWorld(Vector *worldPosition, const Vector &localPosition) const override
    {
        if (worldPosition)
        {
            Rotate(localPosition, Read(), *worldPosition, false);
            *worldPosition += Source(Read().position);
        }
    }
    void WorldToLocal(Vector *localPosition, const Vector &worldPosition) const override
    {
        if (localPosition)
            Rotate(worldPosition - Source(Read().position), Read(), *localPosition, true);
    }
    void LocalToWorldVector(Vector *worldVector, const Vector &localVector) const override
    {
        if (worldVector)
            Rotate(localVector, Read(), *worldVector, false);
    }
    void WorldToLocalVector(Vector *localVector, const Vector &worldVector) const override
    {
        if (localVector)
            Rotate(worldVector, Read(), *localVector, true);
    }
    void ApplyForceCenter(const Vector &forceVector) override
    {
        float force[3];
        Blue(forceVector, force);
        Need(Native().Impulse(environment, handle, force, nullptr, nullptr), "Apply rigid impulse");
    }
    void ApplyForceOffset(const Vector &forceVector, const Vector &worldPosition) override
    {
        float force[3], point[3];
        Blue(forceVector, force);
        Blue(worldPosition, point);
        Need(Native().Impulse(environment, handle, force, nullptr, point), "Apply offset impulse");
    }
    void ApplyTorqueCenter(const AngularImpulse &torque) override
    {
        float value[3];
        Angular(torque, value);
        Need(Native().Impulse(environment, handle, nullptr, value, nullptr), "Apply angular impulse");
    }
    void CalculateForceOffset(const Vector &forceVector, const Vector &worldPosition, Vector *centerForce,
                              AngularImpulse *centerTorque) const override
    {
        if (centerForce)
            *centerForce = forceVector;
        if (centerTorque)
        {
            Vector torque;
            CrossProduct(worldPosition - Source(Read().position), forceVector, torque);
            *centerTorque = torque * (180.f / Pi);
        }
    }
    void CalculateVelocityOffset(const Vector &forceVector, const Vector &worldPosition,
                                 Vector *centerVelocity, AngularImpulse *centerAngularVelocity) const override
    {
        if (centerVelocity)
            *centerVelocity = forceVector * GetInvMass();
        if (centerAngularVelocity)
        {
            Vector torque;
            CalculateForceOffset(forceVector, worldPosition, nullptr, &torque);
            const auto inverse = GetInvInertia();
            for (int i = 0; i < 3; ++i)
                (*centerAngularVelocity)[i] = torque[i] * inverse[i];
        }
    }
    float CalculateLinearDrag(const Vector &unitDirection) const override
    {
        return drag ? linearDrag : 0;
    }
    float CalculateAngularDrag(const Vector &objectSpaceRotationAxis) const override
    {
        return drag ? angularDrag : 0;
    }
    bool GetContactPoint(Vector *contactPoint, IPhysicsObject **contactObject) const override;
    void SetShadow(float maxSpeed, float maxAngularSpeed, bool allowPhysicsMovement,
                   bool allowPhysicsRotation) override;
    void UpdateShadow(const Vector &targetPosition, const QAngle &targetAngles, bool tempDisableGravity,
                      float timeOffset) override;
    int GetShadowPosition(Vector *position, QAngle *angles) const override;
    IPhysicsShadowController *GetShadowController(void) const override
    {
        return shadow;
    }
    void RemoveShadowController() override;
    float ComputeShadowControl(const hlshadowcontrol_params_t &params, float secondsToArrival,
                               float dt) override
    {
        if(!servoReported){servoReported=true;
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info,"VPhysics",("[GrabServo] controlling "+name).c_str());}
        BlueRigidServo servo{}; servo.size=sizeof(servo);
        Blue(params.targetPosition,servo.position); Rotation(params.targetRotation,servo.rotation);
        servo.maxSpeed=params.maxSpeed;servo.maxDampingSpeed=params.maxDampSpeed;
        servo.maxAngularSpeed=params.maxAngular*Pi/180.f;
        servo.maxAngularDampingSpeed=params.maxDampAngular*Pi/180.f;
        servo.damping=params.dampFactor;servo.teleportDistance=params.teleportDistance;
        float remaining=0;
        Need(JointAPI().Servo(environment,handle,&servo,secondsToArrival,dt,&remaining),
             "Apply native rigid-body target servo");
        return remaining;
    }
    const CPhysCollide *GetCollide(void) const override
    {
        return collide;
    }
    const char *GetName() const override
    {
        return name.c_str();
    }
    void BecomeTrigger() override
    {
        Option(BlueRigidSensor, true);
    }
    void RemoveTrigger() override
    {
        Option(BlueRigidSensor, false);
    }
    void BecomeHinged(int localAxis) override
    {
        Unsupported("IPhysicsObject::BecomeHinged");
    }
    void RemoveHinged() override
    {
        Unsupported("IPhysicsObject::RemoveHinged");
    }
    IPhysicsFrictionSnapshot *CreateFrictionSnapshot() override;
    void DestroyFrictionSnapshot(IPhysicsFrictionSnapshot *pSnapshot) override
    {
        delete pSnapshot;
    }
    void OutputDebugInfo() const override
    {
        char text[256];
        const auto value = Read();
        std::snprintf(text, sizeof(text), "Rigid body %s: pos=(%.2f,%.2f,%.2f), active=%u", name.c_str(),
                      value.position[0], value.position[1], value.position[2], value.active);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "VPhysics", text);
    }
};
#include "SourceRigidContacts.inl"
} // namespace RigidPhysics
