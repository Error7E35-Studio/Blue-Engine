# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
from pathlib import Path
import argparse,subprocess,os
p=argparse.ArgumentParser();p.add_argument('--configuration',default='Release');p.add_argument('--output',required=True);p.add_argument('--build');p.add_argument('--architecture-import');a=p.parse_args()
source=Path(__file__).resolve().parent;root=source.parents[1]
build=Path(a.build).resolve() if a.build else root/'_deps/material-modules'/a.configuration
output=Path(a.output).resolve();build.mkdir(parents=True,exist_ok=True);output.mkdir(parents=True,exist_ok=True)
temp=build/'temp';temp.mkdir(exist_ok=True);env=os.environ.copy();env['TEMP']=env['TMP']=str(temp)
cmake=root/'Blue Engine Core/bgfx/source-build/tools/cmake-3.31.6-windows-x86_64/bin/cmake.exe'
candidates=[Path(a.architecture_import)] if a.architecture_import else [output/'IArchitecture.lib',root/'x64'/a.configuration/'IArchitecture.lib',root/'Blue Engine Core/lib/public/IArchitecture.lib']
architecture=next((p.resolve() for p in candidates if p.is_file()),None)
if not architecture:raise RuntimeError('Build IArchitecture first, or pass --architecture-import.')
subprocess.run([str(cmake),'-S',str(source),'-B',str(build),'-G','Visual Studio 17 2022','-A','x64','-DBLUE_GRAPHICS_OUTPUT='+str(output),'-DBLUE_ARCHITECTURE_IMPORT_LIBRARY='+str(architecture)],check=True,env=env)
subprocess.run([str(cmake),'--build',str(build),'--config',a.configuration,'--target','MaterialSystem_bgfx','shaderdx11','shaderdx12','shadervk','shaderogl','shadermtl','--parallel','4'],check=True,env=env)
