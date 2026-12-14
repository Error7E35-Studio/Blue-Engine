// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// 只在 Bridge 中包含 SDK；读取使用有界 memcpy，不把文件内指针当运行时指针。
// SDK layouts stay in Bridge. Bounded reads never dereference serialized pointers.
#include "ContentSystem.h"
#include "../../Blue Engine Core/Engine/BlueModelAssetAPI.h"
#include "studio.h"
#include "optimize.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace BlueSource
{
    struct DecodedModel
    {
        std::string name;
        BlueEntityBounds hull{},bounds{};
        std::vector<BlueModelBone>bones;
        std::vector<BlueModelHitbox>hitboxes;
        std::vector<BlueModelVertex>vertices;
        std::vector<uint32_t>indices,skins;
        std::vector<BlueModelMesh>meshes;
        std::vector<BlueModelMaterial>materials;
        std::vector<std::string>materialSearchPaths;
        uint32_t families=0,slots=0;
        BlueModelDefinition Definition() const
        {
            return {sizeof(BlueModelDefinition),name.c_str(),hull,bounds,bones.data(),uint32_t(bones.size()),
                hitboxes.data(),uint32_t(hitboxes.size()),vertices.data(),uint32_t(vertices.size()),
                indices.data(),uint32_t(indices.size()),meshes.data(),uint32_t(meshes.size()),
                materials.data(),uint32_t(materials.size()),skins.data(),families,slots};
        }
    };
    class MdlLoader final
    {
        struct Reader
        {
            const std::vector<uint8_t>& bytes;
            size_t limit;
            explicit Reader(const std::vector<uint8_t>& b):bytes(b),limit(b.size()){}
            size_t Range(int64_t offset,int64_t count,size_t stride) const
            {
                if(offset<0 || count<0 || uint64_t(offset)>limit ||
                    uint64_t(count)>uint64_t(limit-size_t(offset))/stride)
                    throw std::runtime_error("Model data range exceeds file: offset="+std::to_string(offset)+
                        " count="+std::to_string(count)+" stride="+std::to_string(stride)+" bytes="+std::to_string(limit));
                return size_t(offset);
            }
            int32_t I(size_t at)const{Range(at,1,4);int32_t v;std::memcpy(&v,bytes.data()+at,4);return v;}
            uint16_t U16(size_t at)const{Range(at,1,2);uint16_t v;std::memcpy(&v,bytes.data()+at,2);return v;}
            uint8_t U8(size_t at)const{Range(at,1,1);return bytes[at];}
            float F(size_t at)const{Range(at,1,4);float v;std::memcpy(&v,bytes.data()+at,4);Need(std::isfinite(v),"Non-finite model value.");return v;}
            size_t Relative(size_t owner,int32_t delta,int64_t count,size_t stride)const
            {return Range(int64_t(owner)+delta,count,stride);}
            std::string String(int64_t at,size_t maximum)const
            {
                Range(at,1,1);size_t n=0;
                while(size_t(at)+n<limit && n<=maximum && bytes[size_t(at)+n])++n;
                Need(n<=maximum && size_t(at)+n<limit,"Unterminated model string.");
                return std::string(reinterpret_cast<const char*>(bytes.data()+at),n);
            }
        };
        static void Need(bool ok,const char* error){if(!ok)throw std::runtime_error(error);}
        template<size_t N>static void CopyName(char(&out)[N],const std::string& value)
        {Need(value.size()<N,"Model name cannot fit Native field.");std::memcpy(out,value.c_str(),value.size()+1);}
        static BlueEntityBounds Bounds(const Reader& r,size_t mins,size_t maxs)
        {
            BlueEntityBounds b{};b.size=sizeof(b);
            for(int axis=0;axis<3;++axis)
            {
                const float low=r.F(mins+axis*4),high=r.F(maxs+axis*4);
                Need(low<=high,"Reversed model bounds.");
                b.mins[axis]=axis==1?-high:low;b.maxs[axis]=axis==1?-low:high;
            }
            return b;
        }
        static std::vector<uint8_t> Read(const ContentSystem& content,const std::string& path)
        {
            std::vector<uint8_t>b;std::string source,error;
            if(!content.ReadFile(path,b,source,error))throw std::runtime_error(path+": "+error);
            Need(b.size()<=256ull*1024*1024,"Model component exceeds 256 MiB.");return b;
        }
        static size_t Table(const Reader& r,size_t countField,size_t indexField,size_t stride,int limit)
        {
            const int count=r.I(countField),offset=r.I(indexField);
            Need(count>=0 && count<=limit,"Model table count is out of range.");
            Need(!count || offset>=int(sizeof(studiohdr_t)),"Model table overlaps studio header.");
            return r.Range(offset,count,stride);
        }
        static void Skeleton(const Reader& r,DecodedModel& out)
        {
            const int count=r.I(offsetof(studiohdr_t,numbones));
            const auto base=Table(r,offsetof(studiohdr_t,numbones),offsetof(studiohdr_t,boneindex),sizeof(mstudiobone_t),256);
            for(int i=0;i<count;++i)
            {
                const auto at=base+i*sizeof(mstudiobone_t);BlueModelBone b{};
                CopyName(b.name,r.String(int64_t(at)+r.I(at+offsetof(mstudiobone_t,sznameindex)),127));
                b.parent=r.I(at+offsetof(mstudiobone_t,parent));
                for(int axis=0;axis<3;++axis)b.position[axis]=r.F(at+offsetof(mstudiobone_t,pos)+axis*4)*(axis==1?-1.f:1.f);
                for(int axis=0;axis<4;++axis)b.rotation[axis]=r.F(at+offsetof(mstudiobone_t,quat)+axis*4)*((axis==0 || axis==2)?-1.f:1.f);
                for(int row=0;row<3;++row)for(int col=0;col<4;++col)
                    b.inverseBind[row*4+col]=r.F(at+offsetof(mstudiobone_t,poseToBone)+(row*4+col)*4)*
                        ((row==1)!=(col==1)?-1.f:1.f);
                out.bones.push_back(b);
            }
            const int sets=r.I(offsetof(studiohdr_t,numhitboxsets));
            const auto sb=Table(r,offsetof(studiohdr_t,numhitboxsets),offsetof(studiohdr_t,hitboxsetindex),sizeof(mstudiohitboxset_t),65536);
            for(int set=0;set<sets;++set)
            {
                const auto at=sb+set*sizeof(mstudiohitboxset_t);const int n=r.I(at+offsetof(mstudiohitboxset_t,numhitboxes));
                Need(n>=0 && uint64_t(n)+out.hitboxes.size()<=65536,"Too many model hitboxes.");
                const auto hb=r.Relative(at,r.I(at+offsetof(mstudiohitboxset_t,hitboxindex)),n,sizeof(mstudiobbox_t));
                for(int i=0;i<n;++i)
                {
                    const auto pos=hb+i*sizeof(mstudiobbox_t);BlueModelHitbox h{};
                    const int bone=r.I(pos+offsetof(mstudiobbox_t,bone));Need(bone>=0 && bone<count,"Invalid hitbox bone.");
                    h.bone=uint32_t(bone);h.set=uint32_t(set);h.group=r.I(pos+offsetof(mstudiobbox_t,group));
                    h.bounds=Bounds(r,pos+offsetof(mstudiobbox_t,bbmin),pos+offsetof(mstudiobbox_t,bbmax));
                    const auto name=r.I(pos+offsetof(mstudiobbox_t,szhitboxnameindex));
                    // 旧资源的可选命名字段不能按 v48 的相对指针解释。
                    // Keep legacy optional hitbox labels empty instead of guessing their encoding.
                    if(name && r.I(offsetof(studiohdr_t,version))>=48)
                        CopyName(h.name,r.String(int64_t(pos)+name,127));
                    out.hitboxes.push_back(h);
                }
            }
        }
        static void Materials(const Reader& r,DecodedModel& out)
        {
            const int n=r.I(offsetof(studiohdr_t,numtextures));
            const auto base=Table(r,offsetof(studiohdr_t,numtextures),offsetof(studiohdr_t,textureindex),sizeof(mstudiotexture_t),65536);
            for(int i=0;i<n;++i)
            {
                const auto at=base+i*sizeof(mstudiotexture_t);BlueModelMaterial m{};
                const auto name=r.String(int64_t(at)+r.I(at+offsetof(mstudiotexture_t,sznameindex)),255);
                CopyName(m.name,name);out.materials.push_back(m);
            }
            const int slots=r.I(offsetof(studiohdr_t,numskinref)),families=r.I(offsetof(studiohdr_t,numskinfamilies));
            Need(slots>=0 && families>=0 && uint64_t(slots)*families<=4u*1024*1024,"Invalid model skin table.");
            out.slots=uint32_t(slots);out.families=uint32_t(families);
            const auto sb=r.Range(r.I(offsetof(studiohdr_t,skinindex)),int64_t(slots)*families,2);
            for(int64_t i=0;i<int64_t(slots)*families;++i)
            {const auto material=r.U16(sb+size_t(i)*2);Need(material<n,"Invalid model skin material.");out.skins.push_back(material);}
            const int paths=r.I(offsetof(studiohdr_t,numcdtextures));
            const auto pb=Table(r,offsetof(studiohdr_t,numcdtextures),offsetof(studiohdr_t,cdtextureindex),4,65536);
            for(int i=0;i<paths;++i)out.materialSearchPaths.push_back(r.String(r.I(pb+i*4),1023));
        }
        static void Vertices(const Reader& v,int checksum,DecodedModel& out)
        {
            v.Range(0,1,sizeof(vertexFileHeader_t));
            Need(v.I(offsetof(vertexFileHeader_t,id))==MODEL_VERTEX_FILE_ID &&
                v.I(offsetof(vertexFileHeader_t,version))==MODEL_VERTEX_FILE_VERSION,"Unsupported VVD format.");
            Need(v.I(offsetof(vertexFileHeader_t,checksum))==checksum,"MDL/VVD checksum mismatch.");
            const int lods=v.I(offsetof(vertexFileHeader_t,numLODs));Need(lods>=1 && lods<=MAX_NUM_LODS,"Invalid VVD LOD count.");
            int previous=4*1024*1024;
            for(int i=0;i<lods;++i)
            {const int n=v.I(offsetof(vertexFileHeader_t,numLODVertexes)+i*4);Need(n>=0 && n<=previous,"Invalid VVD LOD size.");previous=n;}
            const int n=v.I(offsetof(vertexFileHeader_t,numLODVertexes));
            const auto base=v.Range(v.I(offsetof(vertexFileHeader_t,vertexDataStart)),n,sizeof(mstudiovertex_t));
            const int tangents=v.I(offsetof(vertexFileHeader_t,tangentDataStart));
            if(tangents)v.Range(tangents,n,16);
            const int fixes=v.I(offsetof(vertexFileHeader_t,numFixups));Need(fixes>=0 && fixes<=n,"Invalid VVD fixup count.");
            const auto fb=v.Range(v.I(offsetof(vertexFileHeader_t,fixupTableStart)),fixes,sizeof(vertexFileFixup_t));
            std::vector<uint32_t> order;
            if(!fixes){order.resize(n);for(int i=0;i<n;++i)order[i]=uint32_t(i);}
            else
            {
                std::vector<uint8_t>seen(n,0);
                for(int i=0;i<fixes;++i)
                {
                    const auto at=fb+i*sizeof(vertexFileFixup_t);
                    const int lod=v.I(at),first=v.I(at+4),count=v.I(at+8);
                    Need(lod>=0 && lod<lods && first>=0 && count>=0 && int64_t(first)+count<=n,"Invalid VVD fixup range.");
                    for(int j=0;j<count;++j){Need(!seen[first+j],"Overlapping VVD fixups.");seen[first+j]=1;order.push_back(uint32_t(first+j));}
                }
                Need(order.size()==size_t(n),"VVD fixups do not cover LOD zero.");
            }
            out.vertices.reserve(order.size());
            for(auto source:order)
            {
                const auto at=base+source*sizeof(mstudiovertex_t);BlueModelVertex p{};
                for(int axis=0;axis<3;++axis)
                {
                    const float sign=axis==1?-1.f:1.f;
                    p.position[axis]=v.F(at+offsetof(mstudiovertex_t,m_vecPosition)+axis*4)*sign;
                    p.normal[axis]=v.F(at+offsetof(mstudiovertex_t,m_vecNormal)+axis*4)*sign;
                }
                for(int axis=0;axis<2;++axis)p.uv[axis]=v.F(at+offsetof(mstudiovertex_t,m_vecTexCoord)+axis*4);
                if(tangents)for(int axis=0;axis<4;++axis)
                    p.tangent[axis]=v.F(size_t(tangents)+source*16+axis*4)*((axis==1 || axis==3)?-1.f:1.f);
                const auto weights=at+offsetof(mstudiovertex_t,m_BoneWeights);
                p.influenceCount=v.U8(weights+offsetof(mstudioboneweight_t,numbones));
                Need(p.influenceCount<=MAX_NUM_BONES_PER_VERT,"Invalid vertex bone count.");
                for(uint32_t i=0;i<p.influenceCount;++i)
                {
                    p.bones[i]=v.U8(weights+offsetof(mstudioboneweight_t,bone)+i);
                    p.weights[i]=v.F(weights+offsetof(mstudioboneweight_t,weight)+i*4);
                    Need(p.bones[i]<out.bones.size() && p.weights[i]>=0 && p.weights[i]<=1.f+1e-6f,
                        "Invalid vertex bone/weight.");
                    // Shipped VVD assets can round a unit weight one ULP above 1.
                    // Canonicalize that conversion noise before the strict Blue API boundary.
                    p.weights[i]=(std::min)(p.weights[i],1.f);
                }
                out.vertices.push_back(p);
            }
        }
        static void Triangle(DecodedModel& out,uint32_t a,uint32_t b,uint32_t c)
        {
            Need(a<out.vertices.size() && b<out.vertices.size() && c<out.vertices.size(),"Triangle references missing vertex.");
            if(a==b || b==c || c==a)return;
            Need(out.indices.size()<=12u*1024*1024-3,"Model index limit exceeded.");
            // Y 反射改变手性，交换两个顶点以保留正面朝向。
            // Reflection changes handedness; reverse winding to retain front faces.
            out.indices.insert(out.indices.end(),{a,c,b});
        }
        static void Indices(const Reader& m,const Reader& x,int checksum,DecodedModel& out)
        {
            using namespace OptimizedModel;
            x.Range(0,1,sizeof(FileHeader_t));
            Need(x.I(offsetof(FileHeader_t,version))==OPTIMIZED_MODEL_FILE_VERSION,"Unsupported VTX version.");
            Need(x.I(offsetof(FileHeader_t,checkSum))==checksum,"MDL/VTX checksum mismatch.");
            const int lods=x.I(offsetof(FileHeader_t,numLODs));Need(lods>=1 && lods<=MAX_NUM_LODS,"Invalid VTX LOD count.");
            const int bodies=m.I(offsetof(studiohdr_t,numbodyparts));
            Need(x.I(offsetof(FileHeader_t,numBodyParts))==bodies,"MDL/VTX body count mismatch.");
            const auto mb=Table(m,offsetof(studiohdr_t,numbodyparts),offsetof(studiohdr_t,bodypartindex),sizeof(mstudiobodyparts_t),65536);
            const auto xb=x.Range(x.I(offsetof(FileHeader_t,bodyPartOffset)),bodies,sizeof(BodyPartHeader_t));
            uint64_t nextVertex=0;
            for(int body=0;body<bodies;++body)
            {
                const auto mp=mb+body*sizeof(mstudiobodyparts_t),xp=xb+body*sizeof(BodyPartHeader_t);
                const int models=m.I(mp+offsetof(mstudiobodyparts_t,nummodels)),bodyBase=m.I(mp+offsetof(mstudiobodyparts_t,base));
                Need(models>=0 && models<=65536 && x.I(xp+offsetof(BodyPartHeader_t,numModels))==models,"MDL/VTX variant count mismatch.");
                const auto mm=m.Relative(mp,m.I(mp+offsetof(mstudiobodyparts_t,modelindex)),models,sizeof(mstudiomodel_t));
                const auto xm=x.Relative(xp,x.I(xp+offsetof(BodyPartHeader_t,modelOffset)),models,sizeof(ModelHeader_t));
                for(int variant=0;variant<models;++variant)
                {
                    const auto model=mm+variant*sizeof(mstudiomodel_t),xmodel=xm+variant*sizeof(ModelHeader_t);
                    const int meshCount=m.I(model+offsetof(mstudiomodel_t,nummeshes));
                    Need(meshCount>=0 && meshCount<=65536,"Invalid MDL mesh count.");
                    Need(x.I(xmodel+offsetof(ModelHeader_t,numLODs))==lods,"Inconsistent VTX model LOD count.");
                    const auto lod=x.Relative(xmodel,x.I(xmodel+offsetof(ModelHeader_t,lodOffset)),lods,sizeof(ModelLODHeader_t));
                    Need(x.I(lod+offsetof(ModelLODHeader_t,numMeshes))==meshCount,"MDL/VTX mesh count mismatch.");
                    const auto meshes=m.Relative(model,m.I(model+offsetof(mstudiomodel_t,meshindex)),meshCount,sizeof(mstudiomesh_t));
                    const auto xmeshes=x.Relative(lod,x.I(lod+offsetof(ModelLODHeader_t,meshOffset)),meshCount,sizeof(MeshHeader_t));
                    // 与 SDK Studio_SetRootLOD(0) 一样，重新建立所有模型的累计顶点基址。
                    // Rebuild runtime offsets exactly as Studio_SetRootLOD(0) does.
                    const uint64_t firstVertex=nextVertex;uint32_t meshVertexOffset=0;
                    for(int mesh=0;mesh<meshCount;++mesh)
                    {
                        const auto ma=meshes+mesh*sizeof(mstudiomesh_t),xa=xmeshes+mesh*sizeof(MeshHeader_t);
                        const int material=m.I(ma+offsetof(mstudiomesh_t,material));
                        const int count=m.I(ma+offsetof(mstudiomesh_t,vertexdata)+offsetof(mstudio_meshvertexdata_t,numLODVertexes));
                        const uint32_t offset=meshVertexOffset;
                        Need(material>=0 && uint32_t(material)<out.slots && bodyBase>0,"Invalid mesh material/body base.");
                        Need(count>=0 && firstVertex+uint64_t(offset)+uint64_t(count)<=out.vertices.size(),"Mesh vertices exceed VVD.");
                        meshVertexOffset+=uint32_t(count);
                        BlueModelMesh output{uint32_t(body),uint32_t(variant),uint32_t(bodyBase),uint32_t(material),uint32_t(out.indices.size()),0};
                        const int groups=x.I(xa+offsetof(MeshHeader_t,numStripGroups));Need(groups>=0 && groups<=65536,"Invalid VTX strip group count.");
                        const auto gb=x.Relative(xa,x.I(xa+offsetof(MeshHeader_t,stripGroupHeaderOffset)),groups,sizeof(StripGroupHeader_t));
                        for(int group=0;group<groups;++group)
                        {
                            const auto g=gb+group*sizeof(StripGroupHeader_t);
                            const int nv=x.I(g+offsetof(StripGroupHeader_t,numVerts)),ni=x.I(g+offsetof(StripGroupHeader_t,numIndices)),ns=x.I(g+offsetof(StripGroupHeader_t,numStrips));
                            Need(nv>=0 && nv<=65536 && ni>=0 && ni<=12*1024*1024 && ns>=0 && ns<=65536,"Invalid VTX strip counts.");
                            const auto vb=x.Relative(g,x.I(g+offsetof(StripGroupHeader_t,vertOffset)),nv,sizeof(Vertex_t));
                            const auto ib=x.Relative(g,x.I(g+offsetof(StripGroupHeader_t,indexOffset)),ni,2);
                            const auto sb=x.Relative(g,x.I(g+offsetof(StripGroupHeader_t,stripOffset)),ns,sizeof(StripHeader_t));
                            std::vector<uint32_t> mapping;mapping.reserve(nv);
                            for(int i=0;i<nv;++i)
                            {
                                const auto original=x.U16(vb+i*sizeof(Vertex_t)+offsetof(Vertex_t,origMeshVertID));
                                Need(original<count,"VTX original vertex exceeds MDL mesh.");
                                mapping.push_back(uint32_t(firstVertex)+uint32_t(offset)+original);
                            }
                            for(int strip=0;strip<ns;++strip)
                            {
                                const auto s=sb+strip*sizeof(StripHeader_t);
                                const int n=x.I(s+offsetof(StripHeader_t,numIndices)),first=x.I(s+offsetof(StripHeader_t,indexOffset));
                                const int sn=x.I(s+offsetof(StripHeader_t,numVerts)),sv=x.I(s+offsetof(StripHeader_t,vertOffset));
                                Need(n>=0 && first>=0 && int64_t(n)+first<=ni && sn>=0 && sv>=0 && int64_t(sn)+sv<=nv,"Invalid VTX strip range.");
                                const auto flags=x.U8(s+offsetof(StripHeader_t,flags));
                                const bool list=(flags&STRIP_IS_TRILIST)!=0,stripMode=(flags&STRIP_IS_TRISTRIP)!=0;
                                Need(list!=stripMode && (!list || n%3==0),"Invalid VTX primitive mode.");
                                auto vertex=[&](int i){const auto v=x.U16(ib+(first+i)*2);Need(v<mapping.size(),"VTX index exceeds strip group.");return mapping[v];};
                                if(list)for(int i=0;i<n;i+=3)Triangle(out,vertex(i),vertex(i+1),vertex(i+2));
                                else for(int i=2;i<n;++i)
                                {
                                    const auto a=vertex(i-2),b=vertex(i-1),c=vertex(i);
                                    if(i&1)Triangle(out,b,a,c);else Triangle(out,a,b,c);
                                }
                            }
                        }
                        output.indexCount=uint32_t(out.indices.size())-output.firstIndex;out.meshes.push_back(output);
                        Need(out.meshes.size()<=65536,"Model mesh limit exceeded.");
                    }
                    nextVertex+=meshVertexOffset;
                }
            }
            Need(nextVertex==out.vertices.size(),"LOD zero meshes do not cover the VVD vertex pool.");
        }
    public:
        static std::string Normalize(const char* input)
        {
            Need(input,"Missing model path.");size_t n=0;while(n<=1023 && input[n])++n;Need(n && n<=1023,"Invalid model path length.");
            std::string name(input,n);
            for(auto& c:name)
            {
                if(c=='\\')c='/';if(c>='A' && c<='Z')c=char(c-'A'+'a');
                Need(static_cast<unsigned char>(c)>=32 && c!=':' && c!='*' && c!='?' && c!='"' && c!='<' && c!='>' && c!='|',"Invalid model path.");
            }
            size_t start=0;while(start<=name.size())
            {
                const auto end=name.find('/',start);const auto part=name.substr(start,end==std::string::npos?name.size()-start:end-start);
                Need(!part.empty() && part!="." && part!="..","Invalid model path component.");
                if(end==std::string::npos)break;start=end+1;
            }
            Need(name.compare(0,7,"models/")==0 && name.size()>11 && name.compare(name.size()-4,4,".mdl")==0,"Expected models/*.mdl path.");
            return name;
        }
        static DecodedModel Load(const ContentSystem& content,const std::string& path)
        {
            const auto data=Read(content,path);Reader m(data);m.Range(0,1,sizeof(studiohdr_t));
            // SDK 的 Studio_ConvertStudioHdrToNewVersion 保留旧版几何布局；
            // 本批只读取共同的几何/骨骼字段，不执行旧动画缓存转换。
            // SDK conversion preserves these geometry layouts. Animation conversion is separate.
            const int version=m.I(offsetof(studiohdr_t,version));
            Need(m.I(offsetof(studiohdr_t,id))==0x54534449 && version>=44 && version<=STUDIO_VERSION,
                "Supported MDL geometry versions are 44 through 48.");
            const int length=m.I(offsetof(studiohdr_t,length));
            Need(length>=int(sizeof(studiohdr_t)) && uint64_t(length)<=data.size(),"Invalid MDL declared length.");m.limit=size_t(length);
            m.String(offsetof(studiohdr_t,name),63);
            DecodedModel out;out.name=path;
            out.hull=Bounds(m,offsetof(studiohdr_t,hull_min),offsetof(studiohdr_t,hull_max));
            out.bounds=Bounds(m,offsetof(studiohdr_t,view_bbmin),offsetof(studiohdr_t,view_bbmax));
            try{Skeleton(m,out);}catch(const std::exception& e){throw std::runtime_error(std::string("MDL skeleton: ")+e.what());}
            try{Materials(m,out);}catch(const std::exception& e){throw std::runtime_error(std::string("MDL materials: ")+e.what());}
            const int bodies=m.I(offsetof(studiohdr_t,numbodyparts));
            Table(m,offsetof(studiohdr_t,numbodyparts),offsetof(studiohdr_t,bodypartindex),sizeof(mstudiobodyparts_t),65536);
            if(bodies)
            {
                const auto stem=path.substr(0,path.size()-4);
                const auto vvd=Read(content,stem+".vvd"),vtx=Read(content,stem+".dx90.vtx");
                Vertices(Reader(vvd),m.I(offsetof(studiohdr_t,checksum)),out);
                Indices(m,Reader(vtx),m.I(offsetof(studiohdr_t,checksum)),out);
            }
            // 按 MDL 材质目录查找 VMT；未找到时保留原名，交由后续错误材质处理。
            // Resolve logical VMT names; missing materials retain their authored fallback name.
            out.materialSearchPaths.push_back("");
            for(auto& material:out.materials)
                for(auto directory:out.materialSearchPaths)
                {
                    for(auto& c:directory)if(c=='\\')c='/';
                    if(!directory.empty() && directory.back()!='/')directory.push_back('/');
                    std::string candidate=directory+material.name;
                    std::vector<uint8_t> ignored;std::string source,error;
                    if(content.ReadFile("materials/"+candidate+".vmt",ignored,source,error))
                    {CopyName(material.name,candidate);break;}
                }
            return out;
        }
    };
}
