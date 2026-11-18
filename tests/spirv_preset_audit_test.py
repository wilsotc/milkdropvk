"""Exercise real parser/source export and compiler-result accounting.

A fake compiler intentionally fails one variant; no GPU or glslc required.
The pixel_shader_translation CTest independently uses real glslc if configured.
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
AUDIT = Path(sys.argv[1]).resolve()
SCRIPT = ROOT / 'scripts/spirv_preset_audit.py'

with tempfile.TemporaryDirectory() as directory:
    tmp = Path(directory)
    presets = tmp / 'presets'
    presets.mkdir()
    (presets / '01 pass.milk').write_text('[preset00]\nwarp_1=`shader_body { ret=0.5; }\ncomp_1=`shader_body { ret=GetPixel(uv); }\n')
    (presets / '02 rejected.milk').write_text('[preset00]\ncomp_1=`shader_body { ret=unknown; }\n')
    (presets / '03 fail.milk').write_text('[preset00]\nwarp_1=`shader_body { ret=0; }\n')
    (presets / '04 classic.milk').write_text('[preset00]\nzoom=1\n')
    compiler = tmp / 'mock-glslc'
    compiler.write_text('''#!/usr/bin/env python3
import sys
from pathlib import Path
args=sys.argv[1:]
assert '-O' in args and '--target-env=vulkan1.1' in args and '-fshader-stage=frag' in args
source=Path(args[-1])
assert '#version 450' in source.read_text()
if source.name == '2_warp_mesh.frag':
    print('mock compile diagnostic',file=sys.stderr)
    sys.exit(1)
Path(args[args.index('-o')+1]).write_bytes(bytes.fromhex('03022307')+bytes(16))
''')
    compiler.chmod(0o755)
    report = tmp / 'report.json'
    work = tmp / 'work'
    proc = subprocess.run([sys.executable, str(SCRIPT), '--audit', str(AUDIT), '--glslc', str(compiler),
                           '--jobs', '2', '--json', str(report), '--keep-work', str(work), str(presets)])
    assert proc.returncode == 1
    data = json.loads(report.read_text())
    assert data['all_authored_shaders_compiled'] == 1
    assert data['stage_counts'] == {'warp_authored': 2, 'warp_compiled': 1, 'composite_authored': 2,
                                    'composite_compiled': 1, 'composite_not_translated': 1, 'warp_compile_failed': 1}
    assert data['variant_counts'] == {'compiled': 4, 'compile_failed': 1}
    assert data['presets'][2]['stages']['warp']['variants']['warp_mesh']['diagnostic'] == 'mock compile diagnostic'
    assert data['presets'][3]['stages'] == {}
    assert len(list((work / 'sources').glob('*.frag'))) == 5
    # Export refuses nonempty directories to prevent accidental reuse.
    assert subprocess.run([str(AUDIT), '--dump-shaders', str(work / 'sources'), str(presets)]).returncode == 2
    proc = subprocess.run([sys.executable, str(SCRIPT), '--audit', str(AUDIT), '--glslc', str(compiler),
                           '--json', str(report), str(presets / '01 pass.milk')])
    assert proc.returncode == 0
    assert json.loads(report.read_text())['all_authored_shaders_compiled'] == 1
print('SPIR-V audit integration and failure accounting passed (mock compiler)')
