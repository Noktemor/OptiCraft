#!/usr/bin/env python3
"""Link the actual game objects to a parity entrypoint; requires an existing Ninja build."""
from pathlib import Path
import shlex,subprocess,tempfile,sys
root=Path(__file__).resolve().parents[2]
build=Path(sys.argv[1]).resolve() if len(sys.argv)>1 and not sys.argv[1].startswith('--') else root/'cmake-build-debug'
commands=subprocess.check_output(['ninja','-t','commands','OptiCraft'],cwd=build,text=True).splitlines()
compile_args=next(shlex.split(c) for c in commands if ' -c ' in c and c.endswith('/main.cpp'))
link=next(c for c in reversed(commands) if ' -o OptiCraft ' in c)
link_args=shlex.split(link.split(' && ')[1])
with tempfile.TemporaryDirectory() as tmp:
 obj=str(Path(tmp)/'parity.o');exe=str(Path(tmp)/'parity')
 compile_args[compile_args.index('-o')+1]=obj;compile_args[compile_args.index('-c')+1]=str(root/'tools/tests'/('test_worldgen_audit_counters.cpp' if '--audit-counters' in sys.argv else 'test_production_noise_dimensions.cpp' if '--noise-dimensions' in sys.argv else 'test_production_dimensions.cpp' if '--dimensions' in sys.argv else 'test_production_autonomous.cpp' if '--autonomous' in sys.argv else 'test_production_fp32_columns.cpp'))
 # Depfiles belong to this temporary test, not the game's main object.
 if '-MF' in compile_args:compile_args[compile_args.index('-MF')+1]=str(Path(tmp)/'parity.d')
 if '--audit-counters' in sys.argv:compile_args.append('-DOPTICRAFT_WORLDGEN_PARITY_AUDIT=1')
 subprocess.run(compile_args,cwd=build,check=True)
 link_args=[obj if a.endswith('/main.cpp.o') else a for a in link_args]
 link_args[link_args.index('-o')+1]=exe
 subprocess.run(link_args,cwd=build,check=True)
 subprocess.run([exe,str(build/'assets/vulkan_shaders')] if '--autonomous' in sys.argv or '--dimensions' in sys.argv or '--noise-dimensions' in sys.argv else [exe],cwd=root,check=True)
