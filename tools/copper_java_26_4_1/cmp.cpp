#include <fstream>
#include "commands/Copper_Block_State.h"
int main(int argc,char** argv){
 #ifdef OPTICRAFT_REPLAY_COMMAND_PHASE
 const auto phase=argc==2&&std::string_view(argv[1])=="--owner-input"?Logic_Manager::Command_Edit_Phase::Owner_Input:Logic_Manager::Command_Edit_Phase::Tick_Function;
 if(argc>2||(argc==2&&std::string_view(argv[1])!="--owner-input"))return 4;
 #else
 if(argc!=1)return 4; // pre-phase historical implementation
 #endif
 using B=Block_Types;
 World w;Logic_Manager logic;auto a=w.access();
 for(int x=-1;x<=2;x++)for(int z=-1;z<=3;z++)for(int y=1;y<=5;y++)w.loaded_chunks.insert({x,y,z});
 std::map<std::string,B> types;
#define T(x) types[#x]=B::x
 T(Air);T(Stone);T(Copper_Cell);T(Copper_Wire);T(Observer);T(Sticky_Piston);T(Piston);T(Repeater);T(Copper_Meter);T(Memory_Lantern);T(Copper_Lamp);T(Signal_Clamp);
 struct Edit{glm::ivec3 p;B b;int m;};
 std::map<int,std::vector<Edit>> edits;
 std::ifstream stim("stim.txt"),read("read.txt"),commands("commands.txt");
 int t,m;std::string name;glm::ivec3 p;
 int ct;std::string text;glm::ivec3 cp;
 while(stim>>t>>p.x>>p.y>>p.z>>name>>m){
  if(!(commands>>ct>>cp.x>>cp.y>>cp.z>>text)||ct!=t||cp!=p)return 1;
  auto state=Copper_Block_State::parse(text,[](auto)->std::optional<B>{return {};});
  if(!state||state->type!=types.at(name)||state->meta!=m){std::cerr<<text<<" mismatch "<<name<<" "<<m<<"\n";return 2;}
  edits[t].push_back({p,state->type,state->meta});
 }
 if(commands>>ct)return 3;
 char c;std::vector<std::pair<glm::ivec3,char>> points;
 while(read>>p.x>>p.y>>p.z>>c)points.emplace_back(p,c);
 for(t=-32;t<64;++t){
  for(auto [q,b,meta]:edits[t]){
   auto old=w.blocks[key(q)];if(old.first==b&&old.second==meta)continue;
   logic.apply_command_edit(a,q,b,[&]{w.set(q,b,meta);logic.notify_block_changed(q,b,meta,a,old);return true;}
#ifdef OPTICRAFT_REPLAY_COMMAND_PHASE
       ,phase
#endif
   );
  }
  logic.step(a);if(t<0)continue;
  std::cout<<"OCFRAME "<<t<<"\n";int i=0;
  for(auto [q,k]:points){
   auto [b,v]=w.blocks[key(q)];
   int n=k=='W'?logic.wire_signal(q).value_or(0):k=='M'?b==B::Memory_Lantern_On:k=='T'?b==B::Signal_Clamp:k=='L'?b==B::Copper_Lamp_On:k=='R'?b==B::Repeater_On:k=='B'?b==B::Stone:bool(v&Block_Meta::active_bit);
   if(k=='P'&&t%16==14){
    auto step=Copper_Automation::direction(v);auto pos=q;
    for(int n=1;n<=2;n++){
     pos=pos+step;auto block=w.blocks[key(pos)].first;
     std::cout<<"PAYLOAD "<<i<<" "<<t<<" "<<n<<" "<<(block==B::Stone?1:block==B::Air?0:-1)<<"\n";
    }
   }
   std::cout<<"OCVAL "<<i++<<" "<<n<<"\n";
  }
 }
}
