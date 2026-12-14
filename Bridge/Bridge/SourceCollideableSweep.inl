// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source collision identities and contents stay here. Native queries receive only
// cooked numeric convex shapes, positions and rotations.
namespace BlueSourceSweep {
const BlueShapeTraceAPI &Cook(){return BlueWorldServiceBinding::Acquire<BlueShapeTraceAPI>("BlueEngine_GetShapeTraceAPI",1);}
void Need(BlueEntityResult r){if(r!=BlueEntityResult::Ok)throw std::runtime_error("Convex sweep query failed: "+std::to_string(uint32_t(r)));}
struct OwnedShape {
    uint64_t handle=0;
    ~OwnedShape(){if(handle)Cook().Destroy(handle);}
    void Create(const BlueRigidShape &shape){Need(Cook().Create(&shape,&handle));}
};
void Rotation(const QAngle &angles,float *out){
    constexpr float factor=3.14159265358979323846f/360;
    const float p=angles.x*factor,y=angles.y*factor,r=angles.z*factor;
    const float sp=std::sin(p),cp=std::cos(p),sy=std::sin(y),cy=std::cos(y),sr=std::sin(r),cr=std::cos(r);
    out[0]=-(sr*cp*cy-cr*sp*sy);out[1]=cr*sp*cy+sr*cp*sy;
    out[2]=-(cr*cp*sy-sr*sp*cy);out[3]=cr*cp*cy+sr*sp*sy;
}
void Merge(trace_t &out,const trace_t &hit){
    const bool start=out.startsolid||hit.startsolid,all=out.allsolid||hit.allsolid;
    const float exit=(std::max)(out.startsolid?out.fractionleftsolid:0.f,hit.startsolid?hit.fractionleftsolid:0.f);
    if((hit.allsolid&&!out.allsolid)||hit.fraction<out.fraction||(!out.DidHit()&&hit.startsolid))out=hit;
    out.startsolid=start;out.allsolid=all;out.fractionleftsolid=all?1.f:exit;
    if(all){out.fraction=0;out.endpos=out.startpos;}
}
std::vector<uint64_t> Shapes(ICollideable *object,OwnedShape &box){
    if(object->GetSolid()==SOLID_VPHYSICS||object->GetSolid()==SOLID_BSP){
        auto *models=BlueBridge_GetClientModelInfo();auto *model=object->GetCollisionModel();
        auto *geometry=models&&model?models->GetVCollide(model):nullptr;
        if(!geometry)throw std::runtime_error("Swept model has no collision geometry");
        std::vector<uint64_t> shapes;for(int i=0;i<geometry->solidCount;++i)shapes.push_back(BlueBridge_GetPhysicsTraceShape(geometry->solids[i]));
        return shapes;
    }
    if(object->GetSolid()==SOLID_CUSTOM)throw std::runtime_error("Custom collideable has no convex sweep description");
    const auto mins=object->OBBMins(),maxs=object->OBBMaxs();
    BlueRigidShape shape{};shape.size=sizeof(shape);shape.kind=BlueRigidBox;
    for(int i=0;i<3;++i){shape.mins[i]=i==1?-maxs[i]:mins[i];shape.maxs[i]=i==1?-mins[i]:maxs[i];}
    box.Create(shape);return {box.handle};
}
// Reconstruct the authored convex brush, including its bevel planes. Bounds are
// used for candidate selection only; they never replace collision geometry.
std::vector<std::array<float,3>> Vertices(const CUtlVector<Vector4D>&planes){
    std::vector<std::array<float,3>> vertices;
    for(int i=0;i<planes.Count();++i)for(int j=i+1;j<planes.Count();++j)for(int k=j+1;k<planes.Count();++k){
        const Vector a(planes[i].x,planes[i].y,planes[i].z),b(planes[j].x,planes[j].y,planes[j].z),c(planes[k].x,planes[k].y,planes[k].z);
        Vector bc,ca,ab;CrossProduct(b,c,bc);const double determinant=DotProduct(a,bc);if(std::abs(determinant)<1e-8)continue;
        CrossProduct(c,a,ca);CrossProduct(a,b,ab);
        const Vector p=(bc*planes[i].w+ca*planes[j].w+ab*planes[k].w)/float(determinant);
        bool inside=true;for(int n=0;n<planes.Count();++n)if(planes[n].x*p.x+planes[n].y*p.y+planes[n].z*p.z-planes[n].w>.025f){inside=false;break;}
        if(!inside)continue;
        std::array<float,3> v{p.x,-p.y,p.z};bool duplicate=false;
        for(const auto &old:vertices){float d=0;for(int axis=0;axis<3;++axis)d+=(old[axis]-v[axis])*(old[axis]-v[axis]);if(d<1e-6f){duplicate=true;break;}}
        if(!duplicate)vertices.push_back(v);
    }return vertices;
}
void Run(BlueSource::EdictStore &entities,ICollideable *object,const Vector &start,const Vector &end,
         const QAngle &angles,unsigned mask,ITraceFilter *filter,trace_t &out){
    Ray_t ray;ray.Init(start,end);BlueSource::EntityBoxTrace::Clear(ray,out);if(!mask)return;
    OwnedShape box;const auto moving=Shapes(object,box);
    BlueShapePairSweep query{};query.size=sizeof(query);Rotation(angles,query.rotation);
    for(int i=0;i<3;++i){const float sign=i==1?-1.f:1.f;query.start[i]=start[i]*sign;query.delta[i]=(end[i]-start[i])*sign;}
    const auto &api=BlueWorldServiceBinding::Acquire<BlueShapeSweepAPI>("BlueEngine_GetShapeSweepAPI",1);
    auto cast=[&](uint64_t shape,const Vector &position,const QAngle &rotation,int contents,CBaseEntity *entity,int hitbox=0){
        query.target=shape;Rotation(rotation,query.targetRotation);
        for(int i=0;i<3;++i)query.targetPosition[i]=position[i]*(i==1?-1.f:1.f);
        for(auto source:moving){query.moving=source;BlueShapeTraceHit hit{sizeof(hit)};Need(api.Cast(&query,&hit));if(!hit.hit)continue;
            trace_t result;BlueSource::EntityBoxTrace::Clear(ray,result);result.contents=contents;result.m_pEnt=entity;
            result.hitbox=hitbox;
            result.startsolid=hit.startInside!=0;result.allsolid=hit.allInside!=0;result.fractionleftsolid=hit.exitFraction;
            result.fraction=hit.allInside?0:hit.fraction;result.endpos=start+(end-start)*result.fraction;
            result.surface.name="**convex_sweep**";
            if(!hit.startInside)for(int i=0;i<3;++i){result.plane.normal[i]=hit.normal[i]*(i==1?-1.f:1.f);
                result.plane.dist+=hit.normal[i]*hit.point[i];if(result.plane.normal[i]<0)result.plane.signbits|=uint8_t(1u<<i);}
            result.plane.type=3;Merge(out,result);
        }
    };
    // OBB corners determine the broad-phase area for the complete translation.
    const float x=-query.rotation[0],y=query.rotation[1],z=-query.rotation[2],w=query.rotation[3];
    const float transform[3][3]{{1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)},
        {2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)}, {2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)}};
    Vector minimum(FLT_MAX,FLT_MAX,FLT_MAX),maximum(-FLT_MAX,-FLT_MAX,-FLT_MAX);
    for(int corner=0;corner<8;++corner){Vector p;for(int i=0;i<3;++i)p[i]=(corner&(1<<i))?object->OBBMaxs()[i]:object->OBBMins()[i];
        Vector rotated;for(int i=0;i<3;++i)rotated[i]=transform[i][0]*p.x+transform[i][1]*p.y+transform[i][2]*p.z;
        for(int i=0;i<3;++i){minimum[i]=(std::min)(minimum[i],rotated[i]+(std::min)(start[i],end[i]));maximum[i]=(std::max)(maximum[i],rotated[i]+(std::max)(start[i],end[i]));}}
    const auto kind=filter?filter->GetTraceType():TRACE_EVERYTHING;
    if(kind!=TRACE_ENTITIES_ONLY){
        CUtlVector<int> brushes;if(!BlueSource::GetWorldBrushesInAABB(minimum,maximum,&brushes,mask))throw std::runtime_error("World sweep candidates unavailable");
        auto *world=entities.At(0);auto *unknown=world?world->GetUnknown():nullptr;
        for(int i=0;i<brushes.Count();++i){CUtlVector<Vector4D> planes;int contents=0;
            if(!BlueSource::GetWorldBrushInfo(brushes[i],&planes,&contents))throw std::runtime_error("World sweep brush unavailable");
            auto vertices=Vertices(planes);if(vertices.size()<4)continue;
            BlueRigidShape shape{};shape.size=sizeof(shape);shape.kind=BlueRigidHull;shape.vertices=vertices.front().data();shape.vertexCount=uint32_t(vertices.size());
            OwnedShape cooked;cooked.Create(shape);cast(cooked.handle,Vector(0,0,0),QAngle(0,0,0),contents,unknown?unknown->GetBaseEntity():nullptr);
        }
    }
    if(kind==TRACE_WORLD_ONLY)return;
    auto collide=[&](ICollideable *target,CBaseEntity *entity,bool prop,int hitbox){
        if(!target||target==object||target->GetSolid()==SOLID_NONE||(target->GetSolidFlags()&FSOLID_NOT_SOLID))return;
        Vector mins,maxs;target->WorldSpaceSurroundingBounds(&mins,&maxs);
        for(int i=0;i<3;++i)if(maxs[i]<minimum[i]||mins[i]>maximum[i])return;
        if(filter&&(!prop||kind==TRACE_EVERYTHING_FILTER_PROPS)&&!filter->ShouldHitEntity(target->GetEntityHandle(),int(mask)))return;
        int contents=CONTENTS_MONSTER;auto *models=BlueBridge_GetClientModelInfo();
        if(models&&target->GetCollisionModel()&&(target->GetSolid()==SOLID_VPHYSICS||target->GetSolid()==SOLID_BSP))
            contents=models->GetModelContents(target->GetCollisionModelIndex());
        if(!(unsigned(contents)&mask))return;
        OwnedShape owned;const auto shapes=Shapes(target,owned);
        const auto position=target->GetCollisionOrigin();auto rotation=target->GetCollisionAngles();
        if(target->GetSolid()==SOLID_BBOX||(target->GetSolidFlags()&FSOLID_FORCE_WORLD_ALIGNED))rotation=QAngle(0,0,0);
        else if(target->GetSolid()==SOLID_OBB_YAW)rotation=QAngle(0,rotation.y,0);
        for(auto shape:shapes)cast(shape,position,rotation,contents,entity,hitbox);
    };
    for(int i=1;i<entities.Capacity();++i){auto *edict=entities.At(i);auto *u=edict&&!edict->IsFree()?edict->GetUnknown():nullptr;if(u)collide(u->GetCollideable(),u->GetBaseEntity(),false,0);}
    if(kind!=TRACE_ENTITIES_ONLY){auto *props=BlueBridge_GetStaticPropManager();if(props){CUtlVector<ICollideable*> list;props->GetAllStaticPropsInAABB(minimum,maximum,&list);
        CUtlVector<ICollideable*> all;props->GetAllStaticProps(&all);auto *world=entities.At(0);auto *u=world?world->GetUnknown():nullptr;
        for(int i=0;i<list.Count();++i){int index=0;for(int n=0;n<all.Count();++n)if(all[n]==list[i]){index=n+1;break;}
            collide(list[i],u?u->GetBaseEntity():nullptr,true,index);}}}
}
} // namespace BlueSourceSweep
