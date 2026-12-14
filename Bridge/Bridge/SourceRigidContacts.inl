// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 快照复制真实接触流；不会制造地面接触或用包围盒替代碰撞结果。
// Snapshots copy actual contacts, never invented ground contacts or AABB substitutes.
class FrictionSnapshot final : public IPhysicsFrictionSnapshot
{
    Object &owner;
    std::vector<BlueRigidContact> contacts;
    std::set<size_t> marked;
    size_t cursor = 0;
    const BlueRigidContact &Current()
    {
        if (!IsValid())
            throw std::runtime_error("Invalid friction snapshot cursor");
        return contacts[cursor];
    }

  public:
    explicit FrictionSnapshot(Object &value) : owner(value)
    {
        uint32_t count = 0;
        const auto &query = BlueWorldServiceBinding::Acquire<BlueRigidContactQueryAPI>(
            "BlueEngine_GetRigidContactQueryAPI", 1);
        std::array<BlueRigidContact, 16> small;
        auto status = query.ReadForBody(owner.environment, owner.handle, small.data(), uint32_t(small.size()), &count);
        if (status != R::Ok && status != R::BufferTooSmall)
            Need(status, "Count real rigid contacts");
        if (status == R::BufferTooSmall)
        {
            contacts.resize(count);
            Need(query.ReadForBody(owner.environment, owner.handle, contacts.data(), count, &count),
                 "Read real body contacts");
        }
        else
            contacts.assign(small.begin(), small.begin() + count);
        std::erase_if(contacts, [&](const auto &contact) {
            auto *a = owner.lookup ? owner.lookup(contact.first) : nullptr;
            auto *b = owner.lookup ? owner.lookup(contact.second) : nullptr;
            return !a || !b || a->IsTrigger() || b->IsTrigger();
        });
    }
    bool IsValid() override
    {
        if (cursor >= contacts.size() || !owner.lookup)
            return false;
        return owner.lookup(contacts[cursor].first) && owner.lookup(contacts[cursor].second);
    }
    IPhysicsObject *GetObject(int index) override
    {
        const auto &contact = Current();
        if (index == 0)
            return &owner;
        if (index == 1)
            return owner.lookup(contact.first == owner.handle ? contact.second : contact.first);
        throw std::invalid_argument("Invalid contact side");
    }
    int GetMaterial(int index) override
    {
        return GetObject(index)->GetMaterialIndex();
    }
    void GetContactPoint(Vector &output) override
    {
        output = Source(Current().position);
    }
    void GetSurfaceNormal(Vector &output) override
    {
        const auto &contact = Current();
        output = Source(contact.normal) * (contact.first == owner.handle ? 1.f : -1.f);
    }
    float GetNormalForce() override
    {
        return Current().normalForce;
    }
    float GetEnergyAbsorbed() override
    {
        return Current().energy;
    }
    void RecomputeFriction() override
    {
        Current();
        for (int i = 0; i < 2; ++i)
            GetObject(i)->RecheckContactPoints();
    }
    void ClearFrictionForce() override
    {
        Need(Native().ContactEdit(owner.environment, Current().token, 0),
             "Clear real cached friction impulse");
    }
    void MarkContactForDelete() override
    {
        Current();
        marked.insert(cursor);
    }
    void DeleteAllMarkedContacts(bool wake) override
    {
        for (auto index : marked)
        {
            cursor = index;
            if (IsValid())
            {
                Need(Native().ContactEdit(owner.environment, Current().token, 1),
                     "Invalidate real contact cache");
                if (wake)
                    for (int side = 0; side < 2; ++side)
                        GetObject(side)->Wake();
            }
        }
        marked.clear();
        cursor = contacts.size();
    }
    void NextFrictionData() override
    {
        if (cursor < contacts.size())
            ++cursor;
    }
    float GetFrictionCoefficient() override
    {
        return Current().friction;
    }
};
IPhysicsFrictionSnapshot *Object::CreateFrictionSnapshot()
{
    return new FrictionSnapshot(*this);
}
bool Object::GetContactPoint(Vector *point, IPhysicsObject **other) const
{
    FrictionSnapshot snapshot(*const_cast<Object *>(this));
    if (!snapshot.IsValid())
    {
        if (other)
            *other = nullptr;
        return false;
    }
    if (point)
        snapshot.GetContactPoint(*point);
    if (other)
        *other = snapshot.GetObject(1);
    return true;
}
