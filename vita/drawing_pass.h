#pragma once
#include <vita2d.h>
#include <stdexcept>

namespace drive {
// One owner follows the frame across offscreen passes, blur and overlays.
// A failed pass must end before any wait, unmap or error-screen draw.
// Presentation remains the caller's last step on the success path only.
class DrawingPass {
    bool active_=false;
public:
    DrawingPass()=default;
    DrawingPass(const DrawingPass&)=delete;
    DrawingPass& operator=(const DrawingPass&)=delete;
    void begin(vita2d_texture* target=nullptr){
        if(active_)throw std::logic_error("nested drawing pass");
        if(target)vita2d_start_drawing_advanced(target,0);
        else vita2d_start_drawing();
        active_=true;
    }
    void finish() noexcept {
        if(!active_)return;
        vita2d_end_drawing();
        active_=false;
    }
    static void restore() noexcept {
        auto* g=vita2d_get_context();
        constexpr auto keep=SCE_GXM_STENCIL_OP_KEEP;
        sceGxmSetRegionClip(g,SCE_GXM_REGION_CLIP_NONE,0,0,0,0);
        sceGxmSetFrontStencilFunc(g,SCE_GXM_STENCIL_FUNC_ALWAYS,keep,keep,keep,255,255);
        sceGxmSetFrontDepthFunc(g,SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_ENABLED);
        vita2d_set_blend_mode_add(0);
    }
    ~DrawingPass(){
        if(!active_)return;
        restore();
        finish();
    }
};
} // namespace drive
