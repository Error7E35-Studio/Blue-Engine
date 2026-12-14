// Native constraints and velocity servo; only Blue numeric packets cross DLLs.
bool ValidGroup(const BlueRigidJointGroup *p) {
    return p && p->size==sizeof(*p) && p->extraIterations<=128 && p->errorTicks>0 &&
        std::isfinite(p->tolerance) && p->tolerance>=0;
}
void JointIterations(World &w, Joint &joint) {
    auto group=w.jointGroups.find(joint.definition.group);
    const uint32_t extra=group==w.jointGroups.end()?0:group->second.policy.extraIterations;
    joint.constraint->SetNumVelocityStepsOverride(extra ? (std::min)(255u,w.physics.GetPhysicsSettings().mNumVelocitySteps+extra):0);
    joint.constraint->SetNumPositionStepsOverride(extra ? (std::min)(255u,w.physics.GetPhysicsSettings().mNumPositionSteps+extra):0);
}
R __cdecl JointGroupCreate(void *world,const BlueRigidJointGroup *input,uint64_t *output) {
    if (!ValidGroup(input)||!output) return R::InvalidArgument;
    return Use(world,[&](World&w){ const auto id=w.nextJointGroup++;
        auto policy=*input;policy.inError=0;w.jointGroups.emplace(id,JointGroup{policy,0});*output=id;return R::Ok; });
}
R __cdecl JointGroupDestroy(void *world,uint64_t id) {
    return Use(world,[&](World&w){if(!w.jointGroups.erase(id))return R::InvalidHandle;
        for(auto &entry:w.joints)if(entry.second.definition.group==id){entry.second.definition.group=0;JointIterations(w,entry.second);}return R::Ok;});
}
R __cdecl JointGroupAccess(void *world,uint64_t id,uint32_t action,BlueRigidJointGroup *data) {
    if(action>3||!data||data->size!=sizeof(*data)||(action==1&&!ValidGroup(data)))return R::InvalidArgument;
    return Use(world,[&](World&w){auto group=w.jointGroups.find(id);if(group==w.jointGroups.end())return R::InvalidHandle;
        if(action==1){group->second.policy=*data;for(auto &entry:w.joints)if(entry.second.definition.group==id)JointIterations(w,entry.second);}
        if(action==2)for(auto &entry:w.joints)if(entry.second.definition.group==id){
            entry.second.constraint->SetEnabled(true);entry.second.definition.enabled=1;
            for(auto body:{entry.second.definition.first,entry.second.definition.second})
                w.physics.GetBodyInterface().ActivateBody(w.bodies.at(body).native);
        }
        if(action==3){group->second.badTicks=0;group->second.policy.inError=0;}
        *data=group->second.policy;return R::Ok;});
}
bool JointFrame(const float *frame) {
    if(!Finite(frame,12))return false;
    const JPH::Vec3 x(frame[0],frame[4],frame[8]),y(frame[1],frame[5],frame[9]);
    return std::abs(x.LengthSq()-1)<.01f&&std::abs(y.LengthSq()-1)<.01f&&std::abs(x.Dot(y))<.01f;
}
JPH::Ref<JPH::SixDOFConstraint> MakeJoint(World &w,const BlueRigidJointDefinition &d) {
    const JPH::BodyID ids[]{w.bodies.at(d.first).native,w.bodies.at(d.second).native};
    JPH::BodyLockMultiWrite lock(w.physics.GetBodyLockInterface(),ids,2);
    auto *first=lock.GetBody(0),*second=lock.GetBody(1);if(!first||!second)return nullptr;
    JPH::SixDOFConstraintSettings settings;
    settings.mSpace=JPH::EConstraintSpace::LocalToBodyCOM;
    settings.mSwingType=JPH::ESwingType::Pyramid;
    const auto &a=d.frames[0],&b=d.frames[1];
    settings.mPosition1=JPH::RVec3(a[3],a[7],a[11])-first->GetShape()->GetCenterOfMass();
    settings.mPosition2=JPH::RVec3(b[3],b[7],b[11])-second->GetShape()->GetCenterOfMass();
    settings.mAxisX1={a[0],a[4],a[8]};settings.mAxisY1={a[1],a[5],a[9]};
    settings.mAxisX2={b[0],b[4],b[8]};settings.mAxisY2={b[1],b[5],b[9]};
    for(int i=0;i<3;++i){
        auto linear=JPH::SixDOFConstraintSettings::EAxis(i),angular=JPH::SixDOFConstraintSettings::EAxis(i+3);
        if(d.freeTranslation)settings.MakeFreeAxis(linear);else settings.MakeFixedAxis(linear);
        if(d.lower[i]>=d.upper[i])settings.MakeFixedAxis(angular);
        else if(d.lower[i]<=-3.1415926f&&d.upper[i]>=3.1415926f)settings.MakeFreeAxis(angular);
        else settings.SetLimitedAxis(angular,d.lower[i],d.upper[i]);
        settings.mMaxFriction[i+3]=d.friction[i];
    }
    settings.mEnabled=d.enabled!=0;
    return static_cast<JPH::SixDOFConstraint *>(settings.Create(*first,*second));
}
R __cdecl JointCreate(void *world,const BlueRigidJointDefinition *input,uint64_t *output) {
    if(!input||input->size!=sizeof(*input)||!output||input->enabled>1||input->freeTranslation>1||
        input->first==input->second||!JointFrame(input->frames[0])||!JointFrame(input->frames[1])||
        !Finite(input->lower,3)||!Finite(input->upper,3)||!Finite(input->friction,3)||
        !std::isfinite(input->forceLimit)||!std::isfinite(input->torqueLimit)||input->forceLimit<0||input->torqueLimit<0)
        return R::InvalidArgument;
    for(int i=0;i<3;++i)if(input->lower[i]<-3.141593f||input->upper[i]>3.141593f||input->friction[i]<0)return R::InvalidArgument;
    return Use(world,[&](World&w){if(!w.bodies.count(input->first)||!w.bodies.count(input->second)||
        (input->group&&!w.jointGroups.count(input->group)))return R::InvalidHandle;
        auto constraint=MakeJoint(w,*input);if(!constraint)return R::InternalError;
        const uint64_t id=w.nextJoint++;auto [it,ok]=w.joints.emplace(id,Joint{*input,constraint});
        JointIterations(w,it->second);w.physics.AddConstraint(constraint);*output=id;return R::Ok;});
}
R __cdecl JointDestroy(void *world,uint64_t id){return Use(world,[&](World&w){auto it=w.joints.find(id);
    if(it==w.joints.end())return R::InvalidHandle;w.physics.RemoveConstraint(it->second.constraint);w.joints.erase(it);return R::Ok;});}
R __cdecl JointEnable(void *world,uint64_t id,uint32_t enabled){if(enabled>1)return R::InvalidArgument;
    return Use(world,[&](World&w){auto it=w.joints.find(id);if(it==w.joints.end())return R::InvalidHandle;
        it->second.constraint->SetEnabled(enabled!=0);it->second.definition.enabled=enabled;
        if(enabled)for(auto body:{it->second.definition.first,it->second.definition.second})w.physics.GetBodyInterface().ActivateBody(w.bodies.at(body).native);
        return R::Ok;});}
R __cdecl JointFrames(void *world,uint64_t id,const float *a,const float *b){if(!a||!b||!JointFrame(a)||!JointFrame(b))return R::InvalidArgument;
    return Use(world,[&](World&w){auto it=w.joints.find(id);if(it==w.joints.end())return R::InvalidHandle;
        auto definition=it->second.definition;std::copy_n(a,12,definition.frames[0]);std::copy_n(b,12,definition.frames[1]);
        auto next=MakeJoint(w,definition);if(!next)return R::InternalError;
        w.physics.RemoveConstraint(it->second.constraint);it->second={definition,next};JointIterations(w,it->second);w.physics.AddConstraint(next);return R::Ok;});}
void UpdateJoints(World&w,float dt){
    for(auto &group:w.jointGroups){bool bad=false;
        for(auto &entry:w.joints){auto &j=entry.second;if(j.definition.group!=group.first||!j.constraint->GetEnabled())continue;
            const auto first=w.bodies.at(j.definition.first).native,second=w.bodies.at(j.definition.second).native;
            if(!j.definition.freeTranslation){
                const auto a=w.physics.GetBodyInterface().GetCenterOfMassTransform(first)*j.constraint->GetConstraintToBody1Matrix().GetTranslation();
                const auto b=w.physics.GetBodyInterface().GetCenterOfMassTransform(second)*j.constraint->GetConstraintToBody2Matrix().GetTranslation();
                bad|=(a-b).Length()>group.second.policy.tolerance;
            }
        }
        group.second.badTicks=bad?group.second.badTicks+1:0;
        if(group.second.badTicks>=group.second.policy.errorTicks)group.second.policy.inError=1;
    }
    if(dt<=0)return;
    for(auto &entry:w.joints){auto &j=entry.second;
        if((j.definition.forceLimit>0&&j.constraint->GetTotalLambdaPosition().Length()>j.definition.forceLimit*dt)||
           (j.definition.torqueLimit>0&&j.constraint->GetTotalLambdaRotation().Length()>j.definition.torqueLimit*dt))
            j.constraint->SetEnabled(false);
    }
}
JPH::Vec3 Limited(JPH::Vec3 value,float limit){const float length=value.Length();return length>limit&&length>0?value*(limit/length):value;}
R __cdecl JointServo(void *world,uint64_t id,const BlueRigidServo *servo,float remaining,float dt,float *next){
    if(!servo||servo->size!=sizeof(*servo)||!next||!Finite(servo->position,3)||!Finite(servo->rotation,4)||
        !std::isfinite(remaining)||remaining<0||!std::isfinite(dt)||dt<0||dt>1||
        !std::isfinite(servo->maxSpeed)||servo->maxSpeed<0||!std::isfinite(servo->maxAngularSpeed)||servo->maxAngularSpeed<0||
        !std::isfinite(servo->maxDampingSpeed)||servo->maxDampingSpeed<0||!std::isfinite(servo->maxAngularDampingSpeed)||servo->maxAngularDampingSpeed<0||
        !std::isfinite(servo->damping)||servo->damping<0||servo->damping>1||!std::isfinite(servo->teleportDistance)||servo->teleportDistance<0)
        return R::InvalidArgument;
    float qLength=0;for(float v:servo->rotation)qLength+=v*v;if(qLength<.0001f)return R::InvalidArgument;
    return Use(world,[&](World&w){auto body=w.bodies.find(id);if(body==w.bodies.end())return R::InvalidHandle;
        *next=(std::max)(0.f,remaining-dt);if(dt==0)return R::Ok;
        auto &api=w.physics.GetBodyInterface();const auto native=body->second.native;
        const auto target=JPH::RVec3(servo->position[0],servo->position[1],servo->position[2]);
        const auto rotation=Rotation(servo->rotation);auto error=JPH::Vec3(target-api.GetPosition(native));
        if(servo->teleportDistance>0&&error.LengthSq()>servo->teleportDistance*servo->teleportDistance){
            api.SetPositionAndRotation(native,target,rotation,JPH::EActivation::Activate);
            api.SetLinearAndAngularVelocity(native,JPH::Vec3::sZero(),JPH::Vec3::sZero());return R::Ok;}
        const float arrival=(std::max)(dt,remaining),damping=std::pow(servo->damping,dt/.015f);
        auto velocity=Limited(error/arrival,servo->maxSpeed);
        velocity=Limited(api.GetLinearVelocity(native)+Limited((velocity-api.GetLinearVelocity(native))*damping,servo->maxDampingSpeed),servo->maxSpeed);
        auto delta=rotation*api.GetRotation(native).Conjugated();if(delta.GetW()<0)delta=-delta;
        JPH::Vec3 axis;float angle;delta.GetAxisAngle(axis,angle);
        auto angular=Limited(axis*(angle/arrival),servo->maxAngularSpeed);
        angular=Limited(api.GetAngularVelocity(native)+Limited((angular-api.GetAngularVelocity(native))*damping,servo->maxAngularDampingSpeed),servo->maxAngularSpeed);
        api.SetLinearAndAngularVelocity(native,velocity,angular);api.ActivateBody(native);return R::Ok;});
}
R __cdecl JointRecoverContacts(void *world,uint64_t first,uint64_t second){return Use(world,[&](World&w){
    if(first==second||!w.bodies.count(first)||!w.bodies.count(second))return R::InvalidArgument;
    auto &api=w.physics.GetBodyInterface();
    for(auto id:{first,second}){api.InvalidateContactCache(w.bodies.at(id).native);api.ActivateBody(w.bodies.at(id).native);}
    return R::Ok;});}
const BlueRigidJointAPI jointAPI{sizeof(BlueRigidJointAPI),1,JointGroupCreate,JointGroupDestroy,JointGroupAccess,
    JointCreate,JointDestroy,JointEnable,JointFrames,JointRecoverContacts,JointServo};
bool ShapeSupportLocal(const BlueRigidShape *shape,JPH::Vec3 direction,JPH::Vec3 &point,uint32_t depth=0){
    if(!shape||shape->size!=sizeof(*shape)||depth>8)return false;
    if(shape->kind==BlueRigidBox){if(!Finite(shape->mins,3)||!Finite(shape->maxs,3))return false;
        float out[3];for(int i=0;i<3;++i){if(shape->mins[i]>shape->maxs[i])return false;out[i]=direction[i]>=0?shape->maxs[i]:shape->mins[i];}point=Vector(out);return true;}
    if(shape->kind==BlueRigidSphere){if(!std::isfinite(shape->radius)||shape->radius<=0)return false;
        point=direction.NormalizedOr(JPH::Vec3::sAxisX())*shape->radius;return true;}
    float best=-FLT_MAX;bool found=false;
    if(shape->kind==BlueRigidCompound){if(!shape->children||!shape->childCount||shape->childCount>8192)return false;
        for(uint32_t i=0;i<shape->childCount;++i){JPH::Vec3 candidate;
            if(!ShapeSupportLocal(shape->children+i,direction,candidate,depth+1))return false;
            const float projection=candidate.Dot(direction);if(!found||projection>best){best=projection;point=candidate;found=true;}}return found;}
    if((shape->kind!=BlueRigidHull&&shape->kind!=BlueRigidMesh)||!shape->vertices||!shape->vertexCount||shape->vertexCount>4000000)return false;
    for(uint32_t i=0;i<shape->vertexCount;++i){const auto *v=shape->vertices+i*3;if(!Finite(v,3))return false;
        const auto candidate=Vector(v);const float projection=candidate.Dot(direction);
        if(!found||projection>best){best=projection;point=candidate;found=true;}}return found;
}
R __cdecl ShapeSupport(const BlueRigidShape *shape,const float *position,const float *rotation,
    const float *direction,float *output){
    if(!position||!rotation||!direction||!output||!Finite(position,3)||!Finite(rotation,4)||!Finite(direction,3))return R::InvalidArgument;
    float q=0;for(int i=0;i<4;++i)q+=rotation[i]*rotation[i];if(q<1e-8f)return R::InvalidArgument;
    const auto orientation=Rotation(rotation);JPH::Vec3 point;
    if(!ShapeSupportLocal(shape,orientation.Conjugated()*Vector(direction),point))return R::InvalidArgument;
    Vector(orientation*point+Vector(position),output);return R::Ok;
}
const BlueShapeSupportAPI supportAPI{sizeof(BlueShapeSupportAPI),1,ShapeSupport};
