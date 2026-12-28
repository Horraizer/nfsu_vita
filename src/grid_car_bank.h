#pragma once
#include "nfsu/stock_frame.h"
#include <utility>

namespace nfsu {
#ifdef __vita__
bool read_vita_car_inputs(const std::filesystem::path&,const CarAssets&,
                           StockFrameInputs&,bool tuned,std::string& error);
// Untuned traffic reuses only the four fixed input files of one roster.
// No input or parsed view may survive the call that assembles the fleet.
class VitaTrafficBank {
    const std::filesystem::path root_;
public:
    explicit VitaTrafficBank(const std::filesystem::path& root):root_(root){}
    StockFrameInputs inputs;
    bool load(const CarAssets&,std::string& error);
};
#endif
// A single synchronous grid load. Frames borrowing this bank must have
// transferred their scene and anchors before loading the next opponent.
class GridCarBank {
    const std::filesystem::path root_;
public:
    explicit GridCarBank(const std::filesystem::path& root):root_(root){}
    GridCarBank(const GridCarBank&)=delete;
    GridCarBank& operator=(const GridCarBank&)=delete;
    StockFrameInputs inputs;
    StockFrameGeometryCache geometry;
#ifdef __vita__
    // The current frame borrows inputs, never the next raw file.
    // A complete miss is always handled by load() on the owning thread.
    void prefetch_body(const std::string& path) noexcept;
    void retain_player(StockFrameInput&& body) noexcept {ahead_=std::move(body);}
private:
    StockFrameInput ahead_;
public:
#endif
    bool load(const CarAssets&,std::string& error);
};
}
