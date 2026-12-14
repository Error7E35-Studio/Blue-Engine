// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.
MarkPoint SamplePixel(const SampleTexture &texture,float u,float v){
    if(texture.bytes.empty()||!texture.width||!texture.height)return {1,1,1};
    const auto coord=[](float value,uint32_t size,bool clamp){
        value=clamp?(std::clamp)(value,0.f,1.f):value-std::floor(value);
        return (std::min)(size-1,uint32_t(value*size));};
    const uint32_t x=coord(u,texture.width,(texture.flags&4)!=0),y=coord(v,texture.height,(texture.flags&8)!=0);
    if(texture.format==BlueWorldRGBA8){const auto offset=(size_t(y)*texture.width+x)*4;
        if(offset+3>=texture.bytes.size())return {1,1,1};
        return {texture.bytes[offset]/255.f,texture.bytes[offset+1]/255.f,texture.bytes[offset+2]/255.f};}
    const uint32_t bytes=texture.format==BlueWorldBC1?8:16;
    const auto offset=(size_t(y/4)*((texture.width+3)/4)+x/4)*bytes+(bytes==16?8:0);
    if(offset+8>texture.bytes.size())return {1,1,1};
    const auto *block=texture.bytes.data()+offset;const uint16_t a=uint16_t(block[0]|(block[1]<<8)),b=uint16_t(block[2]|(block[3]<<8));
    const auto unpack=[](uint16_t c)->MarkPoint{return {float((c>>11)&31)/31.f,float((c>>5)&63)/63.f,float(c&31)/31.f};};
    MarkPoint palette[4]{unpack(a),unpack(b),{},{} };
    if(a>b||bytes==16){palette[2]=MScale(MAdd(MScale(palette[0],2),palette[1]),1.f/3);palette[3]=MScale(MAdd(palette[0],MScale(palette[1],2)),1.f/3);}
    else palette[2]=MScale(MAdd(palette[0],palette[1]),.5f);
    const uint32_t codes=uint32_t(block[4])|(uint32_t(block[5])<<8)|(uint32_t(block[6])<<16)|(uint32_t(block[7])<<24);
    return palette[(codes>>(2*((y%4)*4+x%4)))&3];
}
BlueEntityResult __cdecl SampleSurface(uint64_t id,const float *transform,const float *startData,
    const float *deltaData,float *rgb,uint32_t *material){
    using R=BlueEntityResult;
    if(!Owner())return R::WrongThread;
    if(!startData||!deltaData||!rgb||!material||(id&&!transform))return R::InvalidArgument;
    for(int i=0;i<3;++i)if(!std::isfinite(startData[i])||!std::isfinite(deltaData[i]))return R::InvalidArgument;
    if(id)for(int i=0;i<12;++i)if(!std::isfinite(transform[i]))return R::InvalidArgument;
    const Resource *model=nullptr;const Scene *surface=scene.get();
    if(id){auto found=resources.find(id);if(found==resources.end())return R::InvalidHandle;model=found->second.get();surface=&model->gpu;}
    if(!surface)return R::NotReady;
    const auto &indices=model?model->indices:surface->cpuIndices;
    auto point=[&](uint32_t n){MarkPoint out{};if(model)Transform(transform,model->vertices[n].position,out.data());else out=MRead(surface->cpuVertices[n].position);return out;};
    auto uv=[&](uint32_t n)->const float*{return model?model->vertices[n].uv:surface->cpuVertices[n].uv;};
    const auto start=MRead(startData),delta=MRead(deltaData);float nearest=1.001f;size_t hit=0;float hitU=0,hitV=0;bool found=false;
    for(size_t tri=0;tri+2<indices.size();tri+=3){
        const auto a=point(indices[tri]),b=MSub(point(indices[tri+1]),a),c=MSub(point(indices[tri+2]),a);
        const auto cross=MCross(delta,c);const float determinant=MDot(b,cross);if(std::abs(determinant)<1e-8f)continue;
        const auto distance=MSub(start,a);const float u=MDot(distance,cross)/determinant;if(u<0||u>1)continue;
        const auto other=MCross(distance,b);const float v=MDot(delta,other)/determinant;if(v<0||u+v>1)continue;
        const float t=MDot(c,other)/determinant;if(t<-.001f||t>nearest)continue;
        nearest=t;hit=tri;hitU=u;hitV=v;found=true;
    }
    if(!found)return R::NotReady;
    uint32_t slot=0,native=0;
    if(model){for(const auto &mesh:model->meshes)if(hit>=mesh.firstIndex&&hit<mesh.firstIndex+mesh.indexCount){slot=mesh.materialSlot;break;}
        if(slot>=model->materialMap.size())return R::InternalError;native=model->materialMap[slot];}
    else{for(const auto &draw:surface->draws)if(hit>=draw.firstIndex&&hit<draw.firstIndex+draw.indexCount){native=draw.material;break;}slot=native;}
    if(native>=surface->materials.size())return R::InternalError;
    const auto &m=surface->materials[native];if(m.texture>=surface->samples.size())return R::InternalError;
    const auto *a=uv(indices[hit]),*b=uv(indices[hit+1]),*c=uv(indices[hit+2]);
    const float u=a[0]*(1-hitU-hitV)+b[0]*hitU+c[0]*hitV,v=a[1]*(1-hitU-hitV)+b[1]*hitU+c[1]*hitV;
    const auto color=SamplePixel(surface->samples[m.texture],u,v);std::copy_n(color.data(),3,rgb);*material=slot;return R::Ok;
}
