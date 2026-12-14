// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueBoxCastAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
    struct InvalidData {};
    void Require(bool condition) { if (!condition) throw InvalidData{}; }
    double Dot(const double* a, const double* b)
    { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
    float Float(double value)
    {
        Require(std::isfinite(value) && std::fabs(value) <= (std::numeric_limits<float>::max)());
        return static_cast<float>(value);
    }

    BlueBoxCastHit Cast(const BlueBoxCastQuery& query)
    {
        Require(query.size == sizeof(query) && query.targetLocalBounds.size == sizeof(BlueEntityBounds));
        BlueBoxCastHit result{}; result.size=sizeof(result); result.fraction=result.exitFraction=1;
        double center[3]{}, half[3]{}, axes[3][3]{}, relative[3]{}, movement[3]{}, movingHalf[3]{};
        for (int row=0; row<3; ++row)
        {
            Require(std::isfinite(query.start[row]) && std::isfinite(query.delta[row]) &&
                std::isfinite(query.halfExtents[row]) && query.halfExtents[row]>=0);
            result.center[row]=Float(static_cast<double>(query.start[row])+query.delta[row]);
            for (float value : query.targetToWorld[row]) Require(std::isfinite(value));
            center[row]=query.targetToWorld[row][3];
            movement[row]=query.delta[row]; movingHalf[row]=query.halfExtents[row];
        }
        for (int axis=0; axis<3; ++axis)
        {
            const double low=query.targetLocalBounds.mins[axis], high=query.targetLocalBounds.maxs[axis];
            Require(std::isfinite(low) && std::isfinite(high) && low<=high);
            const double midpoint=(low+high)*0.5;
            double length2=0;
            for (int row=0; row<3; ++row)
            {
                const double value=query.targetToWorld[row][axis];
                axes[axis][row]=value; length2+=value*value;
                center[row]+=value*midpoint;
            }
            Require(length2>0);
            const double length=std::sqrt(length2);
            half[axis]=(high-low)*0.5*length;
            for (double& value : axes[axis]) value/=length;
        }
        for (int first=0; first<3; ++first)
            for (int second=first+1; second<3; ++second)
                Require(std::fabs(Dot(axes[first],axes[second]))<=1e-5);
        if (!(query.categoryBits & query.queryMask)) return result;
        for (int axis=0; axis<3; ++axis) relative[axis]=static_cast<double>(query.start[axis])-center[axis];
        double enter=0, leave=1, normal[3]{};
        bool inside=true, hasNormal=false;
        const auto testAxis = [&](const double* raw)
        {
            const double length2=Dot(raw,raw);
            if (length2<=1e-24) return true; // parallel edge cross-products
            const double inverse=1/std::sqrt(length2);
            const double axis[3]={raw[0]*inverse,raw[1]*inverse,raw[2]*inverse};
            double radius=0;
            for (int i=0; i<3; ++i)
                radius+=half[i]*std::fabs(Dot(axis,axes[i]))+movingHalf[i]*std::fabs(axis[i]);
            const double start=Dot(relative,axis), velocity=Dot(movement,axis);
            if (start<=-radius || start>=radius) inside=false;
            if (velocity==0) return start>=-radius && start<=radius;
            double first=(-radius-start)/velocity, last=(radius-start)/velocity, sign=-1;
            if (first>last) { std::swap(first,last); sign=1; }
            if (first>=enter)
            {
                enter=first; hasNormal=true;
                for (int i=0; i<3; ++i) normal[i]=axis[i]*sign;
            }
            leave=(std::min)(leave,last);
            return enter<=leave;
        };
        const double world[3][3]={{1,0,0},{0,1,0},{0,0,1}};
        for (int i=0; i<3; ++i)
            if (!testAxis(world[i]) || !testAxis(axes[i])) return result;
        for (int first=0; first<3; ++first)
            for (int second=0; second<3; ++second)
            {
                const double* a=world[first]; const double* b=axes[second];
                const double cross[3]={a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
                if (!testAxis(cross)) return result;
            }
        result.hit=1; result.categoryBits=query.categoryBits;
        result.fraction=inside ? 0.0f : Float(enter); result.exitFraction=Float(leave);
        if (inside)
        {
            result.flags|=BLUE_BOX_CAST_START_INSIDE;
            if (leave>=1) result.flags|=BLUE_BOX_CAST_ALL_INSIDE;
        }
        else if (hasNormal)
        {
            result.flags|=BLUE_BOX_CAST_HAS_NORMAL;
            double distance=Dot(normal,center);
            for (int i=0; i<3; ++i)
            {
                result.normal[i]=Float(normal[i]);
                distance+=half[i]*std::fabs(Dot(normal,axes[i]));
            }
            result.planeDistance=Float(distance);
        }
        for (int i=0; i<3; ++i)
            result.center[i]=Float(static_cast<double>(query.start[i])+query.delta[i]*static_cast<double>(result.fraction));
        return result;
    }
    BlueEntityResult __cdecl CastBox(const BlueBoxCastQuery* query, BlueBoxCastHit* output) noexcept
    {
        if (!query || !output || output->size!=sizeof(*output)) return BlueEntityResult::InvalidArgument;
        try { const auto result=Cast(*query); *output=result; return BlueEntityResult::Ok; }
        catch (const InvalidData&) { return BlueEntityResult::InvalidArgument; }
        catch (...) { return BlueEntityResult::InternalError; }
    }
    const BlueBoxCastAPI kAPI{sizeof(BlueBoxCastAPI),1u,&CastBox};
}
BLUE_WORLD_SERVICE_EXPORT const BlueBoxCastAPI* __cdecl BlueEngine_GetBoxCastAPI(uint32_t version,uint32_t size)
{ return version==kAPI.version && size==kAPI.size ? &kAPI : nullptr; }
