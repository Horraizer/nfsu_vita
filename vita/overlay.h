#pragma once
#include "nfsu/race_hud.h"
#include "nfsu/frontend.h"
#include "renderer.h"
#include <vita2d.h>
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace drive {
// The common builders own layout, digits, lap clocks and route geometry.
// The Vita overlay maps the resulting logical pixels to one native display.
class Overlay {
    unsigned atlas_height_=0;
    vita2d_texture* atlas_=nullptr;
    vita2d_texture* route_=nullptr;
    void load_route(const unsigned char* src,unsigned w){
        route_=vita2d_create_empty_texture(256,256);
        if(!route_)throw std::runtime_error("route memory");
        route_->gxm_rtgt=nullptr;route_->depth_UID=0;
        auto* data=static_cast<unsigned char*>(vita2d_texture_get_datap(route_));
        auto spread=[](unsigned i){
            i=(i|(i<<4))&0x0f0f;
            i=(i|(i<<2))&0x3333;
            return (i|(i<<1))&0x5555;
        };
        // The atlas contains unrelated artwork immediately outside this
        // square. Give the route a separate repeating texture with the same
        // bilinear samples on either side of its seam.
        for(unsigned y=0;y<256;y++)for(unsigned x=0;x<256;x++)
            std::memcpy(data+4*(2*spread(x)+spread(y)),src+4*((y+1)*w+513+x),4);
        auto* t=&route_->gxm_tex;
        if(sceGxmTextureInitSwizzled(t,data,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,256,256,1)<0)
            throw std::runtime_error("route texture");
        sceGxmTextureSetUAddrMode(t,SCE_GXM_TEXTURE_ADDR_REPEAT);
        sceGxmTextureSetVAddrMode(t,SCE_GXM_TEXTURE_ADDR_REPEAT);
        vita2d_texture_set_filters(route_,SCE_GXM_TEXTURE_FILTER_LINEAR,SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
public:
    Overlay()=default;
    Overlay(const Overlay&)=delete;
    Overlay& operator=(const Overlay&)=delete;
    ~Overlay(){
        if(atlas_){vita2d_wait_rendering_done();vita2d_free_texture(atlas_);}
        if(route_)vita2d_free_texture(route_);
    }
    void load(unsigned w,unsigned h,const std::vector<unsigned char>& rgba,bool hud=true,
              const nfsu::FrontendArt* source=nullptr,const nfsu::FrontendArt* footer=nullptr,
              const nfsu::RaceLoadingArt* loading=nullptr){
        atlas_height_=h;
        const auto rows=footer?footer->upload_atlas().height:0;
        if(loading&&(hud||source||footer))throw std::runtime_error("invalid loading overlay");
        if(footer && (!hud||source||!rows||rows>=h))throw std::runtime_error("invalid HUD footer");
        const auto base=h-rows;
        if(atlas_||!w||!h||w>4096||h>4096||((source||loading)?hud:rgba.size()!=size_t(w)*base*4))
            throw std::runtime_error("overlay dimensions");
        atlas_=vita2d_create_empty_texture(w,h);
        if(!atlas_)throw std::runtime_error("overlay memory");
        // Non-target allocations in libvita2d do not own these handles.
        atlas_->gxm_rtgt=nullptr;atlas_->depth_UID=0;
        auto* dst=static_cast<unsigned char*>(vita2d_texture_get_datap(atlas_));
        const auto stride=vita2d_texture_get_stride(atlas_);
        if(loading)loading->write_atlas(dst,stride,w,h);
        else if(source)source->write_atlas(dst,stride,w,h);
        else for(unsigned y=0;y<base;++y)std::memcpy(dst+stride*y,rgba.data()+4*w*y,4*w);
        if(footer)footer->write_atlas(dst+stride*base,stride,w,rows);
        if(hud&&w==nfsu::kRaceHudAtlasWidth&&base>=257)load_route(rgba.data(),w);
        vita2d_texture_set_filters(atlas_,SCE_GXM_TEXTURE_FILTER_LINEAR,SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
    void draw(Renderer& gpu,const nfsu::TrackVertex* v,size_t quads,unsigned width,unsigned height,vita2d_texture_vertex* out,const unsigned char* blend=nullptr){
        if(!quads||!atlas_)return;
        if(!width||!height||quads>nfsu::kFrontendUiMaxQuads)throw std::runtime_error("HUD capacity");

        if(!out)throw std::runtime_error("HUD vertices");
        const float sx=960.f/width,sy=544.f/height;
        static constexpr int corners[]={0,1,2,0,2,3};
        unsigned last=0;bool add=false;
        size_t start=0;
        for(size_t i=0;i<quads;i++){
            auto* a=v+4*i;
            const bool route=route_&&a->pz>0;
            const bool twice=!blend&&a->pz==nfsu::kRaceHudModulate2xVertexZ;
            const bool indexed=route||twice||overlay_gradient(a);
            unsigned tint=0;
            std::memcpy(&tint,a->color,4);
            const bool next=blend&&blend[i];
            if(i>start&&(last!=tint||next!=add||indexed)){
                vita2d_draw_array_textured(atlas_,SCE_GXM_PRIMITIVE_TRIANGLES,out+6*start,6*(i-start),last);
                start=i;
            }
            if(next!=add){add=next;vita2d_set_blend_mode_add(add);}
            if(indexed){
                gpu.draw_overlay_quad(route?route_:atlas_,a,width,height,atlas_height_,out+i*6,route,twice,add);
                start=i+1;
                continue;
            }
            last=tint;
            for(unsigned j=0;j<6;j++){
                const auto& p=a[corners[j]];
                out[i*6+j]={p.px*sx,p.py*sy,.5f,p.u,p.v};
            }
        }
        if(quads>start)vita2d_draw_array_textured(atlas_,SCE_GXM_PRIMITIVE_TRIANGLES,out+6*start,6*(quads-start),last);
        if(add)vita2d_set_blend_mode_add(0);
    }
};
}
