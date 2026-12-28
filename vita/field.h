#pragma once
#include "nfsu/intro_grid.h"
#include "nfsu/race_events.h"
#include "nfsu/race_audio.h"
#include "nfsu/posix_file_system.h"
#include "nfsu/race_gpu_scene.h"

namespace drive {
class Field {
    nfsu::IntroGrid grid_;
    std::vector<nfsu::RaceRivalSetup> rivals_;
    std::vector<nfsu::RaceTrafficSetup> traffic_;
    std::array<int,3> contexts_{};
    const nfsu::IntroGridActor* player_=nullptr;
    static constexpr unsigned difficulty=2;
    static void need(bool ok,const std::string& err){if(!ok)throw std::runtime_error(err);}
public:
    std::vector<nfsu::audio::RaceRemoteEngineBinding> engines;
    void load(const std::filesystem::path& root){
        using namespace nfsu;
        std::string err;
        need(load_race_grid(root,1,"240SX",difficulty,grid_,err,nullptr,nullptr,0,
            GridPlayerVisuals::compact_scene,nullptr,std::nullopt,0x12345678U),err);
        for(auto& a:grid_.actors){
            if(a.config.role==Event0Role::human){player_=&a;continue;}
            if(a.config.role!=Event0Role::opponent)continue;
            contexts_.at(rivals_.size())=a.config.selected_context;
            rivals_.push_back({a.placement_spec,a.pose,a.hull,a.config.event_label,
                a.config.visual.car,a.config.ai_mode,a.config.config_id});
            auto& p=a.config.performance;
            engines.push_back({a.config.visual.car,p?p->engine_a:0,p?p->induction:0,
                std::any_of(a.placement_spec.induction.begin(),a.placement_spec.induction.end(),
                    [](float v){return v>0.F;})});
        }
        need(player_&&player_->config.performance,"missing player");
        for(auto& a:grid_.traffic)
            traffic_.push_back({a.placement_spec,a.hull,a.assets.car_type_name,unsigned(a.assets.car_type)});
        grid_.course={};
    }
    const nfsu::CarAssets& car()const{return player_->assets;}
    const nfsu::VehicleUpgradeLevels& upgrades()const{return *player_->config.performance;}
    size_t traffic()const{return traffic_.size();}
    std::optional<std::uint32_t> sound_seed()const{
        if(grid_.startup_random)return grid_.startup_random->sound_seed;
        return {};
    }
    void visuals(nfsu::RaceGpuScene& scene){
        using namespace nfsu;
        std::string err;
        for(auto& a:grid_.actors){
            if(a.config.role==Event0Role::opponent){
                const auto exhaust=a.exhaust_anchors;
                const auto damage=car_damage_layout(*a.frame,a.shadow.low,a.shadow.high);
                need(scene.add_rival(std::move(a.frame->scene),std::move(a.base_instances),
                    a.frame->skin_binding.source,std::move(a.shadow),err,false,a.glow_anchors,
                    &a.hull,std::move(a.neon),exhaust,damage,std::move(a.stop_images)),err);
            }
            a.frame.reset();
        }
        for(auto& a:grid_.traffic){
            need(scene.add_rival(std::move(a.frame->scene),std::move(a.base_instances),
                kNoHandle,std::move(a.shadow),err,true,a.glow_anchors,&a.hull),err);
            a.frame.reset();
        }
    }
    void configure(nfsu::RaceRun& race){
        std::string err;
        need(race.set_event(1,err),err);
        need(race.set_difficulty(difficulty,err),err);
        need(race.set_car(car().car_type_name,err),err);
        need(race.set_intro_grid(player_->pose,player_->hull,rivals_,contexts_,err,player_->config.final_grid),err);
        need(race.set_intro_traffic(traffic_,err,grid_.startup_random?
            std::optional{grid_.startup_random->before_world}:std::nullopt),err);
        need(race.set_performance_levels(upgrades(),err),err);
    }
};
}
