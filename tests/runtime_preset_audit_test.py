import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'scripts'))
from runtime_preset_audit import classify
from collection_compatibility import VALIDATION_LAYER, classifications, runtime_result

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
texture_log = '[texture] sampler_paper missing or unsupported; using classic warp\n'
texture_result = classify(prefix+texture_log+row.replace('warp=1','warp=0')+end, 0, ['warp'], 1)
assert texture_result['status'] == 'failed'
assert texture_result['texture_failures'] == [{'sampler':'sampler_paper', 'stage':'warp'}]
assert classify(prefix+row+end, 0, ['warp'], 1)['texture_failures'] == []

readback = ('[capture] SDL video driver: wayland\n'
            '[vk] Selected GPU: Virtio-GPU Venus (Radeon)\n[vk] Driver: venus (Mesa)\n'
            '[present-probe] captured frame=1 size=1600x900 RGB_mean_8bit=1,1,1 nonblack=1/1440000 FNV64=0x1\n')
record = {'authored': ['warp'], 'offline': {'status': 'parsed_subset'}, 'inventory': {'parsed': True},
          'stages': {'warp': {'status': 'compiled'}}}
log = prefix + row + end + readback
checked = runtime_result(record, classify(log, 0, ['warp'], 1), log, 1, require_validation=True)
assert checked['status'] == 'render_failed' and not checked['validation_active']
log += VALIDATION_LAYER + '\nValidation Error: [ VUID-Example-00001 ]\n'
checked = runtime_result(record, classify(log, 0, ['warp'], 1), log, 1, require_validation=True)
assert checked['status'] == 'runtime_successful' and checked['validation_active']
assert checked['validation_ids'] == ['VUID-Example-00001']
assert classifications({**record, 'runtime': checked}) == ['runtime_successful', 'parsed', 'translated']
software = log.replace('Virtio-GPU Venus (Radeon)', 'llvmpipe')
assert runtime_result(record, classify(software, 0, ['warp'], 1), software, 1)['status'] == 'render_failed'

with tempfile.TemporaryDirectory() as directory:
    tmp = Path(directory)
    binary = tmp/'mock-renderer'
    binary.write_text('''#!/usr/bin/env python3
import sys, time
from pathlib import Path
name = Path(sys.argv[sys.argv.index('--preset')+1]).stem
if name == 'timeout': time.sleep(10)
if name == 'fallback': print('[texture] sampler_paper missing or unsupported; using classic warp')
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
               '--frames', '2', '--timeout', '3']
    assert subprocess.run(command).returncode == 1
    data = json.loads(output.read_text())
    assert data['counts'] == {'passed':2, 'failed':1, 'timeout':1, 'not_parsed':1}
    assert data['presets'][1]['issues'] == ['warp: actual pipeline differs from authored stage']
    assert len(data['presets'][0]['frames']) == 2
    assert data['texture_failure_counts'] == {'sampler_paper':1}
    assert subprocess.run(command).returncode == 2  # refuse stale log dir
    retry = command.copy()
    retry[retry.index('--json')+1] = str(tmp/'retry.json')
    retry[retry.index('--logs')+1] = str(tmp/'retry-logs')
    retry += ['--retry-report', str(output)]
    assert subprocess.run(retry+['--texture-dir', str(tmp/'missing')]).returncode == 2
    assert not (tmp/'retry-logs').exists()
    assert subprocess.run(retry+['--texture-dir', str(tmp)]).returncode == 1
    retried = json.loads((tmp/'retry.json').read_text())
    assert retried['counts'] == {'failed':1, 'timeout':1}
    assert retried['retry_candidates'] == 2
    assert retried['retry_report'] == str(output)
    assert retried['texture_dir'] == str(tmp)
    assert [Path(r['path']).stem for r in retried['presets']] == ['fallback','timeout']
    assert retried['texture_failure_counts'] == {'sampler_paper':1}
    assert data == json.loads(output.read_text())  # original report untouched
print('Runtime audit classification and mock renderer integration passed')
