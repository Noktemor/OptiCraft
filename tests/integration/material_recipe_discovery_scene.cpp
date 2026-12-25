#include "world/crafting/Recipe_Discovery.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <fstream>
#include <iostream>
#include <filesystem>
#include <stdexcept>
using B=Block_Types;namespace D=Recipe_Discovery;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static const Recipe& find(std::string_view name,const Recipe_Registry& r){
    for(const auto& x:r.entries())if(x.name==name)return x;
    throw std::runtime_error("missing recipe");
}
static void native(){
    const auto& reg=Recipe_Registry::get_instance();
    D::Stock a,b;a.add(B(57),1);a.add(B(16),1);b.add(B(16),1);b.add(B(57),1);
    ck(a==b&&a.size==2,"canonical inventory signature");
    auto c=a;c.add(B(57),100);ck(c.entries[0].count<=9&&c.entries[1].count<=9,"saturated material count");
    int planks=-1;const auto& stick=find("stick",reg);for(int tag:stick.shaped_tags)if(tag>=0)planks=tag;
    ck(planks>=0,"real tag");
    Recipe overlap;overlap.shaped_width=2;overlap.shaped_height=1;overlap.shaped_tags[0]=planks;overlap.shaped_grid[1]=B(57);
    ck(D::sufficient(overlap,a,reg),"overlapping tag allocated around exact requirement");
    D::Stock one;one.add(B(57),1);ck(!D::sufficient(overlap,one,reg),"one item cannot pay two cells");
    unsigned full=0,negative=0;
    for(const auto& recipe:reg.entries()){
        const auto pattern=Recipe_Book::pattern(recipe);std::vector<B> materials;bool valid=true;
        for(const auto& need:pattern){
            if(need.item==B::Air&&need.tag<0)continue;
            if(need.tag<0){materials.push_back(need.item);continue;}
            const auto options=reg.tag_members(need.tag);
            auto at=std::find_if(options.begin(),options.end(),[&](B id){return Workbench_Arrangement::Detail::accepts(need,id,recipe,reg);});
            if(at==options.end()){valid=false;break;}
            materials.push_back(*at);
        }
        if(!valid||materials.empty())continue;
        D::Stock enough,shortage;
        for(std::size_t i=0;i<materials.size();++i){enough.add(materials[i],1);if(i)shortage.add(materials[i],1);}
        ck(D::sufficient(recipe,enough,reg),"catalog exact sufficient materials");++full;
        ck(!D::sufficient(recipe,shortage,reg),"catalog one missing material");++negative;
    }
    ck(full>700&&negative==full,"at least 700 positive and negative cases");
    Recipe_Knowledge::Ledger ledger;D::Stock logs;logs.add(B::Oak_Log,1);
    ck(D::discover(logs,ledger,reg)>0&&ledger.known("planks_from_oak_log")&&!ledger.known("stick"),"learn separate from craft");
    ck(D::discover(logs,ledger,reg)==0,"no duplicate discover");
    logs.add(B(57),4);logs.add(B::Stick,2);logs.add(B::Cobblestone,3);
    ck(D::discover(logs,ledger,reg)>0&&ledger.known("crafting_table")&&ledger.known("stone_pickaxe"),"new known recipes upon acquisition");
    std::cout<<"PASS "<<full<<" complete material sets and "<<negative<<" shortages, exact/tag overlap and persistent knowledge owner.\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    if(argc==1){native();return 0;}
    ck(argc==3,"arguments");const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");World_Settings s;s.name="Material discovery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
        World_File file(root/"world.json");ck(file.save(s),"settings");World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
        Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);ck(file.save_chunk(0,0,0,g.get_storage_key(),grid)&&file.flush_chunks(g.get_storage_key()),"floor");
        return 0;
    }
    Recipe_Knowledge::Ledger ledger;ck(ledger.open(root/Recipe_Knowledge::filename),"persisted knowledge");
    ck(ledger.known("planks_from_oak_log"),"log unlocked");
    const bool acquired=mode=="verify-more";
    ck(ledger.known("stick")==acquired&&ledger.known("crafting_table")==acquired&&ledger.known("stone_pickaxe")==acquired,"exact material-gated recipes");
    ck(!ledger.known("diamond_pickaxe"),"unowned material recipe unknown");
    std::cout<<"PASS saved recipe knowledge "<<ledger.count()<<" after "<<mode<<" without crafting\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
