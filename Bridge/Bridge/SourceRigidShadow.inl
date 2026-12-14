// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source controller shells and coordinate conversion stay in Bridge.
// Native Blue/Jolt services own body state, integration and contacts.
namespace RigidPhysics {
class Shadow final : public IPhysicsShadowController {
public:
    Object *body;
    bool translation, rotation, physical = false, updated = false, temporaryGravity = false;
    bool materialOverride = false, applyingMaterial = false;
    uint32_t originalFlags, steps = 0;
    int originalMaterial, shadowMaterial = -1;
    Vector target, impulse{0,0,0};
    QAngle targetAngles;
    float remaining = 0, lastOffset = 0, speed = 1e4f, angularSpeed = 1e4f, teleport = 0;
    Shadow(Object *object, bool move, bool rotate) : body(object), translation(move), rotation(rotate),
        originalFlags(object->Read().flags), originalMaterial(object->material) {
        body->GetPosition(&target, &targetAngles);
        Mode();
        body->shadow = this;
    }
    ~Shadow() { Detach(); }
    void Mode() {
        if (!body) return;
        body->Refresh();
        body->snapshot.flags |= BlueRigidMotion;
        if (!physical && !translation && !rotation) body->snapshot.flags |= BlueRigidKinematic;
        else body->snapshot.flags &= ~BlueRigidKinematic;
        body->Write(BlueRigidOptions);
        body->Wake();
    }
    void Detach() {
        if (!body) return;
        body->Refresh();
        constexpr uint32_t mask = BlueRigidMotion | BlueRigidKinematic | BlueRigidGravity;
        body->snapshot.flags = (body->snapshot.flags & ~mask) | (originalFlags & mask);
        body->Write(BlueRigidOptions);
        if (materialOverride) { materialOverride = false; body->SetMaterialIndex(originalMaterial); }
        body->shadow = nullptr;
        body = nullptr;
        impulse.Init();
    }
    void Update(const Vector &position, const QAngle &angles, float offset) override {
        if (!position.IsValid() || !angles.IsValid() || !std::isfinite(offset) || offset < 0)
            throw std::invalid_argument("Invalid shadow target");
        target = position; targetAngles = angles; remaining = lastOffset = offset; updated = true;
        if (body) {
            if (!physical && offset == 0) {
                body->SetPosition(position, angles, true);
                const Vector zero(0,0,0); body->SetVelocity(&zero, &zero);
            }
            body->Wake();
        }
    }
    void MaxSpeed(float linear, float angular) override {
        if (!std::isfinite(linear) || !std::isfinite(angular) || linear < 0 || angular < 0)
            throw std::invalid_argument("Invalid shadow speed limits");
        speed = linear; angularSpeed = angular;
    }
    void StepUp(float height) override {
        if (!std::isfinite(height)) throw std::invalid_argument("Invalid shadow step");
        target.z += height;
        if (body) { Vector p; QAngle a; body->GetPosition(&p,&a); p.z += height; body->SetPosition(p,a,true); }
    }
    void SetTeleportDistance(float distance) override {
        if (!std::isfinite(distance) || distance < 0) throw std::invalid_argument("Invalid shadow teleport distance");
        teleport = distance;
    }
    bool AllowsTranslation() override { return translation; }
    bool AllowsRotation() override { return rotation; }
    void SetPhysicallyControlled(bool enabled) override { physical = enabled; Mode(); }
    bool IsPhysicallyControlled() override { return physical; }
    void GetLastImpulse(Vector *out) override { if (out) *out = impulse; }
    void UseShadowMaterial(bool enabled) override {
        if (!body || enabled == materialOverride) return;
        if (!enabled) { materialOverride = false; body->SetMaterialIndex(originalMaterial); return; }
        int32_t index = 0;
        const auto status = API().FindSurface("shadow", &index);
        if (status == R::NotReady) return;
        Need(status, "Find shadow surface material");
        originalMaterial = body->material; shadowMaterial = index; materialOverride = true; applyingMaterial = true;
        body->SetMaterialIndex(index); applyingMaterial = false;
    }
    void ObjectMaterialChanged(int index) override {
        if (applyingMaterial) return;
        originalMaterial = index;
        if (materialOverride && body) {
            applyingMaterial = true; body->SetMaterialIndex(shadowMaterial); applyingMaterial = false;
        }
    }
    float GetTargetPosition(Vector *p, QAngle *a) override { if(p)*p=target;if(a)*a=targetAngles;return lastOffset; }
    float GetTeleportDistance() override { return teleport; }
    void GetMaxSpeed(float *linear, float *angular) override { if(linear)*linear=speed;if(angular)*angular=angularSpeed; }
    void Before(float dt) {
        impulse.Init();
        if (!body || !updated || dt <= 0 || !body->IsMotionEnabled()) return;
        const auto before = body->Read();
        const bool gravity = !temporaryGravity && (originalFlags & BlueRigidGravity) != 0;
        if (body->IsGravityEnabled() != gravity) body->EnableGravity(gravity);
        BlueRigidServo servo{};servo.size=sizeof(servo);
        Blue(target,servo.position);Rotation(targetAngles,servo.rotation);
        servo.maxSpeed=speed;servo.maxDampingSpeed=FLT_MAX;
        servo.maxAngularSpeed=angularSpeed*Pi/180.f;servo.maxAngularDampingSpeed=FLT_MAX;
        servo.damping=1;servo.teleportDistance=teleport;
        // Allowed physical axes retain their actual velocity; only controlled axes are driven.
        if (translation) std::copy_n(before.position,3,servo.position);
        if (rotation) std::copy_n(before.rotation,4,servo.rotation);
        Need(JointAPI().Servo(body->environment,body->handle,&servo,remaining,dt,&remaining),"Advance native shadow controller");
        body->Refresh();
        if (translation) std::copy_n(before.velocity,3,body->snapshot.velocity);
        if (rotation) std::copy_n(before.angularVelocity,3,body->snapshot.angularVelocity);
        if (translation || rotation) body->Write(BlueRigidVelocity);
        impulse = Source(body->snapshot.velocity) - Source(before.velocity);
        ++steps;
    }
    void After() {
        if (body && temporaryGravity && body->IsGravityEnabled() != ((originalFlags & BlueRigidGravity) != 0))
            body->EnableGravity((originalFlags & BlueRigidGravity) != 0);
    }
};
void Object::SetShadow(float maxSpeed, float maxAngularSpeed, bool allowMovement, bool allowRotation) {
    if (!std::isfinite(maxSpeed) || !std::isfinite(maxAngularSpeed) || maxSpeed < 0 || maxAngularSpeed < 0)
        throw std::invalid_argument("Invalid shadow speed limits");
    if (!owner) throw std::runtime_error("Shadow object has no owning environment");
    if (shadow && (shadow->AllowsTranslation()!=allowMovement || shadow->AllowsRotation()!=allowRotation))
        RemoveShadowController();
    if (!shadow) owner->CreateShadowController(this,allowMovement,allowRotation);
    shadow->MaxSpeed(maxSpeed,maxAngularSpeed);
}
void Object::UpdateShadow(const Vector &position,const QAngle &angles,bool disableGravity,float offset) {
    auto controller = dynamic_cast<Shadow*>(shadow);
    if (!controller) throw std::runtime_error("UpdateShadow requires a shadow controller");
    controller->temporaryGravity = disableGravity;
    controller->Update(position,angles,offset);
}
int Object::GetShadowPosition(Vector *position,QAngle *angles) const {
    GetPosition(position,angles);
    auto controller = dynamic_cast<Shadow*>(shadow);
    return controller ? int((std::min)(controller->steps,uint32_t(INT_MAX))) : 0;
}
void Object::RemoveShadowController() {
    if (shadow && owner) owner->DestroyShadowController(shadow);
}
} // namespace RigidPhysics
