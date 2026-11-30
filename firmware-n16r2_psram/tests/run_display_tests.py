"""Host-check the same small-screen pixel sampler used by display.c."""
from pathlib import Path
import shutil
import subprocess
import tempfile

project=Path(__file__).resolve().parents[1]
lcc=Path('E:/matlab-tools/sys/lcc64/lcc64')
with tempfile.TemporaryDirectory(prefix='s3-display-') as directory:
    work=Path(directory)
    shutil.copy2(project/'main/display_scale.h',work/'display_scale.h')
    shutil.copy2(project/'tests/test_display_scale.c',work/'test.c')
    subprocess.run([str(lcc/'bin/lcc64.exe'),'-I'+str(lcc/'include64'),'-I'+str(work),'-Fotest.obj','test.c'],cwd=work,check=True)
    subprocess.run([str(lcc/'bin/lcclnk64.exe'),'-subsystem','console','-L'+str(lcc/'lib64'),'-o','test.exe','test.obj'],cwd=work,check=True)
    subprocess.run([str(work/'test.exe')],cwd=work,check=True)
