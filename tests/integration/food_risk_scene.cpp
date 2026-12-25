#include "utils/configs/Config_Player.h"
#include "entities/player/Food_Risk.h"
#include "entities/player/Player.h"
#include "entities/player/Inventory.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void hunger(Player& p){p.set_hunger_enabled(true);p.add_exhaustion((p.get_saturation()+8.f)*Config::hunger_exhaustion_threshold);p.update_hunger(.01f);}
static void native(){
    unsigned rolls=0,actual=0;
    for(int i=0;i<100;++i)rolls+=Food_Risk::chicken_hunger(i);
    ck(rolls==30&&!Food_Risk::chicken_hunger(-1)&&!Food_Risk::chicken_hunger(100),"30 percent");
    for(int i=0;i<256;++i){
        Player p;p.set_hunger_enabled(true);ck(!p.eat_item(B::Raw_Chicken,2,1.2f)&&p.effects().empty(),"full player refuses");
        hunger(p);const auto f=p.get_food_level();ck(p.eat_item(B::Raw_Chicken,2,1.2f)&&p.get_food_level()==f+2,"chicken eaten");
        if(p.effects().has(Status_Effect::Hunger)){++actual;for(auto& e:p.effects().slots())if(e.effect==Status_Effect::Hunger)ck(e.remaining==30.f&&e.amplifier==0,"hunger duration");}
        Player cooked;hunger(cooked);ck(cooked.eat_item(B::Cooked_Chicken,6,7.2f)&&cooked.effects().empty(),"cooked safe");
        Player eye;eye.set_hunger_enabled(true);ck(!eye.eat_item(B::Spider_Eye,2,3.2f)&&eye.effects().empty(),"full eye refused");
        hunger(eye);const auto before=eye.get_food_level();ck(eye.eat_item(B::Spider_Eye,2,3.2f)&&eye.get_food_level()==before+2,"eye eaten");
        ck(eye.effects().has(Status_Effect::Poison),"eye always poisons");
        for(auto& e:eye.effects().slots())if(e.effect==Status_Effect::Poison)ck(e.remaining==5.f&&e.amplifier==0,"poison duration");
    }
    ck(actual>30&&actual<130,"actual stochastic hunger within broad bounds");
    std::cout<<"PASS 100 exact rolls; 256 raw, cooked and eye trials; actual hunger "<<actual<<"/256.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto& p=get_block_props(B::Spider_Eye);ck(p.food_points==2&&std::abs(p.food_saturation-3.2f)<.001f,"registered food");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];
    if(mode=="native"){native();return 0;}
    World_File file(root/"world.json");World_Settings s;
    if(mode=="verify"){
        ck(file.load(s)&&s.player_vitals&&s.player_vitals->food==14,"saved nutrition");
        Status_Effects effects;ck(effects.deserialize(s.player_effects)&&effects.has(Status_Effect::Poison),"saved active eye poison");
        std::ifstream in(root/"inventory.txt");ck(bool(in),"inventory");Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(std::string{std::istreambuf_iterator<char>(in),{}});
        for(unsigned i=0;i<2;++i)ck(inv.get_hotbar_slot(i).is_empty(),"exactly one of each food consumed");
        std::cout<<"PASS actual raw chicken + spider eye consumption, food14 and poison snapshot.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    s.name="Raw food risk";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=12.5f;s.player_y=8;s.player_z=12.5f;s.player_vitals=Player_Vitals::State{};s.player_vitals->food=10;s.player_vitals->saturation=0.f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=7;++y)grid.set(x,y,z,B::Stone);
    ck(file.save_chunk(0,0,0,g.get_storage_key(),grid)&&file.flush_chunks(g.get_storage_key()),"flat terrain");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Raw_Chicken,1};*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1)={B::Spider_Eye,1};
    std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"two foods");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
