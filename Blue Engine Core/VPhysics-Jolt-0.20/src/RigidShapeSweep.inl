R __cdecl CastShapePair(const BlueShapePairSweep *q, BlueShapeTraceHit *out)
{
    if(!q||q->size!=sizeof(*q)||!out||out->size!=sizeof(*out)||
       !Finite(q->start,3)||!Finite(q->delta,3)||!Finite(q->rotation,4)||
       !Finite(q->targetPosition,3)||!Finite(q->targetRotation,4))return R::InvalidArgument;
    JPH::Quat movingRotation(q->rotation[0],q->rotation[1],q->rotation[2],q->rotation[3]);
    JPH::Quat targetRotation(q->targetRotation[0],q->targetRotation[1],q->targetRotation[2],q->targetRotation[3]);
    if(movingRotation.LengthSq()<1e-12f||targetRotation.LengthSq()<1e-12f)return R::InvalidArgument;
    movingRotation=movingRotation.Normalized();targetRotation=targetRotation.Normalized();
    try {
        QueryLeaves moving,targets;
        {std::lock_guard lock(shapeQueryMutex);auto a=queryShapes.find(q->moving),b=queryShapes.find(q->target);
         if(a==queryShapes.end()||b==queryShapes.end())return R::NotReady;moving=a->second;targets=b->second;}
        BlueShapeTraceHit result{sizeof(result)};result.fraction=1;
        struct Interval{float enter,exit;};std::vector<Interval> intervals;
        const auto delta=Vector(q->delta);
        for(const auto &source:moving)for(const auto &shape:targets){
            const auto offset=movingRotation*source->GetCenterOfMass();
            const auto start=JPH::RVec3(Vector(q->start)+offset),end=start+delta;
            const auto center=JPH::RVec3(Vector(q->targetPosition)+targetRotation*shape->GetCenterOfMass());
            const JPH::TransformedShape target(center,targetRotation,shape,JPH::BodyID());
            auto transform=[&](JPH::RVec3Arg p){return JPH::RMat44::sRotationTranslation(movingRotation,p);};
            auto inside=[&](JPH::RVec3Arg p){
                JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector> hit;
                JPH::CollideShapeSettings settings;settings.mMaxSeparationDistance=0;
                target.CollideShape(source,JPH::Vec3::sReplicate(1),transform(p),settings,p,hit);
                return hit.HadHit()&&hit.mHit.mPenetrationDepth>1e-5f;
            };
            auto cast=[&](JPH::RVec3Arg p,JPH::Vec3Arg direction,float &fraction,JPH::Vec3 &normal,JPH::RVec3 &point){
                JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> hit;
                JPH::ShapeCastSettings settings;settings.mReturnDeepestPoint=true;
                settings.mBackFaceModeConvex=JPH::EBackFaceMode::CollideWithBackFaces;
                const JPH::RShapeCast sweep(source,JPH::Vec3::sReplicate(1),transform(p),direction);
                target.CastShape(sweep,settings,p,hit);if(!hit.HadHit())return false;
                fraction=hit.mHit.mFraction;normal=-hit.mHit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero());
                point=p+hit.mHit.mContactPointOn2;return true;
            };
            const bool begin=inside(start),finish=inside(end);
            float entry=0,reverse=0,exit=1;JPH::Vec3 normal=JPH::Vec3::sZero();JPH::RVec3 point=start;
            if(!begin&&!cast(start,delta,entry,normal,point))continue;
            if(!finish){JPH::Vec3 n=JPH::Vec3::sZero();JPH::RVec3 p=end;
                if(cast(end,-delta,reverse,n,p))exit=1-reverse;else if(begin)exit=0;}
            intervals.push_back({entry,exit});
            if(!result.hit||entry<result.fraction){result.hit=1;result.fraction=entry;Vector(normal,result.normal);Vector(JPH::Vec3(point),result.point);}
            result.startInside|=begin?1u:0u;
        }
        if(result.startInside){std::sort(intervals.begin(),intervals.end(),[](const auto&a,const auto&b){return a.enter<b.enter;});
            float reached=0;for(const auto&i:intervals){if(i.enter>reached+1e-6f)break;reached=(std::max)(reached,i.exit);}
            result.exitFraction=reached;result.allInside=reached>=1?1u:0u;}
        *out=result;return R::Ok;
    }catch(...){return R::InternalError;}
}
