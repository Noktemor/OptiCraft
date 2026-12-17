#!/usr/bin/env python3
import argparse
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',required=True);args=p.parse_args()
r=Path(args.project)
f=r/'src/rendering/vulkan/streaming/OwnedWorldRuntime.h'
s=f.read_text()
bridge=(r/'src/rendering/vulkan/streaming/GpuOwnedAdmissionBridge.h')
t=bridge.read_text() if bridge.exists() else ''
checks={
 'no this-capture in registered producer': 'manager_.set_gpu_generation_producer' not in s and 'request_gpu_generation_producer([this]' not in s,
 'bridge registered': 'AdmissionBridge::callback(admission_)' in s,
 'GPU budget computed by owner method': 'void refreshAdmissionBudget(bool allowStart=true)' in s,
 'budget checked outside callback': 'memoryAdmission_.allow(runtime_.deviceMemoryUsage()' in s and 'void refreshAdmissionBudget(bool allowStart=true)' in s,
 'budget gate updated on graphics pump': 'void pumpPreparation(bool allowStart=true){\n        refreshAdmissionBudget(allowStart);' in s,
 'callback guarded by weak state': 'const std::weak_ptr<State> weak = state;' in t,
 'queue guarded by weak reference': 'const std::weak_ptr<RequestQueue> queue_;' in t,
 'no raw owner capture in bridge': '[this]' not in t,
 'bridge closes before stop request': s.find('if(admission_)admission_->close();\n        if(producerSession_)producerSession_->stop();')>0,
 'world detach still shuts down preparer': 'stopAdmission();prep_->shutdown()' in s,
 'queue remains bounded': 'static constexpr size_t capacity=8;' in (r/'src/world/generation/OwnedWorldgenPreparationQueue.h').read_text(),
 'pause closes admission without stopping completion polling': 'if(!allowStart && admission_)admission_->close();' in s and s.index('if(!allowStart && admission_)admission_->close();') < s.index('memoryAdmission_.allow(runtime_.deviceMemoryUsage()') and 'admission_->publish(allowStart && memoryAllowed?decision.admissions:0u)' in s and 'producer_.poll(' in s,
 'credits and deadline protected together': 'Clock::now()>=expires_' in t and '--credits_' in t and 'if(!live->reserve())return false;' in t,
 'simulation gate never waits for publisher': 'std::try_to_lock' in t and 'if(!lock.owns_lock())return false;' in t,
 'preparation admission refuses contention': 'std::try_to_lock' in (r/'src/world/generation/OwnedWorldgenPreparationQueue.h').read_text(),
 'runtime uses fixed generator lease': 'const std::shared_ptr<const World_Generator> world_' in s and 'manager_.world_generator()' not in s and 'requireWorld(manager.world_generator_snapshot())' in s,
 'column producer uses fixed generator lease': 'const std::shared_ptr<const World_Generator> world_' in (r/'src/rendering/vulkan/streaming/OwnedColumnProducer.h').read_text() and 'manager_.world_generator()' not in (r/'src/rendering/vulkan/streaming/OwnedColumnProducer.h').read_text(),
 'legacy manager access explicitly remains': 'Chunk_Manager& manager_' in s,
}
for name,ok in checks.items():print(('PASS' if ok else 'FAIL'),name)
print(f"{sum(checks.values())}/{len(checks)}")
raise SystemExit(0 if all(checks.values()) else 1)
