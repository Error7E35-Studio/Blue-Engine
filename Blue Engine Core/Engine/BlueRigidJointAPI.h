// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueRigidBodyAPI.h"

// Numeric joint/control extension. Existing rigid-body ABI stays unchanged.
struct BlueRigidJointGroup
{
    uint32_t size, extraIterations, errorTicks;
    float tolerance;
    uint32_t inError;
};
struct BlueRigidJointDefinition
{
    uint32_t size, enabled, freeTranslation;
    uint64_t first, second, group;
    // Local origin frames, row-major affine matrices, Blue coordinates.
    float frames[2][12], lower[3], upper[3], friction[3];
    float forceLimit, torqueLimit;
};
struct BlueRigidServo
{
    uint32_t size;
    float position[3], rotation[4], maxSpeed, maxDampingSpeed;
    float maxAngularSpeed, maxAngularDampingSpeed, damping, teleportDistance;
};
struct BlueRigidJointAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *CreateGroup)(BlueRigidEnvironment, const BlueRigidJointGroup *, uint64_t *);
    BlueEntityResult(__cdecl *DestroyGroup)(BlueRigidEnvironment, uint64_t);
    // action: 0 read, 1 replace policy, 2 activate members, 3 clear error.
    BlueEntityResult(__cdecl *Group)(BlueRigidEnvironment, uint64_t, uint32_t action, BlueRigidJointGroup *);
    BlueEntityResult(__cdecl *Create)(BlueRigidEnvironment, const BlueRigidJointDefinition *, uint64_t *);
    BlueEntityResult(__cdecl *Destroy)(BlueRigidEnvironment, uint64_t);
    BlueEntityResult(__cdecl *Enable)(BlueRigidEnvironment, uint64_t, uint32_t);
    BlueEntityResult(__cdecl *Frames)(BlueRigidEnvironment, uint64_t, const float *first, const float *second);
    BlueEntityResult(__cdecl *RecoverContacts)(BlueRigidEnvironment, uint64_t first, uint64_t second);
    BlueEntityResult(__cdecl *Servo)(BlueRigidEnvironment, uint64_t, const BlueRigidServo *, float remaining,
                                    float dt, float *nextRemaining);
};
using BlueRigidJointGetAPIFn = const BlueRigidJointAPI *(__cdecl *)(uint32_t, uint32_t);

struct BlueShapeSupportAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl *Support)(const BlueRigidShape *,const float *position,
        const float *rotation,const float *direction,float *worldPoint);
};
using BlueShapeSupportGetAPIFn=const BlueShapeSupportAPI *(__cdecl *)(uint32_t,uint32_t);
