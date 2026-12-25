#include "world/structures/Beacon_Logic.h"
#include "world/structures/Beacon_Beam.h"
#include "world/structures/Beacon_Mesh.h"
#include "world/blocks/Mining_Work.h"
#include "entities/effects/Status_Effects.h"
#include "entities/player/Inventory.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Block_Entity_Store.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
namespace fs=std::filesystem;using B=Block_Types;using E=Status_Effect;namespace L=Beacon_Logic;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct Case{int tier;uint8_t config;E power;int amplifier;bool regen;glm::vec3 position;};
static Case setup(std::string_view mode){
    if(mode=="primary-only")return {4,L::unconfigured,E::Speed,0,false,{16.5f,709,19.5f}};
    if(mode=="regen-click")return {4,16,E::Haste,0,true,{16.5f,709,19.5f}};
    if(mode=="remove-secondary")return {4,2,E::Resistance,0,false,{16.5f,709,19.5f}};
    if(mode=="unpaid"||mode=="unpaid-cancel")return {1,L::unconfigured,E::Speed,-1,false,{16.5f,709,19.5f}};
    if(mode=="activate")return {1,L::unconfigured,E::Speed,0,false,{16.5f,709,19.5f}};
    if(mode=="downgraded")return {1,4,E::Speed,-1,false,{16.5f,709,19.5f}};
    if(mode=="beam")return {1,3,E::Haste,0,false,{8.5f,705,16.5f}};
    if(mode=="haste")return {1,3,E::Haste,0,false,{36.5f,705,36.5f}}; // square not sphere
    if(mode=="vertical")return {1,3,E::Haste,0,false,{20.5f,742,16.5f}};
    if(mode=="upgrade")return {4,11,E::Haste,1,false,{8.5f,705,16.5f}};
    if(mode=="strength")return {3,4,E::Strength,0,false,{8.5f,705,16.5f}};
    if(mode=="regen")return {4,2,E::Resistance,0,true,{8.5f,705,16.5f}};
    if(mode=="upgrade-click")return {4,0,E::Haste,1,false,{16.5f,709,19.5f}};
    if(mode=="cancel")return {1,0,E::Speed,0,false,{16.5f,709,19.5f}};
    if(mode=="click")return {1,0,E::Haste,0,false,{16.5f,709,19.5f}};
    throw std::runtime_error("case");
}
static bool fresh(std::string_view mode){return mode=="unpaid"||mode=="unpaid-cancel"||mode=="activate"||mode=="primary-only";}
static bool interactive(std::string_view mode){return mode=="click"||mode=="upgrade-click"||mode=="cancel"||mode=="regen-click"||mode=="remove-secondary"||fresh(mode);}
static void native(){
    ck(unsigned(E::Haste)==17&&timed_status_effect_index(E::Haste)==15&&status_effect_count==16,"append stable timed id");
    for(int level=-1;level<=3;++level){
        ck(std::abs(Mining_Work::haste_mining(level)-(level<0?1.f:1.f+.2f*(level+1)))<1.e-6f,"mining rate");
        ck(std::abs(Mining_Work::haste_attack(level)-(level<0?1.f:1.f+.1f*(level+1)))<1.e-6f,"attack rate");
    }
    for(int tier=1;tier<=4;++tier)for(int meta=0;meta<256;++meta){
        ck(L::unlocked(L::focus(uint8_t(meta),tier),tier),"safe focus");
        const auto sel=L::selected_power(uint8_t(meta),tier);
        ck((sel!=L::no_power)==(L::configured(uint8_t(meta))&&L::unlocked(unsigned(meta)&7u,tier)),"configured and unlocked only");
        ck(!(L::upgraded(uint8_t(meta),tier)&&L::regeneration(uint8_t(meta),tier)),"exclusive secondary");
        const bool extra=tier==4&&sel!=L::no_power&&!(meta&L::no_secondary_bit);
        ck((L::upgraded(uint8_t(meta),tier)||L::regeneration(uint8_t(meta),tier))==extra,"only selected secondary");
        if(sel!=L::no_power)ck(L::valid_choice(sel,L::secondary(uint8_t(meta),tier),tier),"selected configuration valid");
    }
    for(int tier=1;tier<=4;++tier)for(unsigned power=0;power<5;++power)
        for(auto extra:{L::Secondary::None,L::Secondary::Regeneration,L::Secondary::Upgrade}){
            if(!L::valid_choice(power,extra,tier))continue;
            const auto cfg=L::configuration(power,extra);
            ck(L::selected_power(cfg,tier)==power&&L::secondary(cfg,tier)==extra,"exact secondary round trip");
        }
    Status_Effects haste;haste.apply(E::Haste,17,1);Status_Effects loaded;ck(loaded.deserialize(haste.serialize())&&loaded.amplifier(E::Haste)==1,"status persistence");
    loaded.update(4.f);ck(loaded.slots().front().remaining==13.f,"normal countdown");loaded.apply(E::Haste,11,0);ck(loaded.amplifier(E::Haste)==1&&loaded.slots().front().remaining==13.f,"weaker beacon cannot replace");
    loaded.apply(E::Haste,17,1);ck(loaded.slots().front().remaining==17.f,"same level refresh");loaded.update(17.f);ck(!loaded.has(E::Haste),"expires");
    Inventory payer;payer.set_mode(Game_Mode::Survival);(void)payer.try_add(B::Iron_Ingot,2);
    const size_t paySlot=Inventory::k_panel_hotbar_start;
    ck(!payer.use_panel_after_commit(paySlot,B::Iron_Ingot,[]{return false;})&&payer.get_selected_stack().count==2,"failed edit no debit");
    ck(!payer.use_panel_after_commit(paySlot,B::Gold_Ingot,[]{return true;})&&payer.get_selected_stack().count==2,"wrong payment no debit");
    ck(payer.use_panel_after_commit(paySlot,B::Iron_Ingot,[]{return true;})&&payer.get_selected_stack().count==1,"committed exactly one");
    namespace Beam=Beacon_Beam;
    for(unsigned a=0;a<16;++a)for(unsigned b=0;b<16;++b){
        std::vector<Beam::Segment> segments;
        Beam::append(segments,{0,100,0},120,[&](int y){
            if(y==102)return Glass_Panes::glass_for(a);
            if(y==105)return Glass_Panes::pane_for(b);
            return B::Air;
        });
        ck(!segments.empty()&&segments.front().bottom.y==101,"beam starts above beacon");
        int end=101;std::vector<Chunk_Vertex> vertices;std::vector<Item_Tint_Range> tints;
        for(const auto& segment:segments){ck(segment.bottom.y==end&&segment.height>0,"contiguous beam");end+=segment.height;Beacon_Mesh::append(vertices,segment,&tints);}
        ck(end==120&&vertices.size()==24*segments.size()&&Item_Tint::valid(tints,vertices.size()),"beam geometry and sparse tint ranges");
        const auto blended=Beam::blend(Beam::filters[a],Beam::filters[b]);
        ck(segments.back().pigment==(blended==0xffffff?0u:0x01000000u|blended),"sequential glass mixing");
    }
    ck(!potion_of(B::Copper_Ingot).has_value(),"no duplicate potion");
    std::cout<<"PASS 1024 tier/config combinations, Haste rates, stable status serialization and decay\n";
}
static void seed(const fs::path& root,const Case& c,std::string_view mode){
    ck(fs::create_directories(root),"fresh");World_Settings s;s.name="Beacon powers";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.day_time=.25f;s.has_player_position=true;s.player_x=c.position.x;s.player_y=c.position.y;s.player_z=c.position.z;
    s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);
    World_File f(root/"world.json");ck(f.save(s),"settings");World_Generator gen("Classic",s.seed,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);auto key=gen.get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,0,z,B::Stone);
    for(int layer=1;layer<=c.tier;++layer)for(int x=-layer;x<=layer;++x)for(int z=-layer;z<=layer;++z)grid.set(16+x,5-layer,16+z,B(257));
    if(!fresh(mode)){grid.set(16,5,16,L::block);grid.set_meta(16,5,16,c.config);}
    if(mode=="beam"){grid.set(16,7,16,Glass_Panes::glass_for(14));grid.set(16,9,16,Glass_Panes::pane_for(11));}
    if(interactive(mode)||mode=="downgraded")for(int x=15;x<=17;++x)for(int z=18;z<=20;++z)grid.set(x,4,z,B::Stone);
    ck(f.save_chunk(0,22,0,key,grid),"pyramid");
    if(mode=="haste"){Chunk_Block_Grid floor;for(int x=0;x<32;++x)for(int z=0;z<32;++z)floor.set(x,0,z,B::Stone);ck(f.save_chunk(1,22,1,key,floor),"diagonal floor");}
    if(mode=="vertical"){Chunk_Block_Grid floor;for(int x=19;x<=21;++x)for(int z=15;z<=17;++z)floor.set(x,5,z,B::Stone);ck(f.save_chunk(0,23,0,key,floor),"upper floor y741");}
    ck(f.flush_chunks(key),"flush");
    Block_Entity_Map map;if(!fresh(mode))map.emplace(glm::ivec3(16,709,16),Block_Entity::make(Block_Entity_Type::Expedition_Beacon));ck(Block_Entity_Store::save(root/("block_entities_"+key+".json"),map),"owner");
    Inventory inv;inv.set_mode(Game_Mode::Survival);if(interactive(mode))(void)inv.try_add(B::Iron_Ingot,2);std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");
}
static void verify(const fs::path& root,const Case& c,std::string_view mode){
    World_File f(root/"world.json");World_Settings s;ck(f.load(s),"metadata");Status_Effects e;ck(e.deserialize(s.player_effects),"effects");
    ck(e.amplifier(c.power)==c.amplifier,"actual power level");ck(e.has(E::Regeneration)==c.regen,"exclusive secondary");
    float duration=0;for(const auto& slot:e.slots())if(slot.effect==c.power)duration=slot.remaining;
    ck(c.amplifier<0?duration==0:duration>0&&duration<=L::effect_seconds(c.tier)+.01f,"correct pulse duration");
    if(c.amplifier<0)for(auto power:L::choices)ck(!e.has(power),"no gratis power");
    if(interactive(mode)||mode=="downgraded"){
        World_Generator gen("Classic",s.seed,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);Chunk_Block_Grid grid;ck(f.load_chunk(0,22,0,gen.get_storage_key(),grid)&&grid.get_meta(16,5,16)==(mode=="activate"||mode=="primary-only"?16:mode=="cancel"?0:mode=="upgrade-click"?11:mode=="downgraded"?4:mode=="remove-secondary"?18:mode=="regen-click"?3:fresh(mode)?L::unconfigured:19),"committed selection");
        Inventory inv;inv.set_mode(Game_Mode::Survival);std::ifstream bag(root/"inventory.txt");inv.deserialize(std::string{std::istreambuf_iterator<char>(bag),{}});if(mode!="downgraded")ck(inv.get_selected_stack().type==B::Iron_Ingot&&inv.get_selected_stack().count==((mode=="cancel"||mode=="unpaid"||mode=="unpaid-cancel")?2:1),"only one paid ingot");
    }
    std::cout<<"PASS "<<mode<<" power "<<effect_name(c.power)<<" level "<<c.amplifier+1<<" seconds "<<duration<<" regen "<<c.regen<<'\n';
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string action=argv[1];if(action=="native"){native();return 0;}
    ck(argc==4,"mode");fs::path root=argv[2];std::string mode=argv[3];auto c=setup(mode);
    if(action=="seed")seed(root,c,mode);else if(action=="verify")verify(root,c,mode);else throw std::runtime_error("action");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
