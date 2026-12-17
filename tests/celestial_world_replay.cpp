#include "mobs/Boss.h"
#include "mobs/Celestial_Progress.h"
#include "mobs/Mobs_Update.h"
#include "entities/items/Dropped_Item.h"
#include "entities/effects/Environment_Damage.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <sstream>
#include <thread>

static void progression_and_impacts() {
    using namespace Celestial_Progress;
    assert(incoming_damage(10,0.f,6.5f)==10);
    assert(incoming_damage(10,12.025f,6.5f)==13);
    assert(incoming_damage(10,50.f,6.5f)==20);
    Progress p;
    assert(p.moon_amulet_percent()==5);
    p.note_player_win(false,false);
    p.note_player_win(false,false);
    assert(p.moon_amulet_percent()==9);
    p.note_player_win(true,false);
    Progress restored;
    restored.restore(p.encode());
    assert(restored.moon_amulet_percent()==100);
    assert(std::abs(std::pow(Celestial_Death::blast_radius(true)/Celestial_Death::blast_radius(false),3.f)-1.5f)<.01f);
}

static void sun_night(Chunk_Manager& chunks) {
    const glm::vec3 start{8.5f,6.2f,8.5f};
    Boss sun(Boss_Kind::Sun_Princess,"Day-night",start);
    assert(sun.load_model());
    Boss_Player_View view;
    view.position=start+glm::vec3(0,-.2f,4.f);
    view.night=false;
    sun.update(.05f,view,&chunks);
    const float before=sun.get_position().y;
    assert(!sun.sun_night()&&!sun.second_phase());
    view.night=true;
    for (int i=0;i<10;++i) assert(sun.update(.05f,view,&chunks).player_damage==0);
    const float climb=sun.get_position().y-before;
    std::cout<<"sun ascent blocks="<<climb<<std::endl;
    assert(sun.sun_night()&&sun.second_phase()&&sun.active_parts()==4&&climb>2.2f);
    int nocturnal_damage=0,flames=0;
    for (int i=0;i<420;++i) {
        const auto r=sun.update(.05f,view,&chunks);
        nocturnal_damage=std::max(r.player_damage,nocturnal_damage);
        flames+=r.sun_fire_impact.has_value();
    }
    std::cout<<"sun overnight max hit="<<nocturnal_damage<<" ignitions="<<flames<<std::endl;
    assert(nocturnal_damage>=13&&flames>0);
    view.night=false;
    sun.update(.05f,view,&chunks);
    assert(!sun.sun_night()&&!sun.second_phase());

    for (int relic=0;relic<2;++relic) {
        Boss opponent(Boss_Kind::Sun_Princess,"Relic detector",start);
        assert(opponent.load_model());
        view.armor={};
        view.wears_moon_amulet=relic==1;
        if (!relic) view.armor[1]=Celestial_Progress::mantle;
        view.visibility_factor=0.f;
        opponent.update(.05f,view,&chunks);
        assert(!opponent.sun_relic_enrage());
        view.visibility_factor=1.f;
        opponent.update(.05f,view,&chunks);
        assert(opponent.second_phase()&&opponent.sun_relic_enrage()&&opponent.active_parts()==4);
        std::ostringstream output;
        Boss_State_Save::write(output,opponent.persistent_state());
        std::istringstream input(output.str());
        Boss_State_Save::Boss_Record record;
        assert(Boss_State_Save::read(input,record));
        Boss loaded(Boss_Kind::Sun_Princess,"Relic detector",start);
        assert(loaded.load_model()&&loaded.restore_state(record)&&loaded.sun_relic_enrage());
    }
}

static void lunar_defense(Chunk_Manager& chunks) {
    const glm::vec3 start{8.5f,6.2f,8.5f};
    Boss moon(Boss_Kind::Moon_Princess,"Day-night",start);
    assert(moon.load_model());
    Boss_Player_View view;
    view.position=start+glm::vec3(0,-.2f,4.f);
    view.night=false;
    moon.update(.05f,view,&chunks);
    assert(moon.active_parts()==8&&moon.max_active_parts()==8);
    moon.take_damage(45.f,view.position,0);
    assert(moon.part_health(0)>0.f);
    moon.take_damage(500.f,view.position,4);
    assert(moon.active_parts()==7);
    view.night=true;
    moon.update(.05f,view,&chunks);
    assert(moon.active_parts()==4&&moon.max_active_parts()==4);
    view.night=false;
    moon.update(.05f,view,&chunks);
    assert(moon.active_parts()==7&&moon.part_health(4)==0.f);

    // На ночь дополнительные щиты уходят, но не создаются заново при рассвете.
    for (int i=0;i<8;++i) moon.take_damage(500.f,view.position,i);
    assert(moon.take_damage(5000.f,view.position));
    for (int i=0;i<140&&!moon.death_loot_ready();++i)
        assert(!moon.update(.05f,view,&chunks).solar_death_blast);
    assert(moon.death_loot_ready());
}

static void lunar_backfall(Chunk_Manager& chunks) {
    Boss moon(Boss_Kind::Moon_Princess, "Airborne finale", {8.5f, 36.f, 8.5f});
    assert(moon.load_model() && moon.kill());
    const Boss_Player_View player;
    const glm::mat4 identity(1.f);
    Shader shader;
    bool rotated_in_air = false;
    for (int tick = 0; tick < 200; ++tick) {
        const auto result = moon.update(.05f, player, &chunks);
        assert(!result.solar_death_blast);
        if (tick % 5 == 0 || moon.death_loot_ready()) {
            Mob::GL_Entity_Sink capture_pose = [&](auto&& draw) {
                const glm::vec3 up = glm::normalize(glm::vec3(draw.transform[1]));
                if (moon.get_position().y > 9.f && up.z < -.20f) rotated_in_air = true;
                if (moon.death_loot_ready()) assert(up.z < -.99f);
            };
            Mob::Scoped_GL_Entity_Sink capture(capture_pose);
            moon.render(shader, identity, identity, 1.f);
        }
        if (moon.death_loot_ready()) break;
    }
    assert(rotated_in_air && moon.death_loot_ready());
    assert(std::abs(moon.get_position().y - 6.f) < .001f);
    std::cout << "Луна опрокидывается в воздухе и выдаёт награду на реальной поверхности.\n";
}

static void solar_finale(Chunk_Manager& chunks) {
    const glm::vec3 start{8.5f,6.2f,8.5f};
    for (bool night:{false,true}) {
        Boss sun(Boss_Kind::Sun_Princess,"Finale",start);
        assert(sun.load_model());
        Boss_Player_View view;
        view.position=start+glm::vec3(0,0,5.f);
        view.night=night;
        assert(sun.take_damage(5000.f,view.position));
        float light=0.f;
        unsigned blasts=0;
        for (int i=0;i<90;++i) {
            const auto r=sun.update(.05f,view,&chunks);
            if (const auto l=sun.solar_death_light()) light=std::max(light,l->intensity);
            if(r.solar_death_blast){++blasts;assert(r.solar_death_blast->night==night);sun.confirm_solar_blast();}
        }
        assert(blasts==1&&light>=6.8f&&sun.death_loot_ready());
    }
}

static void rewards_after_finales(Chunk_Manager& chunks) {
    Mobs_Update mobs;
    Dropped_Item_Manager drops;
    mobs.set_hostiles_enabled(false);
    Mob_Player_View view;
    view.position={8.5f,6.f,8.5f};
    view.night=true;
    const auto count=[&](Block_Types type) {
        int found=0;
        for (const auto& dropped:drops.get_items())
            if (dropped.stack.type==type) found+=dropped.stack.count;
        return found;
    };
    assert(mobs.summon_boss(Boss_Kind::Sun_Princess,view.position,chunks));
    assert(mobs.kill_all(&drops)>0);
    assert(count(Celestial_Progress::halo)==0);
    bool erupted=false;
    for (int i=0;i<100;++i)
        if (mobs.update_tick(.05f,view,chunks,drops).solar_death_blast) {
            assert(!erupted && count(Celestial_Progress::halo)==0);
            erupted=true;
            mobs.confirm_solar_blast();
        }
    assert(erupted&&count(Celestial_Progress::halo)==1&&mobs.celestial_progress().sun_defeated);
    assert(mobs.summon_boss(Boss_Kind::Moon_Princess,view.position,chunks));
    mobs.update_tick(.05f,view,chunks,drops);
    mobs.kill_all(&drops);
    assert(count(Celestial_Progress::mantle)==0&&count(Celestial_Progress::amulet)==0);
    for (int i=0;i<145;++i)
        assert(!mobs.update_tick(.05f,view,chunks,drops).solar_death_blast);
    assert(count(Celestial_Progress::mantle)==1&&count(Celestial_Progress::amulet)==1);
    mobs.kill_all(&drops);
    assert(count(Celestial_Progress::halo)==1&&count(Celestial_Progress::mantle)==1&&count(Celestial_Progress::amulet)==1);
    std::cout<<"celestial drops: deferred, distinct, no duplicates and guaranteed moon set after Sun\n";
}

static void reward_checkpoint(Chunk_Manager& chunks) {
    using namespace Celestial_Progress;
    Mobs_Update mobs;
    mobs.set_hostiles_enabled(false);
    Dropped_Item_Manager drops;
    Mob_Player_View view;
    view.position={8.5f,6.f,8.5f};
    view.night=true;
    const auto stack_count=[&](Block_Types type) {
        int count=0;
        for (const auto& item:drops.get_items())
            if (item.stack.type==type) count+=item.stack.count;
        return count;
    };
    const auto round_trip=[&] {
        const auto progress=mobs.celestial_progress().encode();
        std::ostringstream bosses_out,drops_out;
        mobs.save_bosses(bosses_out);
        drops.save(drops_out);
        assert(bosses_out && drops_out);
        std::istringstream bosses_in(bosses_out.str()),drops_in(drops_out.str());
        Mobs_Update::Prepared_Bosses staged;
        assert(Mobs_Update::prepare_bosses(&bosses_in,staged));
        mobs.clear();
        mobs.celestial_progress().restore(progress);
        mobs.install_prepared_bosses(std::move(staged));
        assert(drops.load(drops_in));
        return bosses_out.str();
    };
    const auto add=[&](Boss_Kind kind,glm::vec3 at,std::array<Item_Stack,2> reward,unsigned count,int xp) {
        Mobs_Update::Prepared_Bosses staged;
        auto boss=std::make_unique<Boss>(kind,"Reward checkpoint",at);
        assert(boss->load_model() && boss->kill());
        boss->pending_reward()=Boss::Reward_Plan{reward,count,xp};
        staged.bosses.push_back(std::move(boss));
        mobs.install_prepared_bosses(std::move(staged));
    };
    add(Boss_Kind::Sun_Princess,{8.5f,8.f,14.f},{Item_Stack{halo,1},{}},1,37);
    for (int i=0;i<20;++i) assert(!mobs.update_tick(.05f,view,chunks,drops).solar_death_blast);
    const auto charged=round_trip();
    assert(charged.find(" D ")!=std::string::npos && !stack_count(halo));
    for (int i=0;i<12;++i) assert(!mobs.update_tick(.05f,view,chunks,drops).solar_death_blast);
    bool proposed=false;
    for (int i=0;i<3&&!proposed;++i)
        proposed=mobs.update_tick(.05f,view,chunks,drops).solar_death_blast.has_value();
    assert(proposed);
    assert(!stack_count(halo)); // отказ принятия: новый тик всё ещё предлагает событие
    round_trip();
    assert(mobs.update_tick(.05f,view,chunks,drops).solar_death_blast);
    mobs.confirm_solar_blast();
    round_trip(); // физический взрыв уже применён, лут ещё ждёт публикации
    assert(!mobs.update_tick(.05f,view,chunks,drops).solar_death_blast && stack_count(halo)==1);
    int xp=0;
    for (const auto& item:drops.get_items()) xp+=item.experience;
    assert(xp==37);
    for (int round=0;round<3;++round) {
        round_trip();
        for (int i=0;i<8;++i) assert(!mobs.update_tick(.05f,view,chunks,drops).solar_death_blast);
        assert(stack_count(halo)==1);
        int actual_xp=0;
        for (const auto& item:drops.get_items()) actual_xp+=item.experience;
        assert(actual_xp==37);
    }

    add(Boss_Kind::Moon_Princess,{8.5f,23.f,8.5f},{Item_Stack{mantle,1},Item_Stack{amulet,1}},2,0);
    for (int i=0;i<12;++i) mobs.update_tick(.05f,view,chunks,drops);
    const auto in_air=round_trip();
    assert(in_air.find(" D ")!=std::string::npos && !stack_count(mantle));
    for (int i=0;i<100&&!stack_count(mantle);++i) mobs.update_tick(.05f,view,chunks,drops);
    assert(stack_count(mantle)==1 && stack_count(amulet)==1);
    round_trip();
    for (int i=0;i<50;++i) mobs.update_tick(.05f,view,chunks,drops);
    assert(stack_count(mantle)==1 && stack_count(amulet)==1);

    Mobs_Update::Prepared_Bosses untouched;
    std::istringstream legitimate(charged);
    assert(Mobs_Update::prepare_bosses(&legitimate,untouched) && untouched.bosses.size()==1);
    std::istringstream incomplete(charged+"B truncated\n");
    assert(!Mobs_Update::prepare_bosses(&incomplete,untouched) && untouched.bosses.size()==1);
    std::cout<<"PASS: checkpoint before and after the blast; failed blast retry; exactly one set of drops and XP; Luna midfall restored\n";
}

int main() {
    progression_and_impacts();
    Chunk_Manager chunks(2,false);
    chunks.set_vertical_radius(1);
    chunks.set_world_generator(std::make_shared<World_Generator>("Classic",123,Dimension_Id::Superflat));
    bool ready=false;
    for (int i=0;i<300;++i) {
        chunks.update_player_position(8,6,8);
        chunks.collect_finished_chunks();
        ready=Environment_Damage::resident_block(chunks,8,5,22).has_value()&&
              Environment_Damage::resident_block(chunks,1,19,1).has_value()&&
              Environment_Damage::resident_block(chunks,8,6,8).has_value();
        if (ready) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(ready);
    sun_night(chunks);
    lunar_defense(chunks);
    lunar_backfall(chunks);
    solar_finale(chunks);
    rewards_after_finales(chunks);
    reward_checkpoint(chunks);
    std::cout<<"Celestial combat, transitions and finales passed\n";
}
