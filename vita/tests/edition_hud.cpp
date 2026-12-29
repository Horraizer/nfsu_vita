#include "car_stream.h"
#include "hud_layout.h"
#include <iostream>
#include <stdexcept>
using namespace nfsu;
int main(int argc,char** argv) {
    if(argc!=5)return 2;
    const car_stream::Hashes need{
        0x4F9F0245,0xC41B7346,0x3897E447,0x40FE164F,
        0x88DF62DF,0x25AEEEB6,0x94892E04,0xD5D99FA0,
        0xE1836AC5,0x22D3DC61,0x2E7DA786,0x6FCE1922
    };
    for(int n=0;n<4;++n) {
        std::filesystem::path root(argv[n+1]);
        std::string error;
        std::ifstream stream(root/"Global/INGAMEB.BUN",std::ios::binary);
        car_stream::Bytes ingame(std::istreambuf_iterator<char>{stream},{});
        const hud::Layout* layout=nullptr;
        if(!stream||ingame.empty()||!hud::identify(ingame,layout,error)||
           static_cast<int>(hud::edition_of(layout))!=n) throw std::runtime_error("wrong HUD");
        car_stream::Bytes subset;
        const auto path=root/"Global/DYNTEX.BIN";
        if(car_stream::read(path,true,need,subset)!=car_stream::Result::ok ||
           !hud::verify(subset,hud::Bank::dial_subset,layout,error))throw std::runtime_error("dial mismatch");
        if(layout){
            std::ifstream full(path,std::ios::binary);
            car_stream::Bytes file(std::istreambuf_iterator<char>{full},{});
            if(!hud::verify(file,hud::Bank::dynamic,layout,error) ||
               hud::verify(subset,hud::Bank::dynamic,layout,error) ||
               hud::verify(file,hud::Bank::dial_subset,layout,error))throw std::runtime_error("identity confusion");
            for(const auto& other:hud::layouts)if(&other!=layout && hud::verify(subset,hud::Bank::dial_subset,&other,error))
                throw std::runtime_error("cross-edition subset");
            subset.back()^=1;
            if(hud::verify(subset,hud::Bank::dial_subset,layout,error))throw std::runtime_error("damaged subset");
        }
        std::cout<<"PASS edition="<<n<<" bytes="<<subset.size()<<std::endl;
    }
}
