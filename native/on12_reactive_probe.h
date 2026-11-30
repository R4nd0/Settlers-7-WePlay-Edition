#pragma once
#include "on12_motion_assets.h"
#include <d3d9.h>
#include <wrl/client.h>
#include <array>
#include <vector>
#include <ostream>
#include <unordered_map>

namespace On12Graphics {
// Read-only bounded capture. It establishes no reactive or temporal proof.
class ReactiveProbe {
public:
    static constexpr DWORD MaxTextureIdentities=2048;
    static constexpr size_t MaxReportBytes=8*1024*1024;
    struct Entry {
        std::string vertex,pixel;
        // Target identity, dimensions/format, viewport, geometry/projection,
        // then alpha/blend/color/depth states in the order emitted by Json.
        std::array<DWORD,18> state{};
        std::array<DWORD,4> separate_alpha{};
        // bound, type, width, height, depth, format, usage, pool, levels.
        std::array<std::array<DWORD,10>,16> textures{};
        DWORD target_texture=0;HRESULT target_texture_result=E_NOINTERFACE;
        std::uint64_t count=0,first_frame=0,last_frame=0,first_draw=0,last_draw=0;
    };
    ReactiveProbe():owner_(GetCurrentThreadId()){}
    bool Arm(DWORD sequence,DWORD frames){
        if(!Own()||sequence<=sequence_||frames<2||frames>4)return false;
        DropReferences();rows_.clear();sequence_=sequence;requested_=frames;captured_=0;draws_=failures_=dropped_=0;texture_identity_count_=texture_identity_overflow_=0;in_frame_=false;return true;
    }
    bool Active()const{return requested_&&captured_<requested_;}
    DWORD Sequence()const{return sequence_;}
    DWORD TextureIdentity(IUnknown* object){
        if(!Own()||!Active()||!in_frame_||!object)return 0;
        Microsoft::WRL::ComPtr<IUnknown> identity;if(FAILED(object->QueryInterface(IID_PPV_ARGS(&identity)))||!identity)return 0;
        const auto found=texture_ids_.find(identity.Get());if(found!=texture_ids_.end())return found->second;
        if(texture_objects_.size()>=MaxTextureIdentities){++texture_identity_overflow_;return 0;}
        const DWORD id=static_cast<DWORD>(texture_objects_.size()+1);const auto inserted=texture_ids_.emplace(identity.Get(),id);
        try{texture_objects_.push_back(std::move(identity));}catch(...){texture_ids_.erase(inserted.first);throw;}
        texture_identity_count_=id;return id;
    }
    DWORD TargetTextureIdentity(IDirect3DSurface9* surface,HRESULT& result){
        result=S_FALSE;if(!Own()||!Active()||!in_frame_||!surface)return 0;
        Microsoft::WRL::ComPtr<IUnknown> container;result=surface->GetContainer(IID_PPV_ARGS(&container));if(FAILED(result)||!container)return 0;
        Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> texture;result=container.As(&texture);if(FAILED(result)||!texture)return 0;
        const DWORD identity=TextureIdentity(texture.Get());if(!identity)result=E_FAIL;return identity;
    }
    bool Keys(IDirect3DDevice9* device,std::string& vertex,std::string& pixel){
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;Microsoft::WRL::ComPtr<IDirect3DPixelShader9> ps;
        return Own()&&device&&SUCCEEDED(device->GetVertexShader(&vs))&&SUCCEEDED(device->GetPixelShader(&ps))&&vs&&ps
            &&ShaderKey(vs.Get(),true,vertex)&&ShaderKey(ps.Get(),false,pixel);
    }
    void Begin(std::uint64_t frame){if(Own()&&Active()&&frame){frame_=frame;frame_draws_=0;in_frame_=true;}}
    template<class Read> void Observe(Read read){
        if(!Own()||!Active()||!in_frame_)return;++draws_;if(++frame_draws_>32768){++dropped_;return;}
        try{Entry entry;if(!read(entry)||!Key(entry.vertex)||!Key(entry.pixel)){++failures_;return;}
            for(auto& row:rows_)if(row.vertex==entry.vertex&&row.pixel==entry.pixel&&row.state==entry.state&&row.textures==entry.textures
                &&row.separate_alpha==entry.separate_alpha&&row.target_texture==entry.target_texture&&row.target_texture_result==entry.target_texture_result){++row.count;row.last_frame=frame_;row.last_draw=draws_;return;}
            if(rows_.size()>=1024){++dropped_;return;}entry.count=1;entry.first_frame=entry.last_frame=frame_;entry.first_draw=entry.last_draw=draws_;rows_.push_back(std::move(entry));
        }catch(...){++failures_;}
    }
    void Observe(IDirect3DDevice9* logical,IDirect3DDevice9* physical,bool geometry,UINT projection){
        Observe([&](Entry& entry){
            if(!logical||!physical)return false;
            Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;Microsoft::WRL::ComPtr<IDirect3DPixelShader9> ps;
            Microsoft::WRL::ComPtr<IDirect3DSurface9> target;D3DSURFACE_DESC desc{};D3DVIEWPORT9 viewport{};
            if(FAILED(logical->GetVertexShader(&vs))||FAILED(logical->GetPixelShader(&ps))||!vs||!ps
                ||FAILED(physical->GetRenderTarget(0,&target))||!target||FAILED(target->GetDesc(&desc))||FAILED(physical->GetViewport(&viewport)))return false;
            if(!ShaderKey(vs.Get(),true,entry.vertex)||!ShaderKey(ps.Get(),false,entry.pixel))return false;
            DWORD id=0;for(size_t n=0;n<targets_.size();++n)if(targets_[n].Get()==target.Get()){id=static_cast<DWORD>(n+1);break;}
            if(!id){if(targets_.size()>=64)return false;targets_.push_back(target);id=static_cast<DWORD>(targets_.size());}
            entry.state={id,desc.Width,desc.Height,static_cast<DWORD>(desc.Format),viewport.Width,viewport.Height,geometry?1u:0u,projection,0,0,0,0,0,0,0,0,viewport.X,viewport.Y};
            const D3DRENDERSTATETYPE states[]{D3DRS_ALPHABLENDENABLE,D3DRS_SRCBLEND,D3DRS_DESTBLEND,D3DRS_BLENDOP,D3DRS_COLORWRITEENABLE,D3DRS_ZWRITEENABLE,D3DRS_ALPHATESTENABLE,D3DRS_ALPHAFUNC};
            for(UINT n=0;n<8;++n)if(FAILED(logical->GetRenderState(states[n],&entry.state[8+n])))return false;
            const D3DRENDERSTATETYPE alpha_states[]{D3DRS_SEPARATEALPHABLENDENABLE,D3DRS_SRCBLENDALPHA,D3DRS_DESTBLENDALPHA,D3DRS_BLENDOPALPHA};
            for(UINT n=0;n<4;++n)if(FAILED(logical->GetRenderState(alpha_states[n],&entry.separate_alpha[n])))return false;
            entry.target_texture=TargetTextureIdentity(target.Get(),entry.target_texture_result);
            for(UINT slot=0;slot<entry.textures.size();++slot){auto& info=entry.textures[slot];
            Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> texture;if(FAILED(physical->GetTexture(slot,&texture)))return false;
            if(texture){info[0]=1;info[1]=texture->GetType();info[4]=1;info[8]=texture->GetLevelCount();info[9]=TextureIdentity(texture.Get());if(!info[9])return false;D3DSURFACE_DESC description{};
                if(texture->GetType()==D3DRTYPE_TEXTURE){Microsoft::WRL::ComPtr<IDirect3DTexture9> value;if(FAILED(texture.As(&value))||FAILED(value->GetLevelDesc(0,&description)))return false;}
                else if(texture->GetType()==D3DRTYPE_CUBETEXTURE){Microsoft::WRL::ComPtr<IDirect3DCubeTexture9> value;if(FAILED(texture.As(&value))||FAILED(value->GetLevelDesc(0,&description)))return false;}
                else if(texture->GetType()==D3DRTYPE_VOLUMETEXTURE){Microsoft::WRL::ComPtr<IDirect3DVolumeTexture9> value;D3DVOLUME_DESC volume{};
                    if(FAILED(texture.As(&value))||FAILED(value->GetLevelDesc(0,&volume)))return false;
                    description.Width=volume.Width;description.Height=volume.Height;description.Format=volume.Format;description.Usage=volume.Usage;description.Pool=volume.Pool;info[4]=volume.Depth;}
                else return false;
                info[2]=description.Width;info[3]=description.Height;info[5]=description.Format;info[6]=description.Usage;info[7]=description.Pool;}}
            return true;
        });
    }
    bool End(){if(!Own()||!Active()||!in_frame_)return false;in_frame_=false;++captured_;if(!Active())DropReferences();return captured_==requested_;}
    void Stop(){if(Own()){in_frame_=false;requested_=0;DropReferences();}}
    void Json(std::ostream& out)const{
        out<<"{\"format\":\"s7-on12-reactive-inputs-v1\",\"sequence\":"<<sequence_<<",\"requested\":"<<requested_<<",\"captured\":"<<captured_
            <<",\"draws\":"<<draws_<<",\"failures\":"<<failures_<<",\"dropped\":"<<dropped_
            <<",\"texture_identities\":"<<texture_identity_count_<<",\"texture_identity_overflow\":"<<texture_identity_overflow_
            <<",\"rendering_changed\":false,\"reactive_qualified\":false,\"rows\":[";
        const char* names[]{"target","width","height","format","viewport_width","viewport_height","geometry","projection","blend","src","dst","op","write","zwrite","alpha_test","alpha_func","viewport_x","viewport_y"};
        const char* legacy[]{"texture7_bound","texture7_type","texture7_width","texture7_height","texture7_format","texture7_usage","texture7_pool","texture7_levels"};
        const UINT legacy_indices[]{0,1,2,3,5,6,7,8};
        const char* texture_names[]{"bound","type","width","height","depth","format","usage","pool","levels","identity"};
        bool comma=false;for(const auto& row:rows_){if(comma)out<<',';comma=true;out<<"{\"vertex\":\""<<row.vertex<<"\",\"pixel\":\""<<row.pixel<<"\",\"count\":"<<row.count
                <<",\"first_frame\":"<<row.first_frame<<",\"last_frame\":"<<row.last_frame<<",\"first_draw\":"<<row.first_draw<<",\"last_draw\":"<<row.last_draw;
            for(UINT n=0;n<row.state.size();++n)out<<",\""<<names[n]<<"\":"<<row.state[n];
            out<<",\"separate_alpha\":"<<row.separate_alpha[0]<<",\"src_alpha\":"<<row.separate_alpha[1]<<",\"dst_alpha\":"<<row.separate_alpha[2]<<",\"op_alpha\":"<<row.separate_alpha[3];
            out<<",\"target_texture\":"<<row.target_texture<<",\"target_texture_result\":"<<static_cast<long>(row.target_texture_result);
            for(UINT n=0;n<8;++n)out<<",\""<<legacy[n]<<"\":"<<row.textures[7][legacy_indices[n]];
            out<<",\"textures\":[";for(UINT slot=0;slot<row.textures.size();++slot){if(slot)out<<',';out<<"{\"slot\":"<<slot;
                for(UINT n=0;n<row.textures[slot].size();++n)out<<",\""<<texture_names[n]<<"\":"<<row.textures[slot][n];out<<'}';}out<<"]}";}out<<"]}";
    }
private:
    struct Shader {Microsoft::WRL::ComPtr<IUnknown> object;bool vertex=false;std::string key;};
    bool Own()const{return owner_==GetCurrentThreadId();}
    static bool Key(const std::string& key){if(key.size()!=64)return false;for(const auto c:key)if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;return true;}
    template<class T> bool ShaderKey(T* shader,bool vertex,std::string& key){
        for(const auto& value:shaders_)if(value.object.Get()==static_cast<IUnknown*>(shader)&&value.vertex==vertex){key=value.key;return true;}
        if(shaders_.size()>=1024)return false;UINT bytes=0;if(FAILED(shader->GetFunction(nullptr,&bytes))||bytes<16||bytes>65536)return false;
        std::vector<unsigned char> code(bytes);if(FAILED(shader->GetFunction(code.data(),&bytes))||bytes!=code.size()||!ExecutableShaderKey(code.data(),bytes,key))return false;
        Shader value;value.object=shader;value.vertex=vertex;value.key=key;shaders_.push_back(std::move(value));return true;
    }
    void DropReferences(){shaders_.clear();targets_.clear();texture_ids_.clear();texture_objects_.clear();}
    DWORD owner_=0,sequence_=0,requested_=0,captured_=0,frame_draws_=0;
    std::uint64_t frame_=0,draws_=0,failures_=0,dropped_=0;bool in_frame_=false;
    std::vector<Entry> rows_;std::vector<Shader> shaders_;std::vector<Microsoft::WRL::ComPtr<IDirect3DSurface9>> targets_;
    std::unordered_map<IUnknown*,DWORD> texture_ids_;std::vector<Microsoft::WRL::ComPtr<IUnknown>> texture_objects_;
    DWORD texture_identity_count_=0,texture_identity_overflow_=0;
};
}
