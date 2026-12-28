#pragma once
#include <cassert>
struct vita2d_texture {};
namespace mock {
inline unsigned begins=0,ends=0,reset=0;
inline bool active=false;
}
inline void vita2d_start_drawing(){
    assert(!mock::active);mock::active=true;++mock::begins;
}
inline void vita2d_start_drawing_advanced(vita2d_texture* t,int){
    assert(t);vita2d_start_drawing();
}
inline void vita2d_end_drawing(){
    assert(mock::active);mock::active=false;++mock::ends;
}
constexpr int SCE_GXM_STENCIL_OP_KEEP=0,SCE_GXM_REGION_CLIP_NONE=0,
              SCE_GXM_STENCIL_FUNC_ALWAYS=0,SCE_GXM_DEPTH_FUNC_ALWAYS=0,SCE_GXM_DEPTH_WRITE_ENABLED=1;
inline void* vita2d_get_context(){return nullptr;}
inline void sceGxmSetRegionClip(void*,int,int,int,int,int){assert(mock::active);mock::reset|=1;}
inline void sceGxmSetFrontStencilFunc(void*,int,int,int,int,int,int){assert(mock::active);mock::reset|=2;}
inline void sceGxmSetFrontDepthFunc(void*,int){assert(mock::active);mock::reset|=4;}
inline void sceGxmSetFrontDepthWriteEnable(void*,int){assert(mock::active);mock::reset|=8;}
inline void vita2d_set_blend_mode_add(int add){assert(mock::active&&!add);mock::reset|=16;}
