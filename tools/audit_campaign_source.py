"""Bind the campaign's runtime changes and geometry replay to the preserved r26."""
import argparse
import difflib
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
from maximum_geometry_replay import function

CHANGED = {'main.cpp', 'engine/frame_ledger.h', 'engine/x86_interp.cpp',
           'engine/jit/jit_arm64.h', 'engine/jit/jit_blocks.cpp',
           'engine/jit/jit_emit.cpp', 'engine/jit/jit_x87_inline.inc',
           'runtime/platform/render_geometry.h', 'runtime/platform/vertex_reuse.h'}
ADDED = {'engine/block_sampler.h', 'runtime/platform/skin_weights.h'}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline', type=Path, required=True)
    p.add_argument('--geometry-source', type=Path, required=True)
    a = p.parse_args()
    old, new = a.baseline / 'source', ROOT / 'source'
    changed, added, same, inputs, diff = [], [], [], {}, []
    for f in sorted(new.rglob('*')):
        if not f.is_file():
            continue
        rel = f.relative_to(new).as_posix()
        data, before = f.read_bytes(), old / rel
        inputs[rel] = sha(data)
        if not before.exists():
            added.append(rel)
        elif data != before.read_bytes():
            changed.append(rel)
        else:
            same.append(rel)
            continue
        diff.extend(difflib.unified_diff(
            before.read_text(encoding='utf-8-sig').splitlines(True) if before.exists() else [],
            data.decode('utf-8-sig').splitlines(True), 'r26/' + rel, 'campaign/' + rel))
    assert set(changed) == CHANGED and set(added) == ADDED, (changed, added)
    assert {f.relative_to(old).as_posix() for f in old.rglob('*') if f.is_file()} <= set(inputs)
    mo = (old / 'main.cpp').read_text(encoding='utf-8-sig')
    mn = (new / 'main.cpp').read_text(encoding='utf-8-sig')

    def normalized_main(text):
        for marker in ['drawBatch(', 'draw3D(']:
            text = text.replace(function(text, marker), '<reviewed-render-function>\n')
        text = text.replace('#include "runtime/platform/skin_weights.h"\n', '')
        return text.replace('r27 performance campaign 0.77.0-rc1', 'r26 final performance polish 0.76.0-rc1')

    assert normalized_main(mo) == normalized_main(mn), 'Unexpected main/input/audio/IO/timing change'
    replay = a.geometry_source.read_text(encoding='utf-8')
    candidate = replay.split('namespace now {', 1)[1]
    renderer = {}
    for marker in ['fillRawTransform(', 'sameDrawState(', 'beginDrawVertices(', 'drawBatch(',
                   'triangulate(', 'makeRV(', 'drawUI(', 'draw3D(', 'runPushBuffer(']:
        body = function(mn, marker)
        assert body in candidate, marker
        renderer[marker] = sha(body.encode())
    assert function(mo, 'runPushBuffer(') == function(mn, 'runPushBuffer(')
    protected = ['engine/x87_fast.cpp', 'engine/x87_exact.cpp', 'engine/jit/jit_sse.h',
                 'runtime/snd/switch_audio.cpp', 'runtime/platform/asset_read_cache.h',
                 'runtime/platform/config.cpp', 'runtime/platform/config.h',
                 'runtime/assets/texture_hash.h']
    for rel in protected:
        assert rel in same, rel
    old_jit = (old / 'engine/jit/jit_blocks.cpp').read_text(encoding='utf-8-sig')
    new_jit = (new / 'engine/jit/jit_blocks.cpp').read_text(encoding='utf-8-sig')
    # Only a comment describes cancellation emitted by the optional entry thunk.
    comment = ('        // Profile-enabled thunks cancel pending samples before returning;\n'
               '        // disabled thunks emit no sampler code, including at chain exit.\n')
    assert new_jit.replace(comment, '') == old_jit, 'JIT dispatcher execution changed'
    report = {'passed': True, 'baseline': 'hardware-tested r26 / 0.76.0-rc1',
              'changed_runtime_files': changed, 'added_runtime_files': added,
              'unchanged_runtime_files': len(same), 'source_sha256': inputs,
              'renderer_functions_sha256': renderer,
              'replayed_geometry_source_sha256': sha(a.geometry_source.read_bytes()),
              'all_replayed_renderer_functions_match_final_source': True,
              'main_outside_two_renderer_functions_include_and_banner_unchanged': True,
              'pushbuffer_parser_input_shaders_audio_io_settings_logging_unchanged': True,
              'guest_fp_cpp_and_sse_emitter_unchanged': True,
              'jit_dispatcher_executable_code_unchanged': True,
              'new_candidate_physical_switch_verified': False}
    (ROOT / 'validation/campaign_source_audit.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    (ROOT / 'validation/campaign_runtime_changes.diff').write_text(''.join(diff), encoding='utf-8')
    print(json.dumps({k: v for k, v in report.items() if not k.endswith('sha256')}))


if __name__ == '__main__':
    main()
