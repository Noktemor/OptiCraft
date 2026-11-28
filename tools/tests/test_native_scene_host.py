#!/usr/bin/env python3
"""Autonomous preparation must never enter a procedural CPU decoration method."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
source=r'''
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include <cassert>
#include <iostream>
struct Reference {
 mutable int calls=0;
 bool may_decorate_chunk(int,int,int)const{++calls;return true;}
 void decorate_column(Generation_Overlay&,int,int)const{++calls;}
 void place_villages_in_chunk(Generation_Overlay&)const{++calls;}
};
int main(){Reference generator;std::vector<uint32_t> words;std::vector<Gpu_Tree_Overlay::Instance> trees;std::vector<Gpu_Tree_Overlay::Selection> selections;
 Generation_Overlay native(-17,-4,23,words,&trees,&selections,true);collect_generation_overlay(generator,native);
 assert(generator.calls==0&&trees.empty()&&selections.empty()&&words.size()==8192);
 for(uint32_t group=0;group<8192;++group)assert(words[group]==((group<<18u)|Gpu_Native_Flora::scene_tag));
 Gpu_Overlay_Work work;assert(work.prepare_certified_snapshot(0,words));assert(work.valid_certified_snapshot_input());assert(!work.valid_snapshot_input());assert(work.packet.tasks.size()==8192&&work.packet.commands.size()==8192);
 Generation_Overlay reference(-17,-4,23,words);collect_generation_overlay(generator,reference);assert(generator.calls==2+(32+Config::decoration_overhang*2)*(32+Config::decoration_overhang*2));
 std::cout<<"Native scene host: zero CPU procedural callbacks, 8192 ordered GPU owners; CPU reference retained\n";
}
'''
with tempfile.TemporaryDirectory() as path:
 p=Path(path);(p/'test.cpp').write_text(source)
 subprocess.run(['c++','-std=c++20','-O2','-fsanitize=undefined','-I'+str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
