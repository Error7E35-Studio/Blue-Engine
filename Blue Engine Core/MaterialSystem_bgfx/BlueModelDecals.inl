// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Surface projection and attachment use generic CPU geometry already owned by Blue.
using MarkPoint=std::array<float,3>;
MarkPoint MAdd(MarkPoint a,MarkPoint b){for(int i=0;i<3;++i)a[i]+=b[i];return a;}
MarkPoint MSub(MarkPoint a,MarkPoint b){for(int i=0;i<3;++i)a[i]-=b[i];return a;}
MarkPoint MScale(MarkPoint a,float s){for(float &v:a)v*=s;return a;}
float MDot(MarkPoint a,MarkPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
MarkPoint MCross(MarkPoint a,MarkPoint b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
MarkPoint MUnit(MarkPoint a){const float n=std::sqrt(MDot(a,a));return n>1e-8f?MScale(a,1/n):MarkPoint{};}
MarkPoint MRead(const float *a){return {a[0],a[1],a[2]};}
struct MarkVertex{uint32_t indices[3];float weights[3],uv[2];};
struct SurfaceMark{uint64_t target,geometry,appearance;float color[4];std::vector<MarkVertex> vertices;};
std::vector<SurfaceMark> marks;
void ClearMarks(uint64_t target){
    if(std::this_thread::get_id()!=owner)return;
    if(target==UINT64_MAX)marks.clear();
    else std::erase_if(marks,[&](const auto&m){return m.target==target||(target==UINT64_MAX-1&&m.target!=0);});
}
struct ClipMarkVertex{MarkPoint point,weights;};
std::vector<ClipMarkVertex> ClipMark(const std::vector<ClipMarkVertex>&in,MarkPoint axis,MarkPoint center,float limit){
    std::vector<ClipMarkVertex> out;if(in.empty())return out;
    auto previous=in.back();float before=MDot(MSub(previous.point,center),axis)-limit;
    for(const auto &next:in){const float after=MDot(MSub(next.point,center),axis)-limit;
        if((before<=0)!=(after<=0)){const float fraction=before/(before-after);
            out.push_back({MAdd(previous.point,MScale(MSub(next.point,previous.point),fraction)),
                           MAdd(previous.weights,MScale(MSub(next.weights,previous.weights),fraction))});}
        if(after<=0)out.push_back(next);previous=next;before=after;
    }return out;
}
BlueEntityResult __cdecl ProjectMark(const BlueSurfaceMark *input){
    using R=BlueEntityResult;
    if(!Owner())return R::WrongThread;
    if(!input||input->size!=sizeof(*input)||input->pointProjection>1||input->frontSurfaceOnly>1||input->useUVRegion>1||
       !std::isfinite(input->width)||!std::isfinite(input->height)||input->width<=0||input->height<=0||
       input->width>4096||input->height>4096||!resources.count(input->appearance))return R::InvalidArgument;
    for(int i=0;i<3;++i)if(!std::isfinite(input->start[i])||!std::isfinite(input->delta[i])||!std::isfinite(input->up[i]))return R::InvalidArgument;
    for(float c:input->color)if(!std::isfinite(c)||c<0||c>1)return R::InvalidArgument;
    if(input->useUVRegion){for(float uv:input->uvRegion)if(!std::isfinite(uv))return R::InvalidArgument;
        if(input->uvRegion[2]<=input->uvRegion[0]||input->uvRegion[3]<=input->uvRegion[1])return R::InvalidArgument;}
    try{
        const std::vector<RenderVertex>*vertices=nullptr;const std::vector<uint32_t>*indices=nullptr;
        uint64_t geometry=0;
        if(input->target){auto found=instances.find(input->target);if(found==instances.end())return R::NotReady;
            geometry=found->second->resource;vertices=&found->second->vertices;indices=&resources.at(geometry)->indices;
        }else{if(!scene)return R::NotReady;vertices=&scene->cpuVertices;indices=&scene->cpuIndices;}
        auto point=[&](uint32_t index){return MRead((*vertices)[index].position);};
        const auto start=MRead(input->start),delta=MRead(input->delta);
        float nearest=input->pointProjection?2.f:1.001f;bool hit=false;MarkPoint center{},normal{};
        for(size_t t=0;t+2<indices->size();t+=3){
            const auto a=point((*indices)[t]),e1=MSub(point((*indices)[t+1]),a),e2=MSub(point((*indices)[t+2]),a);
            auto n=MUnit(MCross(e1,e2));if(MDot(n,n)<.5f)continue;
            float distance;MarkPoint candidate;
            if(input->pointProjection){distance=MDot(MSub(start,a),n);candidate=MSub(start,MScale(n,distance));distance=std::abs(distance);}
            else{const float denominator=MDot(delta,n);if(std::abs(denominator)<1e-8f)continue;
                distance=MDot(MSub(a,start),n)/denominator;if(distance<-.01f||distance>1.001f)continue;
                candidate=MAdd(start,MScale(delta,distance));}
            if(distance>=nearest)continue;
            const auto v=MSub(candidate,a);const float d00=MDot(e1,e1),d01=MDot(e1,e2),d11=MDot(e2,e2),d20=MDot(v,e1),d21=MDot(v,e2);
            const float denominator=d00*d11-d01*d01;if(std::abs(denominator)<1e-10f)continue;
            const float u=(d11*d20-d01*d21)/denominator,w=(d00*d21-d01*d20)/denominator;
            if(u<-.001f||w<-.001f||u+w>1.001f)continue;
            if(!input->pointProjection&&MDot(n,delta)>0)n=MScale(n,-1);
            nearest=distance;center=candidate;normal=n;hit=true;
        }
        if(!hit)return R::Ok;
        auto up=MRead(input->up);up=MSub(up,MScale(normal,MDot(up,normal)));
        if(MDot(up,up)<.001f)up=MCross(normal,std::abs(normal[2])>.9f?MarkPoint{0,1,0}:MarkPoint{0,0,1});
        up=MUnit(up);const auto right=MUnit(MCross(up,normal));
        SurfaceMark mark{};mark.target=input->target;mark.geometry=geometry;mark.appearance=input->appearance;std::copy_n(input->color,4,mark.color);
        const float depth=input->frontSurfaceOnly?.5f:(std::max)(input->width,input->height)*.5f;
        for(size_t t=0;t+2<indices->size();t+=3){
            uint32_t tri[3]{(*indices)[t],(*indices)[t+1],(*indices)[t+2]};
            const MarkPoint pts[]{point(tri[0]),point(tri[1]),point(tri[2])};
            // Two-sided geometry may use either index winding. Its supplied,
            // skinned normals determine the receiving side of the surface.
            auto receiving=MUnit(MAdd(MAdd(MRead((*vertices)[tri[0]].normal),
                MRead((*vertices)[tri[1]].normal)),MRead((*vertices)[tri[2]].normal)));
            if(MDot(receiving,receiving)<.5f)
                receiving=MUnit(MCross(MSub(pts[1],pts[0]),MSub(pts[2],pts[0])));
            if(MDot(receiving,normal)<.1f)continue;
            std::vector<ClipMarkVertex> polygon{{pts[0],{1,0,0}},{pts[1],{0,1,0}},{pts[2],{0,0,1}}};
            for(auto plane:std::array<std::pair<MarkPoint,float>,6>{{{right,input->width*.5f},{MScale(right,-1),input->width*.5f},
                {up,input->height*.5f},{MScale(up,-1),input->height*.5f},{normal,depth},{MScale(normal,-1),depth}}})
                polygon=ClipMark(polygon,plane.first,center,plane.second);
            for(size_t fan=1;fan+1<polygon.size();++fan)for(size_t index:{size_t(0),fan,fan+1}){
                const auto &p=polygon[index];MarkVertex vertex{};std::copy_n(tri,3,vertex.indices);std::copy_n(p.weights.data(),3,vertex.weights);
                vertex.uv[0]=MDot(MSub(p.point,center),right)/input->width+.5f;
                vertex.uv[1]=.5f-MDot(MSub(p.point,center),up)/input->height;
                if(input->useUVRegion)for(int axis=0;axis<2;++axis)
                    vertex.uv[axis]=input->uvRegion[axis]+vertex.uv[axis]*(input->uvRegion[axis+2]-input->uvRegion[axis]);
                mark.vertices.push_back(vertex);
            }
            if(mark.vertices.size()>60000)return R::InvalidArgument;
        }
        if(mark.vertices.empty())return R::Ok;
        size_t count=0;for(const auto &m:marks)count+=m.target==mark.target;
        if(count>=128){auto it=std::find_if(marks.begin(),marks.end(),[&](const auto&m){return m.target==mark.target;});marks.erase(it);}
        if(marks.size()>=4096)marks.erase(marks.begin());
        marks.push_back(std::move(mark));return R::Ok;
    }catch(...){return R::InternalError;}
}
void DrawMarks(uint16_t viewID,const Instance *instance,const float *clip){
    const uint64_t target=instance?instance->pose.instance:0;
    const auto *source=instance?&instance->vertices:(scene?&scene->cpuVertices:nullptr);
    if(!source)return;
    for(const auto &mark:marks){if(mark.target!=target||(instance&&mark.geometry!=instance->resource))continue;
        auto found=resources.find(mark.appearance);if(found==resources.end())continue;
        const auto &appearance=*found->second;const auto &material=appearance.gpu.materials[appearance.materialMap[0]];
        const uint32_t count=uint32_t(mark.vertices.size());
        if(bgfx::getAvailTransientVertexBuffer(count,layout)!=count)continue;
        bgfx::TransientVertexBuffer buffer;bgfx::allocTransientVertexBuffer(&buffer,count,layout);
        auto *out=reinterpret_cast<RenderVertex*>(buffer.data);
        for(uint32_t i=0;i<count;++i){out[i]={};const auto &v=mark.vertices[i];MarkPoint position{},normal{};
            for(int j=0;j<3;++j){position=MAdd(position,MScale(MRead((*source)[v.indices[j]].position),v.weights[j]));normal=MAdd(normal,MScale(MRead((*source)[v.indices[j]].normal),v.weights[j]));}
            normal=MUnit(normal);position=MAdd(position,MScale(normal,.03f));
            std::copy_n(position.data(),3,out[i].position);std::copy_n(normal.data(),3,out[i].normal);std::copy_n(v.uv,2,out[i].uv);
        }
        bgfx::setVertexBuffer(0,&buffer);float identity[16];bx::mtxIdentity(identity);bgfx::setTransform(identity);
        bgfx::setTexture(0,baseSampler,appearance.gpu.textures[material.texture]);bgfx::setTexture(1,lightSampler,modelWhite);
        const float values[]{material.alpha*mark.color[3],(material.flags&BlueWorldAlphaTest)?material.alphaReference:-1.f,0,0};
        bgfx::setUniform(parameters,values);bgfx::setUniform(tint,mark.color);
        const float noClip[]{0,0,0,0};bgfx::setUniform(clipPlane,clip?clip:noClip);
        uint64_t state=BGFX_STATE_WRITE_RGB|BGFX_STATE_WRITE_A|BGFX_STATE_DEPTH_TEST_LEQUAL|BGFX_STATE_MSAA;
        if(material.flags&BlueWorldModulate)state|=BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_DST_COLOR,BGFX_STATE_BLEND_SRC_COLOR);
        else state|=(material.flags&BlueWorldAdditive)?BGFX_STATE_BLEND_ADD:BGFX_STATE_BLEND_ALPHA;
        bgfx::setState(state);bgfx::submit(viewID,program);
    }
}
BlueEntityResult __cdecl ReadMarks(uint32_t *models,uint32_t *world,uint32_t *vertices){
    if(std::this_thread::get_id()!=owner)return BlueEntityResult::WrongThread;
    if(!models||!world||!vertices)return BlueEntityResult::InvalidArgument;
    *models=*world=*vertices=0;for(const auto &mark:marks){if(mark.target)++*models;else ++*world;*vertices+=uint32_t(mark.vertices.size());}
    return BlueEntityResult::Ok;
}
#include "BlueSurfaceSampling.inl"
const BlueModelDecalAPI decalAPI{sizeof(BlueModelDecalAPI),1,ProjectMark,ClearMarks,ReadMarks,SampleSurface};
