// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK shells only; native Jolt owns groups, joint limits and simulation.
void JointFrameBlue(const matrix3x4_t &source,float *out) {
    for(int row=0;row<3;++row)for(int col=0;col<4;++col)
        out[row*4+col]=source[row][col]*(row==1?-1.f:1.f)*(col==1?-1.f:1.f);
}
class ConstraintGroup final : public IPhysicsConstraintGroup {
public:
    BlueRigidEnvironment environment;uint64_t handle=0;
    ConstraintGroup(BlueRigidEnvironment world,const constraint_groupparams_t &params):environment(world){SetInitial(params);}
    ~ConstraintGroup(){auto r=JointAPI().DestroyGroup(environment,handle);if(r!=R::Ok&&r!=R::InvalidHandle)BlueTier0Binding::Fail("Cannot destroy native constraint group");}
    static BlueRigidJointGroup Convert(const constraint_groupparams_t &p){
        if(p.additionalIterations<0||p.minErrorTicks<=0)throw std::invalid_argument("Invalid constraint group policy");
        return {sizeof(BlueRigidJointGroup),uint32_t(p.additionalIterations),uint32_t(p.minErrorTicks),p.errorTolerance,0};}
    void SetInitial(const constraint_groupparams_t &p){auto d=Convert(p);Need(JointAPI().CreateGroup(environment,&d,&handle),"Create native joint group");}
    BlueRigidJointGroup Access(uint32_t mode){BlueRigidJointGroup d{sizeof(d)};Need(JointAPI().Group(environment,handle,mode,&d),"Access native joint group");return d;}
    void Activate()override{Access(2);}
    bool IsInErrorState()override{return Access(0).inError!=0;}
    void ClearErrorState()override{Access(3);}
    void GetErrorParams(constraint_groupparams_t *out)override{if(!out)return;auto d=Access(0);out->additionalIterations=int(d.extraIterations);out->minErrorTicks=int(d.errorTicks);out->errorTolerance=d.tolerance;}
    void SetErrorParams(const constraint_groupparams_t &p)override{auto d=Convert(p);Need(JointAPI().Group(environment,handle,1,&d),"Set native joint policy");}
    void SolvePenetration(IPhysicsObject *a,IPhysicsObject *b)override{
        auto *first=dynamic_cast<Object*>(a),*second=dynamic_cast<Object*>(b);
        if(!first||!second||first->environment!=environment||second->environment!=environment)throw std::invalid_argument("Foreign penetration pair");
        Need(JointAPI().RecoverContacts(environment,first->handle,second->handle),"Refresh native penetration contacts");
    }
};
class Constraint final : public IPhysicsConstraint {
public:
    BlueRigidEnvironment environment;uint64_t handle=0;Object *first,*second;void *data=nullptr;
    matrix3x4_t frames[2];constraint_breakableparams_t parameters;
    Constraint(BlueRigidEnvironment world,Object *a,Object *b,ConstraintGroup *group,const matrix3x4_t &ref,
               const matrix3x4_t &attached,const constraint_breakableparams_t &p,const constraint_axislimit_t *axes,
               bool freeTranslation,bool clockwise,bool active):environment(world),first(a),second(b),parameters(p){
        frames[0]=ref;frames[1]=attached;
        BlueRigidJointDefinition d{};d.size=sizeof(d);d.first=a->handle;d.second=b->handle;d.group=group?group->handle:0;
        d.enabled=active&&p.isActive;d.freeTranslation=freeTranslation;
        JointFrameBlue(ref,d.frames[0]);JointFrameBlue(attached,d.frames[1]);
        for(int i=0;i<3;++i){
            if(!axes)continue;
            const float sign=(i==1?1.f:-1.f)*(clockwise?-1.f:1.f);
            const float a=axes[i].minRotation*sign*Pi/180.f,b=axes[i].maxRotation*sign*Pi/180.f;
            d.lower[i]=(std::clamp)((std::min)(a,b),-Pi,Pi);d.upper[i]=(std::clamp)((std::max)(a,b),-Pi,Pi);
            d.friction[i]=axes[i].torque;
        }
        d.forceLimit=p.forceLimit;d.torqueLimit=p.torqueLimit;
        Need(JointAPI().Create(environment,&d,&handle),"Create native limited joint");
    }
    ~Constraint(){auto r=JointAPI().Destroy(environment,handle);if(r!=R::Ok&&r!=R::InvalidHandle)BlueTier0Binding::Fail("Cannot destroy native joint");}
    void Activate()override{Need(JointAPI().Enable(environment,handle,1),"Activate native joint");}
    void Deactivate()override{Need(JointAPI().Enable(environment,handle,0),"Deactivate native joint");}
    void SetGameData(void *p)override{data=p;}
    void *GetGameData()const override{return data;}
    IPhysicsObject *GetReferenceObject()const override{return first;}
    IPhysicsObject *GetAttachedObject()const override{return second;}
    void SetLinearMotor(float,float)override{Unsupported("Constraint linear motor");}
    void SetAngularMotor(float,float)override{Unsupported("Constraint angular motor");}
    void UpdateRagdollTransforms(const matrix3x4_t &a,const matrix3x4_t &b)override{
        float x[12],y[12];JointFrameBlue(a,x);JointFrameBlue(b,y);
        Need(JointAPI().Frames(environment,handle,x,y),"Update native joint frames");frames[0]=a;frames[1]=b;}
    bool GetConstraintTransform(matrix3x4_t *a,matrix3x4_t *b)const override{if(a)*a=frames[0];if(b)*b=frames[1];return true;}
    bool GetConstraintParams(constraint_breakableparams_t *p)const override{if(!p)return false;*p=parameters;return true;}
    void OutputDebugInfo()override{BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Debug,"VPhysics","Native limited joint");}
};
