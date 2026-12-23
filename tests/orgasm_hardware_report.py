import importlib.util
from pathlib import Path
p=Path(__file__).resolve().parents[1]/"tools/orgasm_hardware_stress.py"
spec=importlib.util.spec_from_file_location("stress",p)
mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
def line(t,name,*a):
    return f"MESHTRACE {t} {name} "+" ".join(map(str,tuple(a)+(0,)*(6-len(a))))
def fixture(speed=500,side=33,step_speed=500,loaded=1,reported_speed=500,steps=300):
    return ["Primary renderer: Vulkan / physical GPU",line(1,"qa_flight_begin",reported_speed,5),
            line(2,"org_far_horizon_ready",250000,4096),line(3,"org_far_horizon_mask",side*side,0,0,0,side),
            *[line(4+i*16666666,"qa_flight_step",0,240000,0,step_speed*16666,16666,loaded) for i in range(steps)],
            line(5000000001,"qa_flight_complete",5,reported_speed),"OptiCraft exited"]
assert mod.summarize(fixture(),0,False,16,5,500)["hardware_workload_passed"]
assert not mod.summarize(fixture(side=97),0,False,16,5,500)["workload_passed"]
assert not mod.summarize(fixture(step_speed=300),0,False,16,5,500)["workload_passed"]
assert not mod.summarize(fixture(step_speed=502),0,False,16,5,500)["workload_passed"]
assert not mod.summarize(fixture(loaded=0),0,False,16,5,500)["workload_passed"]
assert not mod.summarize(fixture(reported_speed=300),0,False,16,5,500)["workload_passed"]
assert mod.summarize(fixture(step_speed=300,reported_speed=300),0,False,16,5)["hardware_workload_passed"]
software=fixture();software[0]="Primary renderer: Vulkan / llvmpipe"
assert mod.summarize(software,0,True,16,5,500)["workload_passed"]
assert not mod.summarize(software,0,True,16,5,500)["hardware_workload_passed"]
assert not mod.summarize(fixture(steps=100),0,False,16,5,500)["workload_passed"]
print("10 report contract checks passed")
