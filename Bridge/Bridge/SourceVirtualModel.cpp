// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 虚拟序列布局及合并算法仅在 Bridge 中使用，原始模型数据仍由 Core 持有。
// SDK virtual-sequence layouts/composition stay in Bridge; Core retains asset data.
#undef UNICODE
#undef _UNICODE
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include <cassert>
#include "studio.h"

const studiohdr_t *BlueBridge_FindVirtualModel(const studiohdr_t *, void **, const char *);
const studiohdr_t *BlueBridge_ReadVirtualGroup(void *);
virtualmodel_t *BlueBridge_ReadVirtualModel(const studiohdr_t *);

// 保留 SDK 自带的骨骼、姿势参数和序列覆盖规则及版权声明。
// Preserve the SDK's bone/pose/sequence override rules and copyright notice.
#include "../../source-sdk-2013-master/src/public/studio_virtualmodel.cpp"

const studiohdr_t *studiohdr_t::FindModel(void **cache, const char *name) const
{
    return BlueBridge_FindVirtualModel(this, cache, name);
}
const studiohdr_t *virtualgroup_t::GetStudioHdr() const
{
    return BlueBridge_ReadVirtualGroup(cache);
}
virtualmodel_t *studiohdr_t::GetVirtualModel() const
{
    return numincludemodels ? BlueBridge_ReadVirtualModel(this) : nullptr;
}

// 自动播放列表引用合并后的全局序号，不使用某个 include 的局部序号。
// Autoplay indices address the composed global sequence table, not a local include.
int studiohdr_t::CountAutoplaySequences() const
{
    auto *model = GetVirtualModel();
    int count = 0;
    const int sequences = model ? model->m_seq.Count() : numlocalseq;
    for (int i = 0; i < sequences; ++i)
        if ((model ? model->m_seq[i].flags : pLocalSeqdesc(i)->flags) & STUDIO_AUTOPLAY)
            ++count;
    return count;
}
int studiohdr_t::CopyAutoplaySequences(unsigned short *output, int capacity) const
{
    auto *model = GetVirtualModel();
    int count = 0;
    const int sequences = model ? model->m_seq.Count() : numlocalseq;
    for (int i = 0; i < sequences && count < capacity; ++i)
        if ((model ? model->m_seq[i].flags : pLocalSeqdesc(i)->flags) & STUDIO_AUTOPLAY)
            output[count++] = static_cast<unsigned short>(i);
    return count;
}
