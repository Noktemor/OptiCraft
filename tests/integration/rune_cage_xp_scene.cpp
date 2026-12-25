#include "mobs/Spawner_Rules.h"
#include "world/enchanting/Silk_Mining.h"
#include "world/blocks/Block_Interaction.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void native(){
    const auto cage=B::Dungeon_Spawner;
    ck(get_block_props(cage).harvest_tier==1,"real pickaxe requirement");
    for(int id:{82,87,92,97,1327})ck(Block_Interaction::can_harvest(cage,{B(id),1}),"any pickaxe");
    ck(!Block_Interaction::can_harvest(cage,{})&&!Block_Interaction::can_harvest(cage,{B(93),1}),"bare and axe rejected");
    Item_Stack silk{B(97),1};silk.enchant_silk_touch=1;
    ck(!Silk_Mining::captures(cage,0,silk,true),"cage never collectible");
    for(int a=0;a<15;++a)for(int b=0;b<15;++b){int n=0;
        const int total=Spawner_Rules::mining_experience([&](int lo,int hi){ck(lo==0&&hi==14,"uniform 0-14");return n++?b:a;});
        ck(total==15+a+b&&n==2,"exact two-roll formula");
    }
    Dropped_Item_Manager d;
    for(int i=0;i<4096;++i){
        std::function<void()> publish;
        ck(d.prepare_player_drops({8,7,10},cage,true,i%4,{},publish,i%2==0)&&d.size()==0,"prepare, no early publication");
        publish();const auto first=d.size();publish();ck(d.size()==first,"idempotent commit");
        int amount=0;for(const auto& item:d.get_items()){
            ck(item.stack.type==B::Experience_Orb&&item.experience>=1&&item.experience<=7,"only ordinary XP orb");amount+=item.experience;
        }
        ck(amount>=15&&amount<=43,"range independently of fortune/silk");d.clear();
    }
    std::function<void()> publish;
    ck(d.prepare_player_drops({8,7,10},cage,false,0,{},publish),"bare-hand prepare");publish();ck(d.size()==0,"no bare-hand XP");
    ck(d.prepare_blast_drops({{{8,7,10},cage,{}}},{8,7,10},2.f,publish),"blast prepare");publish();ck(d.size()==0,"no blast XP/block");
    std::cout<<"PASS 225 exact roll combinations, 4096 real staged rewards, all pickaxe tiers, silk/fortune, bare and blast controls\n";
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(std::string_view(argv[1])=="native"){native();return 0;}
    ck(argc==3,"mode/path");const std::string_view mode=argv[1];const auto root=std::filesystem::absolute(argv[2]);
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    World_File f(root/"world.json");
    if(mode=="verify"){
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"saved section");
        for(int x:{8,14,20,26})ck(b.get(x,7,10)==B::Air,"all four cages gone");
        std::ifstream in(root/"inventory.txt");Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));
        int xp=inv.total_xp();
        for(size_t i=0;i<inv.get_panel_slot_count();++i)ck(inv.get_panel_slot(i).type!=B::Dungeon_Spawner,"no cage inventory");
        std::ifstream from(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;if(from){
            ck(d.load(from),"saved physical drops");
            for(const auto& item:d.get_items()){
                ck(item.stack.type!=B::Dungeon_Spawner,"no recovered cage");
                if(item.experience){ck(item.position.x<18.f,"no XP from bare or creative cage");xp+=item.experience;}
            }
        }
        ck(xp>=30&&xp<=86,"two pickaxe rewards only");
        std::cout<<"PASS actual two pickaxe harvests, bare/creative controls; total durable XP "<<xp<<"\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh state");
    World_Settings s;s.name="Rune cage mining";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;s.day_time=.5f;
    ck(f.save(s),"settings");Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    for(int x:{8,14,20,26})b.set(x,7,10,B::Dungeon_Spawner);
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"floor and four rune cages");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B(97),1};
    auto& selected=*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1);selected={B(97),1};selected.enchant_silk_touch=1;
    std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
