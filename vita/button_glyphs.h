// The four private glyphs live in each existing font image, including the
// software loading screen. Never substitute a letter inside a player's name.
static void add_vita_buttons(RaceLapHudFont& font,Image& image) {
    const auto cap=std::find_if(font.glyphs.begin(),font.glyphs.end(),
        [](const RaceLapHudGlyph& g){return g.code=='A';});
    if(cap==font.glyphs.end())throw std::runtime_error("Vita button metrics");
    const int height=std::clamp<int>(cap->height+2,12,42);
    const int top=cap->bearing_y+(int(cap->height)-height)/2;
    const unsigned y0=image.height+2;
    if(image.width<4u*(height+4))throw std::runtime_error("Vita button strip width");
    image.height+=height+4;
    image.rgba.resize(size_t(image.width)*image.height*4,0);
    for(int k=0;k<4;k++){
        const int left=2+k*(height+4);
        RaceLapHudGlyph g;
        g.code=1+k;g.x=left;g.y=y0;g.width=g.height=height;
        g.bearing_x=1;g.bearing_y=top;g.advance=height+2;
        font.glyphs.insert(font.glyphs.begin()+k,g);
        for(int j=0;j<height;++j)for(int i=0;i<height;++i){
            int hits=0;
            for(int b=0;b<4;b++)for(int a=0;a<4;a++){
                const float x=(i+(a+.5f)*.25f)*2.f/height-1;
                const float y=(j+(b+.5f)*.25f)*2.f/height-1;
                const float ax=std::abs(x),ay=std::abs(y);
                const float tri=std::max(y-.68f,(1.72f*ax-y-.82f)*.5f);
                const float dist=k==0?std::max(std::abs(ax-ay)*.707f,std::max(ax,ay)-.70f):
                    k==1?std::abs(std::sqrt(x*x+y*y)-.77f):
                    k==2?std::abs(tri):std::abs(std::max(ax,ay)-.71f);
                if(dist<.118f)++hits;
            }
            auto* out=image.rgba.data()+4*((y0+j)*image.width+left+i);
            out[0]=out[1]=out[2]=255;out[3]=(hits*255+8)/16;
        }
    }
}
