// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "bsptreedata.h"
#include "SourceWorldBrushInfo.h"
namespace BlueSource
{
bool WorldLeavesForSphere(const Vector &, float, CUtlVector<int> *);
bool WorldLeavesForRay(const Ray_t &, CUtlVector<int> *);
} // namespace BlueSource
namespace
{
class ClientWorldQuery final : public ISpatialQuery
{
  public:
    int LeafCount() const override
    {
        return BlueSource::WorldLeafCount();
    }
    bool EnumerateLeavesAtPoint(const Vector &point, ISpatialLeafEnumerator *enumerator,
                                intp context) override
    {
        if (!enumerator)
            return false;
        int leaf = -1;
        return BlueSource::QueryWorldLeaf(point, &leaf, nullptr) &&
               enumerator->EnumerateLeaf(leaf, context);
    }
    bool EnumerateLeavesInBox(const Vector &mins, const Vector &maxs,
                              ISpatialLeafEnumerator *enumerator, intp context) override
    {
        if (!enumerator)
            return false;
        CUtlVector<int> leaves;
        if (!BlueSource::GetWorldLeavesInAABB(mins, maxs, &leaves))
            return false;
        for (int n = 0; n < leaves.Count(); ++n)
            if (!enumerator->EnumerateLeaf(leaves[n], context))
                return false;
        return true;
    }
    bool EnumerateLeavesInSphere(const Vector &center, float radius,
                                 ISpatialLeafEnumerator *enumerator, intp context) override
    {
        if (!std::isfinite(radius) || radius < 0)
            return false;
        if (!enumerator)
            return false;
        CUtlVector<int> leaves;
        if (!BlueSource::WorldLeavesForSphere(center, radius, &leaves))
            return false;
        for (int n = 0; n < leaves.Count(); ++n)
            if (!enumerator->EnumerateLeaf(leaves[n], context))
                return false;
        return true;
    }
    bool EnumerateLeavesAlongRay(const Ray_t &ray, ISpatialLeafEnumerator *enumerator,
                                 intp context) override
    {
        if (!enumerator)
            return false;
        CUtlVector<int> leaves;
        if (!BlueSource::WorldLeavesForRay(ray, &leaves))
            return false;
        for (int n = 0; n < leaves.Count(); ++n)
            if (!enumerator->EnumerateLeaf(leaves[n], context))
                return false;
        return true;
    }
};
ClientWorldQuery worldQuery;
} // namespace
