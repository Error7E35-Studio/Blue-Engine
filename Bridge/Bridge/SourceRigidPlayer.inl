// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 玩家碰撞影子使用真实 Jolt 刚体，目标由 Source 的玩家移动逻辑给出。
// Player collision shadows use real Jolt bodies, driven by Source movement targets.
namespace RigidPhysics
{
class Player final : public IPhysicsPlayerController
{
  public:
    Object *body = nullptr;
    Object *ground = nullptr;
    IPhysicsPlayerControllerEvent *events = nullptr;
    Vector target{0, 0, 0}, desired{0, 0, 0}, maximum{1e9f, 1e9f, 1e9f}, lastImpulse{0, 0, 0};
    float arrival = 0, pushMass = 350, pushSpeed = 50;
    bool updated = false, onGround = false, originalGravity = false;
    bool addedPlayerFlag = false;
    uint32_t steps = 0;
    explicit Player(Object *object)
    {
        SetObject(object);
    }
    ~Player()
    {
        SetObject(nullptr);
    }
    void SetObject(IPhysicsObject *object) override
    {
        auto *next = dynamic_cast<Object *>(object);
        if (object && !next)
            throw std::invalid_argument("Foreign player shadow body");
        if (body == next)
            return;
        if (body)
        {
            body->EnableGravity(originalGravity);
            if (addedPlayerFlag)
                body->SetCallbackFlags(body->GetCallbackFlags() & ~CALLBACK_IS_PLAYER_CONTROLLER);
        }
        addedPlayerFlag = false;
        body = next;
        ground = nullptr;
        updated = false;
        lastImpulse.Init();
        if (body)
        {
            addedPlayerFlag = (body->GetCallbackFlags() & CALLBACK_IS_PLAYER_CONTROLLER) == 0;
            body->SetCallbackFlags(body->GetCallbackFlags() | CALLBACK_IS_PLAYER_CONTROLLER);
            originalGravity = body->IsGravityEnabled();
            body->EnableGravity(false);
            body->GetPosition(&target, nullptr);
        }
    }
    void Update(const Vector &position, const Vector &velocity, float seconds, bool grounded,
                IPhysicsObject *support) override
    {
        if (!position.IsValid() || !velocity.IsValid() || !std::isfinite(seconds) || seconds < 0)
            throw std::invalid_argument("Invalid player shadow target");
        target = position;
        desired = velocity;
        arrival = seconds;
        onGround = grounded;
        ground = dynamic_cast<Object *>(support);
        updated = true;
        if (body)
            body->Wake();
    }
    void SetEventHandler(IPhysicsPlayerControllerEvent *handler) override
    {
        events = handler;
    }
    bool IsInContact() override
    {
        if(!body||!body->IsCollisionEnabled())return false;
        std::unique_ptr<IPhysicsFrictionSnapshot> contacts(body->CreateFrictionSnapshot());
        for(;contacts->IsValid();contacts->NextFrictionData()){
            auto *other=dynamic_cast<Object*>(contacts->GetObject(1));
            // World support and the player's alternate hull are not externally
            // simulated props. Feeding those servo velocities back accelerates
            // the game player even after the movement command has stopped.
            if(other&&other->IsCollisionEnabled()&&other->IsMotionEnabled()&&!other->shadow&&(!body->gameData||other->gameData!=body->gameData))return true;
        }
        return false;
    }
    void MaxSpeed(const Vector &speed) override
    {
        if (!speed.IsValid() || speed.x < 0 || speed.y < 0 || speed.z < 0)
            throw std::invalid_argument("Invalid player speed limit");
        maximum = speed;
    }
    int GetShadowPosition(Vector *position, QAngle *angles) override
    {
        if (!body)
            return 0;
        body->GetPosition(position, angles);
        return int((std::min)(steps, uint32_t(INT_MAX)));
    }
    void StepUp(float height) override
    {
        if (!std::isfinite(height))
            throw std::invalid_argument("Invalid player step height");
        if (body)
        {
            Vector p;
            QAngle a;
            body->GetPosition(&p, &a);
            p.z += height;
            target.z += height;
            body->SetPosition(p, a, true);
        }
    }
    void Jump() override
    {
        onGround = false;
        ground = nullptr;
        if (body)
            body->Wake();
    }
    void GetShadowVelocity(Vector *velocity) override
    {
        if (velocity)
        {
            velocity->Init();
            if (body)
            {
                body->GetVelocity(velocity, nullptr);
                if (onGround && ground && ground != body)
                {
                    Vector position, base;
                    body->GetPosition(&position, nullptr);
                    ground->GetVelocityAtPoint(position, &base);
                    *velocity -= base;
                }
            }
        }
    }
    IPhysicsObject *GetObject() override
    {
        return body;
    }
    void GetLastImpulse(Vector *out) override
    {
        if (out)
            *out = lastImpulse;
    }
    void SetPushMassLimit(float limit) override
    {
        if (!std::isfinite(limit) || limit < 0)
            throw std::invalid_argument("Invalid player push mass");
        pushMass = limit;
    }
    void SetPushSpeedLimit(float limit) override
    {
        if (!std::isfinite(limit) || limit < 0)
            throw std::invalid_argument("Invalid player push speed");
        pushSpeed = limit;
    }
    float GetPushMassLimit() override
    {
        return pushMass;
    }
    float GetPushSpeedLimit() override
    {
        return pushSpeed;
    }
    bool WasFrozen() override
    {
        return body && updated && body->IsAsleep();
    }
    Vector before{0, 0, 0};
    void Before(float seconds)
    {
        lastImpulse.Init();
        if (!body || !updated || seconds <= 0)
            return;
        Vector position;
        body->GetPosition(&position, nullptr);
        body->GetVelocity(&before, nullptr);
        // A contact veto prevents large position recovery, not ordinary steering:
        // otherwise the last commanded velocity persists when the player touches a prop.
        if ((target - position).LengthSqr() > 24.f * 24.f &&
            (!events || events->ShouldMoveTo(body, target)))
        {
            QAngle angles;
            body->GetPosition(nullptr, &angles);
            body->SetPosition(target, angles, true);
            position = target;
        }
        Vector base(0, 0, 0);
        if (onGround && ground && ground != body)
            ground->GetVelocityAtPoint(position, &base);
        const Vector wanted = (target - position) / (std::max)(seconds, arrival) - base;
        Vector velocity(0, 0, wanted.z);
        for (int c = 0; c < 2; ++c)
        {
            const float budget = std::abs(desired[c]);
            velocity[c] = budget > 0 ? before[c] - base[c] +
                (std::clamp)(wanted[c] - (before[c] - base[c]), -budget, budget) : 0;
        }
        for (int c = 0; c < 3; ++c)
            velocity[c] = (std::clamp)(velocity[c], -maximum[c], maximum[c]);
        velocity += base;
        Vector point;
        IPhysicsObject *touched = nullptr;
        if (body->GetContactPoint(&point, &touched) && touched && !touched->IsStatic())
        {
            if (touched->GetMass() > pushMass)
            {
                Vector normal = position - point;
                VectorNormalize(normal);
                const float into = DotProduct(velocity, normal);
                if (into < 0)
                    velocity -= normal * into;
            }
            else
            {
                const float speed = velocity.Length();
                if (speed > pushSpeed && speed > 0)
                    velocity *= pushSpeed / speed;
            }
        }
        // The SDK stress calculation consumes delta-V and applies mass/dt itself.
        lastImpulse = velocity - before;
        body->SetVelocity(&velocity, nullptr);
        arrival = (std::max)(0.f, arrival - seconds);
    }
    void After()
    {
        if (body && updated)
        {
            ++steps;
        }
    }
};
} // namespace RigidPhysics
