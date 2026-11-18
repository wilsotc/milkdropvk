import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'scripts'))
from runtime_preset_audit import classify

prefix = '[preset] loaded example.milk\n'
row = '[runtime-audit] frame=0 completed=1 warp=1 composite=0 mesh=gpu\n'
end = '[runtime-audit] complete frames=1\n'
assert classify(prefix+row+end, 0, ['warp'], 1)['status'] == 'passed'
assert classify(prefix+row.replace('warp=1','warp=0')+end, 0, ['warp'], 1)['status'] == 'failed'
assert classify(prefix+row.replace('completed=1','completed=0')+end, 0, ['warp'], 1)['status'] == 'failed'
assert classify(prefix+row+end, 1, ['warp'], 1)['status'] == 'failed'
assert classify(prefix+row, 0, ['warp'], 1)['status'] == 'failed'
assert classify(prefix+row+row+end, 0, ['warp'], 1)['status'] == 'failed'
assert classify(row+end, 0, ['warp'], 1)['status'] == 'failed'
assert classify(prefix+row+end, 0, ['warp','composite'], 1)['status'] == 'failed'
with tempfile.TemporaryDirectory() as directory:
    tmp = Path(directory)
    binary = tmp/'mock-renderer'
    binary.write_text('''#!/usr/bin/env python3
import sys, time
from pathlib import Path
name = Path(sys.argv[sys.argv.index('--preset')+1]).stem
if name == 'timeout': time.sleep(5)
print('[preset] loaded '+name)
for i in range(int(sys.argv[sys.argv.index('--audit-frames')+1])):
    print(f'[runtime-audit] frame={i} completed=1 warp={int(name == "good")} composite=0 mesh=fullscreen')
print('[runtime-audit] complete frames='+sys.argv[sys.argv.index('--audit-frames')+1])
''')
    binary.chmod(0o755)
    report = tmp/'source.json'
    cases = [('good', True, {'warp': {}}), ('fallback', True, {'warp': {}}),
             ('classic', True, {}), ('timeout', True, {}), ('bad', False, {})]
    report.write_text(json.dumps({'schema_version':1, 'presets': [
        {'path':str(tmp/(name+'.milk')), 'parsed':parsed, 'stages':stages} for name,parsed,stages in cases]}))
    output = tmp/'out.json'
    command = [sys.executable, str(ROOT/'scripts/runtime_preset_audit.py'), '--renderer', str(binary),
               '--spirv-report', str(report), '--json', str(output), '--logs', str(tmp/'logs'),
               '--frames', '2', '--timeout', '1']
    assert subprocess.run(command).returncode == 1
    data = json.loads(output.read_text())
    assert data['counts'] == {'passed':2, 'failed':1, 'timeout':1, 'not_parsed':1}
    assert data['presets'][1]['issues'] == ['warp: actual pipeline differs from authored stage']
    assert len(data['presets'][0]['frames']) == 2
    assert subprocess.run(command).returncode == 2  # refuse stale log dir
print('Runtime audit classification and mock renderer integration passed')
