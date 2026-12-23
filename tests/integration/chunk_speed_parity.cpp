// Release fixture for the real game generator, GPU dispatch/readback, packed grid and ordered overlay.
// Usage (source tree assets in cwd): chunk_speed_parity cpu|gl|vk [dumpfile] [quick|full]
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "world/generation/World_Generator.h"
#include "world/generation/Gpu_Worldgen.h"
#include "world/generation/Ridge_Ore_Row.h"
#include "world/generation/RidgeNoise.hpp"
#include "world/generation/Cave_Stamps_FP32.h"
#include <bit>
#include <cstring>
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Cave_Network.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/worldgen/VulkanMaterialWorldgen.h"
#endif
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>
#include <stdexcept>
#include <array>
using Clock=std::chrono::steady_clock;
static double ms(Clock::time_point a){return std::chrono::duration<double,std::milli>(Clock::now()-a).count();}
void check(bool x,const char* s){if(!x)throw std::runtime_error(s);}
int main(int argc,char** argv) try {
    check(argc>=2,"cpu/gl/vk");std::string mode=argv[1];const bool gpu=mode=="gl"||mode=="vk";
    check(mode=="cpu"||gpu,"mode");
    const bool netherfull=argc>=4 && std::string(argv[3])=="netherfull";
    const bool quick=!netherfull && (argc<4||std::string(argv[3])!="full");
    const bool river=argc>=4 && std::string(argv[3])=="river";
    const uint32_t algo=argc>4?uint32_t(std::stoul(argv[4])):6u;
    check(algo>=6 && algo<=8,"expected V6/V7/V8");
    std::ofstream dump;if(argc>2 && std::string(argv[2])!="-"){dump.open(argv[2],std::ios::binary);check(bool(dump),"open dump");}
    check(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlases");
    GLFWwindow* w=nullptr;
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
    OptiCraft::Vulkan::VulkanFrameRuntime vr;
#endif
    if(gpu){
        check(glfwInit(),"GLFW");
        glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
        if(mode=="vk"){glfwWindowHint(GLFW_CLIENT_API,GLFW_NO_API);}
        else{glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);}
        w=glfwCreateWindow(96,96,"worldgen parity",nullptr,nullptr);check(w,"window");
        if(mode=="gl"){glfwMakeContextCurrent(w);check(gladLoadGL((GLADloadfunc)glfwGetProcAddress),"glad");std::printf("GL=%s\n",glGetString(GL_RENDERER));}
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
        else{vr.initialize(w);VkPhysicalDeviceProperties props;vkGetPhysicalDeviceProperties(vr.physicalDevice(),&props);std::printf("VK=%s\n",props.deviceName);}
#else
        else check(false,"Vulkan was not built");
#endif
    }
    size_t total=0,raw=0,mat=0,ore=0,dispatch=0,eligible=0;uint64_t h=14695981039346656037ull;
    auto record=[&](const auto* data,size_t bytes){if(dump.is_open()){dump.write((const char*)data,bytes);check(bool(dump),"write");}
      for(size_t k=0;k<bytes;++k)h=(h^((const unsigned char*)data)[k])*1099511628211ull;};
    if(argc>=4 && std::string(argv[3])=="riverquality"){
        check(!gpu && (algo==7||algo==8),"riverquality uses CPU algorithms 7/8");
    constexpr int side=512;
    size_t regions=0, columns=0, wet=0, lakes=0, fall=0,cross=0,wstep=0;
    for(uint32_t seed:{0u,31337u,42u,999u,12345u,0xfedcba98u}){
      World_Generator g("Classic",seed,Dimension_Id::Overworld);g.set_generation_algorithm(7);
      River_Network river(seed,[&](int x,int z){return g.get_height(x,z);},63);river.use_fp32_contract(true);river.use_lattice_hydrology(algo==8);
      for(auto [rx,rz]:{std::pair{0,0},std::pair{-1,-1},std::pair{-2,3},std::pair{7,-5},std::pair{-20,-22},std::pair{47,3}}){
         std::vector<std::array<int32_t,5>> profile(side*side);
         for(int tz=0;tz<16;++tz)for(int tx=0;tx<16;++tx){
            std::array<River_Network::Column,1024> cols{};
            river.copy_chunk_columns(rx*8+tx,rz*8+tz,cols);
            for(int z=0;z<32;++z)for(int x=0;x<32;++x){
               const auto& c=cols[z*32+x];
               profile[(tz*32+z)*side+tx*32+x]={c.top,c.river?(c.lake?2:1):0,c.water,c.bed,c.fall};
               wet+=c.river;lakes+=c.lake;fall+=c.fall!=INT32_MIN;++columns;
            }
         }
         for(int j=0;j<side;++j)for(auto [a,b]:{std::pair{j*side+255,j*side+256},std::pair{255*side+j,256*side+j}}){
            const auto& x=profile[a];const auto& y=profile[b];
            if(x[1]&&y[1]){++cross;wstep+=std::abs(x[2]-y[2])>3;}
         }
         record(profile.data(),profile.size()*sizeof(profile[0]));
         regions+=4;
      }
    }
    std::printf("RIVERQUAL regions=%zu columns=%zu wet=%zu lakes=%zu waterfalls=%zu joined_seam=%zu steep_seam=%zu\n",regions,columns,wet,lakes,fall,cross,wstep);
        return 0;
    }
    if(argc>=4 && std::string(argv[3])=="orerow"){
        check(!gpu,"orerow is CPU-side");
        uint32_t rng=0x6f4b8c22u;
        const auto next=[&](){rng^=rng<<13u;rng^=rng>>17u;rng^=rng<<5u;return rng;};
        const std::array<uint32_t,10> ids{16,20,38,40,42,44,46,48,50,62};
        size_t filled=0;
        for(int row=0;row<32000;++row){
            const int x=(int(next()%200000001u)-100000000)&~31;
            const int z=int(next()%200000001u)-100000000;
            const int y=int(next()%uint32_t(Config::world_max_y-Config::world_min_y+1))+Config::world_min_y;
            const uint32_t seed=next(),bad=next(),forest=next(),active=next();
            std::array<int,32> heights{};
            std::array<uint16_t,32> expected{},actual{};
            for(int i=0;i<32;++i){
                heights[i]=y+int(next()%600u);
                if((active>>i)&1u){
                    actual[i]=65535;expected[i]=uint16_t(Ridge_Ore_Heights::layeredMaterial(seed,x+i,y,z,heights[i]-y,(bad>>i)&1u,(forest>>i)&1u,ids));++filled;
                }else actual[i]=expected[i]=uint16_t(next()%2000u);
            }
            Ridge_Ore_Heights::layeredRow32(seed,x,y,z,heights.data(),bad,forest,65535,ids,actual.data());
            check(expected==actual,"packed ore row differs");record(actual.data(),sizeof(actual));
        }
        std::printf("OREROW rows=32000 replaced=%zu checksum=%016llx\n",filled,(unsigned long long)h);
        return 0;
    }
    if(river){
        check(!gpu,"river packet comparison is CPU-side");size_t regions=0,cells=0,wet=0;
        const auto algorithms=argc>4?std::vector<uint32_t>{algo}:std::vector<uint32_t>{1u,4u,6u};
        for(auto alg:algorithms)for(auto seed:{12345u,0xfedcba98u}){
            World_Generator g("Classic",seed,Dimension_Id::Overworld);g.set_generation_algorithm(alg);
            for(auto [x,z]:{std::pair{0,0},std::pair{-1,1},std::pair{3,-4}}){
                Gpu_River_Dispatch::Packet packet;check(g.export_gpu_river_packet(x,z,packet),"river export");
                for(const auto& v:packet.reference)if(v.river!=0)++wet;
                auto put=[&](const auto& vec){record(vec.data(),vec.size()*sizeof(vec[0]));};
                put(packet.coarse);put(packet.height);put(packet.smooth);put(packet.graph);put(packet.reference);
                ++regions;cells+=packet.graph.size();
            }
        }
        check(wet>0,"test contains no rivers");std::printf("RIVERS regions=%zu grid_cells=%zu wet_profiles=%zu checksum=%016llx\n",regions,cells,wet,(unsigned long long)h);
        return 0;
    }
    if(argc>=4 && std::string(argv[3])=="cavestamps"){
        check(!gpu,"compare clipped CPU stamps before rasterization");
        const auto div=[](int x,int d){return x/d-(x<0&&x%d!=0);};
        const auto height=[&](int x,int z){return 60+((uint32_t(div(x+3,7)*11+div(z-5,13)*17)&127u)/3)-17;};
        size_t count=0,regions=0;
        for(uint32_t seed:{0u,31337u,1u,567890u,0xfedcba98u}){
            Cave_Network c(seed,height,63);
            Gpu_Noise_Tables tables;check(c.export_gpu_noise_tables(tables),"cave tables");
            for(auto [rx,rz]: {std::pair{0,0},std::pair{-1,-1},std::pair{-1,0},std::pair{0,-1},
                std::pair{5,7},std::pair{-15,11},std::pair{123,-66},std::pair{-257,256},
                std::pair{3906,-3906},std::pair{-3906,3906},std::pair{-3907,3907},std::pair{513,-515},std::pair{-512,512}}){
                using C=Worldgen_FP32::CaveStamps;
                C original(tables,height,rx*256,rz*256,256),clipped(tables,height,rx*256,rz*256,256);
                original.useRidgeNoise(true);clipped.useRidgeNoise(true);
                clipped.clipUnusedRadiusField(true);
                try {original.generate(seed);}
                catch(const std::out_of_range&){
                    bool rejected=false;
                    try {clipped.generate(seed);}catch(const std::out_of_range&){rejected=true;}
                    check(rejected,"old cave height atlas rejected these coords, candidate accepted");
                    std::printf("Existing input rejection: seed=%u region=(%d,%d)\n",seed,rx,rz);
                    continue;
                }
                clipped.generate(seed);
                check(original.stamps.size()==clipped.stamps.size(),"clipped stamp count differs");
                const auto n=original.stamps.size();
                check(n==0||std::memcmp(original.stamps.data(),clipped.stamps.data(),n*sizeof(original.stamps[0]))==0,
                    "clipped cave stamp bits differ");
                ++regions;count+=n;
            }
        }
        check(count>0,"empty compare");
        std::printf("CAVESTAMPS regions=%zu stamps=%zu\n",regions,count);
        return 0;
    }
    if(argc>=4 && std::string(argv[3])=="netherdensity"){
        check(!gpu,"compare CPU SIMD density with scalar");
        if(!Ridge_Ore_Heights::row32_fast()){std::puts("NETHERDENSITY unavailable=avx2");return 0;}
        size_t n=0;
        for(uint32_t seed:{0u,24u,31337u,0xfedcba98u}){
            const auto detail=seed^0x873a7ef2u;
            oc::noise::RidgeNoise a{seed},b{detail};
            for(auto [x,z]: {std::pair{0,0},std::pair{-32,-1},std::pair{32,63},
                std::pair{-100000032,99999999},std::pair{100000000,-100000001},std::pair{-32768,32767}})
                for(int y=1;y<512;++y){
                    std::array<float,32> got{};
                    check(Ridge_Ore_Heights::netherDensity32(got.data(),seed,detail,x,y,z),"vector density unavailable");
                    const float fy=float(y),fz=float(z);
                    const float boundary=std::max(0.f,(24.f-fy)*.033333335f)+std::max(0.f,(fy-485.f)*.045454547f);
                    for(int i=0;i<32;++i){
                        const float fx=float(x+i),large=a.noise3(fx*.027f,fy*.028f,fz*.027f),
                            small=b.noise3(fx*.075f,fy*.075f,fz*.075f);
                        const float expect=large*.78f+small*.22f+boundary*.70f;
                        check(std::bit_cast<uint32_t>(got[i])==std::bit_cast<uint32_t>(expect),"density bits differ");
                        ++n;
                    }
                }
        }
        std::printf("NETHERDENSITY samples=%zu\n",n);
        return 0;
    }
    if(argc>=4 && std::string(argv[3])=="caves"){
        check(!gpu,"the tiled cave oracle is CPU-side");
        const auto floor_div=[](int x,int d){return x/d-(x<0&&x%d!=0);};
        const auto height=[&](int x,int z) {
            // Routed entrances above and below sea level, non-flat lake edges.
            return 60+((uint32_t(floor_div(x+3,7)*11+floor_div(z-5,13)*17)&127u)/3)-17;
        };
        size_t voxels=0,wet=0,sealed=0;
        for(uint32_t seed:{0u,31337u,0xfedcba98u}){
            Cave_Network eager(seed,height,63),lazy(seed,height,63);
            eager.use_fp32_contract(true,true,6);lazy.use_fp32_contract(true,true,algo);
            for(auto [cx,cz]:{std::pair{0,0},std::pair{-1,-1},std::pair{7,7},std::pair{8,8},
                             std::pair{8,7},std::pair{7,8},std::pair{-8,7},std::pair{-9,7},
                             std::pair{1023,-1024},std::pair{1024,-1025}}){
                lazy.prewarm_region_at(cx*32,cz*32);
                check(lazy.region_ready_at(cx*32,cz*32),"stamp bin not warmed");
                for(int sy=-5;sy<=4;++sy){
                    const int y0=sy*32;
                    std::array<Cave_Kind,32768> a{},b{};
                    eager.stamp_chunk_kinds(cx,cz,y0,a.data());lazy.stamp_chunk_kinds(cx,cz,y0,b.data());
                    check(a==b,"cave tile differs from eager region");
                    std::array<Cave_Network::Material_Row,1024> ar{},br{};
                    eager.stamp_material_rows(cx,cz,y0,ar.data());lazy.stamp_material_rows(cx,cz,y0,br.data());
                    for(size_t row=0;row<ar.size();++row)
                        check(ar[row].carved==br[row].carved&&ar[row].wet==br[row].wet,"cave row differs");
                    for(int z:{0,1,15,31})for(int x:{0,1,15,31}){
                        std::array<Cave_Kind,32> col{};lazy.fill_column_kinds(cx*32+x,cz*32+z,y0,32,col.data());
                        for(int y=0;y<32;++y){
                            const auto ref=a[(y*32+z)*32+x];
                            check(col[y]==ref && lazy.kind_at(cx*32+x,y0+y,cz*32+z)==ref &&
                                  lazy.try_kind_at(cx*32+x,y0+y,cz*32+z)==ref,"cave accessors differ");
                        }
                    }
                    voxels+=a.size();
                    for(auto k:a){wet+=k==Cave_Kind::Water||k==Cave_Kind::Sealed_Flooded;
                        sealed+=k==Cave_Kind::Sealed_Dry||k==Cave_Kind::Sealed_Flooded;}
                }
            }
        }
        check(sealed>0&&wet>0,"no wet or sealed test caves");
        std::printf("CAVES voxels=%zu wet=%zu sealed=%zu\n",voxels,wet,sealed);return 0;
    }
    if(argc>=4 && std::string(argv[3])=="quality"){
        check(!gpu,"terrain quality mode is CPU-side");
        size_t hist[16]{}, samples=0, edge=0, anchor=0, shoreline=0, changed=0;
        unsigned max_step6=0,max_step7=0,max_jump=0;
        for(auto seed:{31337u,0u,0xfedcba98u,1u,42u,999u}){
          auto a=std::make_unique<World_Generator>("Classic",seed,Dimension_Id::Overworld);
          auto b=std::make_unique<World_Generator>("Classic",seed,Dimension_Id::Overworld);
          a->set_generation_algorithm(6);b->set_generation_algorithm(7);
          for(auto [cx,cz]:{std::pair{0,0},std::pair{-128,256},std::pair{4096,-5632},std::pair{-32768,32736},
                           std::pair{32768,-32800},std::pair{120352,76824},std::pair{-260800,340000}}){
           for(int z=cz-33;z<=cz+33;++z)for(int x=cx-33;x<=cx+33;++x){
             const auto h6=a->get_height(x,z),h7=b->get_height(x,z);
             const unsigned error=unsigned(std::abs(h6-h7));
             ++samples;++hist[std::min<unsigned>(15,error)];changed+=error!=0;shoreline+=(h6<63)!=(h7<63);
             if((uint32_t(x)&3u)==0 && (uint32_t(z)&3u)==0){++anchor;check(h6==h7,"different exact grid anchor");}
             for(auto [dx,dz]:{std::pair{1,0},std::pair{0,1}}){
                 const auto j6=a->get_height(x+dx,z+dz)-h6,j7=b->get_height(x+dx,z+dz)-h7;
                 max_step6=std::max(max_step6,unsigned(std::abs(j6)));
                 max_step7=std::max(max_step7,unsigned(std::abs(j7)));
                 if((dx && (x+dx)%32==0) || (dz && (z+dz)%32==0)){
                     ++edge;max_jump=std::max(max_jump,unsigned(std::abs(j6-j7)));
                 }
             }
           }
          }
        }
        std::printf("QUALITY samples=%zu anchors=%zu changed=%zu shore_change=%zu edge=%zu max_edge_grad_change=%u max_v6_step=%u max_v7_step=%u deviation=",samples,anchor,changed,shoreline,edge,max_jump,max_step6,max_step7);
        for(auto v:hist)std::printf("%zu,",v);std::puts("");return 0;
    }
    const std::array<uint32_t,3> seeds={31337,0,0xfedcba98u};
    for(size_t si=0;si<(quick?1u:seeds.size());++si){
      for(auto dim:{Dimension_Id::Overworld,Dimension_Id::Single_Biome,Dimension_Id::Nether,Dimension_Id::End,Dimension_Id::Superflat}){
        if(netherfull && dim!=Dimension_Id::Nether)continue;
        if(quick && dim!=Dimension_Id::Overworld)continue;
        World_Generator g("Classic",seeds[si],dim);g.set_generation_algorithm(algo);g.set_classic_landmarks(true);
        if(dim==Dimension_Id::Single_Biome)g.set_biome(si%2?Biome_Id::Forest:Biome_Id::Badlands);
        Gpu_Worldgen gl;
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
        std::unique_ptr<OptiCraft::Vulkan::VulkanMaterialWorldgen> vk;if(mode=="vk")vk=std::make_unique<OptiCraft::Vulkan::VulkanMaterialWorldgen>(vr);
#endif
        const std::array<std::pair<int,int>,7> positions={{{0,0},{1,0},{2,1},{3,1},{-1,-1},{-1024,1023},{1024,-1025}}};
        const size_t num=netherfull?positions.size():(quick?4:(dim==Dimension_Id::Overworld?7:3));
        for(size_t p=0;p<num;++p){
          auto [cx,cz]=positions[p];
          std::vector<int> ys=p==4?std::vector<int>{-1}:p==5?std::vector<int>{-8,-4}:std::vector<int>{-6,-2,0,1,2,3,6,7,15};
          if(netherfull)ys={0,1,2,3,5,7,13,15,16};
          if(p==1)std::rotate(ys.begin(),ys.begin()+3,ys.end()); // prioritize surface/mantle levels in one real GPU batch
          auto t=Clock::now();g.prewarm_generation_region_for_chunk(cx,cz);double cold=ms(t);
          t=Clock::now();auto prep=g.prepare_chunk_column(cx,cz,ys);double prepare=ms(t);
          double handoff=0,device=0;bool real=false;
          if(gpu && (dim==Dimension_Id::Overworld||dim==Dimension_Id::Single_Biome) && cx>=-1024 && cx<=1023 && cz>=-1024 && cz<=1023){
            std::array<Gpu_Material_Column,1024> cols{};std::vector<int> enabled;std::vector<size_t> indices;int x,z;
            check(g.extract_gpu_material_columns(prep,cols,enabled,indices,x,z),"Ridge not admitted");
            std::vector<uint32_t> words;t=Clock::now();
            bool started=false;auto ready=[&]{
              if(mode=="gl")return gl.poll(words,device);
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
              return vk->poll(words,device);
#else
              return false;
#endif
            };
            if(mode=="gl")started=gl.start(g,x,z,cols,enabled);
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
            else started=vk->start(g,x,z,cols,enabled,Gpu_Base_Region{});
#endif
            check(started,"actual dispatch failed");
            while(!ready()){check(ms(t)<20000,"compute timeout");std::this_thread::yield();}
            handoff=ms(t);size_t positive=0,count=0;
            Gpu_Noise_Tables tables;check(g.export_gpu_noise_tables(tables),"ore table");
            auto seed=(uint32_t(tables.permutation[0])|(uint32_t(tables.permutation[1])<<11))^0x1d116e29u;
            using B=Block_Types;const std::array<uint32_t,10> abi{uint32_t(B::Stone),uint32_t(B::Deep_Stone),
              uint32_t(B::Rare_Mineral),uint32_t(B::Diamond_Ore),uint32_t(B::Gold_Ore),uint32_t(B::Copper_Ore),
              uint32_t(B::Lapis_Ore),uint32_t(B::Coal_Ore),uint32_t(B::Iron_Ore),uint32_t(B::Mossy_Stone)};
            for(size_t i=0;i<enabled.size()*32768;++i){
              const uint32_t id=mode=="gl"?words.at(i):uint16_t(words.at(i/2)>>((i&1)*16)); ++count;
              const auto& c=cols[i%1024];int wy=enabled[i/32768]*32+int(i/1024%32),depth=int(std::floor(c.surface_height))-wy;
              const bool can=depth>4 && wy>=Config::world_min_y && wy<=Config::world_max_y;eligible+=can;
              if(!id)continue;
              check(can,"unexpected GPU material in a CPU-managed surface");
              const int wx=cx*32+int(i%32),wz=cz*32+int(i/32%32);
              auto ref=Ridge_Ore_Heights::layeredMaterial(seed,wx,wy,wz,depth,c.biome==uint32_t(Biome_Id::Badlands),
                  c.biome==uint32_t(Biome_Id::Forest),abi);
              if(ref!=id){std::fprintf(stderr,"RAW mismatch seed=%u position=(%d,%d,%d) got=%u expected=%u\n",seed,wx,wy,wz,id,ref);
                  throw std::runtime_error("raw GPU output differs");}
              ++positive;if(id!=uint32_t(Block_Types::Stone)&&id!=uint32_t(Block_Types::Deep_Stone))++ore;
            }
            check(positive>0,"dispatch silently returned only fallback");mat+=positive;raw+=count;
            check(g.adopt_gpu_materials(prep,indices,std::move(words),mode=="gl"?Gpu_Material_Result::Encoding::Legacy32:Gpu_Material_Result::Encoding::Packed16),"adopt");
            real=true;++dispatch;
          }
          if(gpu && dim==Dimension_Id::Overworld && cx==1024){
            std::array<Gpu_Material_Column,1024> cols{};std::vector<int> enabled;std::vector<size_t> indices;int x,z;
            check(!g.extract_gpu_material_columns(prep,cols,enabled,indices,x,z),"out-of-range submitted to GPU");
          }
          double fill=0,overlay=0;
          for(size_t i=0;i<ys.size();++i){
            t=Clock::now();Chunk_Block_Grid grid;g.generate_prepared_chunk(prep,i,grid);fill+=ms(t);
            std::array<Block_ID,32768> ids;grid.unpack(ids.data());
            std::vector<uint32_t> cmds;t=Clock::now();Generation_Overlay layer(cx,ys[i],cz,cmds);
            collect_generation_overlay(g,layer);overlay+=ms(t);std::array<uint8_t,32768> meta{};
            for(auto cmd:cmds){size_t k=(cmd>>16)&32767;if(cmd>>31)meta[k]=uint8_t(cmd);else{if(ids[k]!=Block_ID(cmd))meta[k]=0;ids[k]=Block_ID(cmd);}}
            record(ids.data(),sizeof(ids));record(meta.data(),meta.size());++total;
          }
          std::printf("COL seed=%u dim=%u cx=%d cz=%d n=%zu real=%d cold=%.3f prep=%.3f fill=%.3f overlay=%.3f gpu_wall=%.3f device=%.3f total=%.3f\n",seeds[si],unsigned(dim),cx,cz,ys.size(),real,cold,prepare,fill,overlay,handoff,device,cold+prepare+fill+overlay+handoff);std::fflush(stdout);
        }
      }
    }
    if(gpu)check(dispatch>0&&mat>0&&ore>0&&mat>=eligible*99/100 && (quick||eligible<raw),"no nontrivial GPU work");
    std::printf("SUMMARY chunks=%zu voxels=%zu dispatch=%zu submitted_voxels=%zu gpu_resolved=%zu eligible=%zu ore_or_moss=%zu checksum=%016llx\n",total,total*32768,dispatch,raw,mat,eligible,ore,(unsigned long long)h);
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
    if(mode=="vk")vr.shutdown();
#endif
    if(w){glfwDestroyWindow(w);glfwTerminate();}
    return 0;
} catch(const std::exception& e){std::fprintf(stderr,"ERROR: %s\n",e.what());return 1;}
