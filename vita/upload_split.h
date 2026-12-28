#pragma once
#include <cstddef>

namespace drive {
// The single-block upload has failed. Free CDRAM is an aggregate, not
// the size of its largest hole. Try successively smaller primary blocks
// at whole texture boundaries. span(i) is zero for immovable resources.
template<class Span,class Allocate>
bool split_upload(std::size_t count,std::size_t total,std::size_t budget,std::size_t available,
                  Span span,Allocate allocate) {
    constexpr std::size_t mib=1024*1024,page=mib/4;
    const auto round_up=[](std::size_t n,std::size_t unit){return (n+unit-1)/unit*unit;};
    auto previous=round_up(total,page);
    auto main=total;
    while(count){
        const auto bytes=span(--count);
        if(!bytes)continue;
        if(bytes>=main)return false;
        main-=bytes;
        const auto primary=round_up(main,page);
        if(primary>budget||primary>=previous)continue;
        previous=primary;
        const auto secondary=round_up(total-main,page);
        if(secondary<=budget-primary&&allocate(count,primary,secondary,false))return true;
        const auto physical=round_up(total-main,mib);
        if(physical<=available&&allocate(count,primary,physical,true))return true;
    }
    return false;
}
}
