#!/usr/bin/env python3
"""Lower only the explicit, locally prepared program; never use developer inputs."""
import argparse
from concurrent.futures import ProcessPoolExecutor
from concurrent.futures.process import BrokenProcessPool
import hashlib
import json
import os
from pathlib import Path
import sys
from types import SimpleNamespace


_WORKER_STATE = {}


def _init_shard_worker(a32_dir, function_symbols, external_entries,
                       region_entries, memory_entries, local_state):
    if a32_dir not in sys.path:
        sys.path.insert(0, a32_dir)
    import whole_aot_cpp
    _WORKER_STATE.clear()
    _WORKER_STATE['module'] = whole_aot_cpp
    _WORKER_STATE['function_symbols'] = function_symbols
    _WORKER_STATE['external_entries'] = external_entries
    _WORKER_STATE['region_entries'] = region_entries
    _WORKER_STATE['memory_entries'] = memory_entries
    _WORKER_STATE['local_state'] = local_state


def _render_shard_worker(task):
    name, shard_functions, decl_specs = task
    w = _WORKER_STATE['module']
    declarations = tuple(SimpleNamespace(entry=entry, name=fn_name) for entry, fn_name in decl_specs)
    data = w._render_shard_source(
        shard_functions,
        _WORKER_STATE['function_symbols'],
        _WORKER_STATE['external_entries'],
        declarations,
        _WORKER_STATE['region_entries'],
        _WORKER_STATE['memory_entries'],
        _WORKER_STATE['local_state'],
    ).encode('utf-8')
    return name, data


def default_generation_jobs():
    if hasattr(sys, 'getandroidapilevel'):
        return 1
    return max(1, min(8, (os.cpu_count() or 2) - 1))


def validate_resume_sites(program, code, catalog):
    """Reject stale hook catalogs or omitted dynamic return boundaries."""
    observed = json.loads(catalog.read_text())
    if observed.get('format') != 'oot3d_whole_aot_observed_sites_v1':
        raise ValueError('Unsupported resume-site catalog')
    if observed.get('code_sha256') != hashlib.sha256(code.read_bytes()).hexdigest():
        raise ValueError('Resume-site catalog does not match the prepared code')
    translated = json.loads(program.read_text())
    starts = {block['pc'] for block in translated['blocks']}
    if any(int(site['pc'], 16) not in starts for site in observed['sites']):
        raise ValueError('Translation omitted a required dynamic resume site')


def generate_parallel(engine, program_path, selection_path, code_path, output, *,
                      shard_count=64, shard_strategy='stable',
                      region_entries=frozenset(), memory_entries=frozenset(),
                      local_state=False, jobs=1):
    """Generate whole-AOT C++ shards across worker processes with bit-identical output."""
    a32_dir = Path(engine) / 'tools/oot3d/native_a32_runtime'
    if str(a32_dir) not in sys.path:
        sys.path.insert(0, str(a32_dir))
    import whole_aot_cpp as w

    required_helpers = (
        '_sha256', '_load_functions', '_render_header', '_render_internal_header',
        '_render_shard_source', '_render_registry_source', '_shard_buckets',
        '_existing_shard_assignments', '_symbol', '_function_dispatch_entries',
        '_write_if_different',
    )
    if (jobs <= 1 or shard_count <= 1
            or shard_strategy not in {'stable', 'balanced', 'incremental', 'affinity'}
            or not all(hasattr(w, attr) for attr in required_helpers)):
        return w.generate(
            program_path, selection_path, code_path, output,
            shard_count=shard_count, shard_strategy=shard_strategy,
            region_entries=region_entries, memory_entries=memory_entries,
            local_state=local_state,
        )

    program_bytes = program_path.read_bytes()
    selection_bytes = selection_path.read_bytes()
    code = code_path.read_bytes()
    program_sha256 = w._sha256(program_bytes)
    selection_sha256 = w._sha256(selection_bytes)
    code_sha256 = w._sha256(code)
    generator_path = Path(w.__file__)
    generator_sha256 = w._sha256(generator_path.read_bytes())
    memory_contract = ''
    if memory_entries:
        generator_sha256 = w._sha256(
            generator_path.read_bytes() + generator_path.with_name('whole_aot_memory_regions.py').read_bytes()
        )
        memory_contract = w._sha256(
            (generator_path.parents[1] / 'native_game_runtime/oot3d_native_a32_memory_region.h').read_bytes()
        )
    manifest_path = output / w.MANIFEST_NAME
    if manifest_path.is_file():
        try:
            cached = json.loads(manifest_path.read_text(encoding='utf-8'))
        except (OSError, ValueError):
            cached = {}
        expected = {
            'format': w.OUTPUT_FORMAT,
            'program_sha256': program_sha256,
            'selection_sha256': selection_sha256,
            'code_sha256': code_sha256,
            'generator_sha256': generator_sha256,
            'shard_count': shard_count,
            'shard_strategy': shard_strategy,
            'callback_free_regions': sorted(region_entries),
            'memory_regions': sorted(memory_entries),
            'memory_region_contract_sha256': memory_contract,
            **({'local_state': True} if local_state else {}),
        }
        files = cached.get('files', {})
        cached_shards = {name for name in files if name.startswith(w.SHARD_PREFIX)}
        disk_shards = {path.name for path in output.glob(f'{w.SHARD_PREFIX}*')}
        if (all(cached.get(key) == value for key, value in expected.items())
                and all((output / name).is_file() and w._sha256((output / name).read_bytes()) == digest
                        for name, digest in files.items())
                and {w.HEADER_NAME, w.SOURCE_NAME} <= set(files)
                and cached_shards == disk_shards):
            return cached

    program = json.loads(program_bytes)
    if code_sha256 != program.get('code_sha256'):
        raise ValueError('code.bin does not match the structural AOT program')
    selection = json.loads(selection_bytes)
    functions, external_entries = w._load_functions(program, selection, code)
    if region_entries - {function.entry for function in functions}:
        raise ValueError('callback-free regions must be selected function entries')
    if memory_entries - {function.entry for function in functions}:
        raise ValueError('memory regions must be selected function entries')

    function_symbols = {
        function.entry: w._symbol(function.name, function.entry)
        for function in functions
    }
    existing_assignments = (
        w._existing_shard_assignments(output, shard_count)
        if shard_strategy == 'incremental'
        else None
    )
    buckets = w._shard_buckets(functions, shard_count, shard_strategy, existing_assignments)
    width = max(2, len(str(shard_count - 1)))
    functions_by_entry = {function.entry: function for function in functions}

    shard_tasks = []
    shard_records = []
    for index, bucket in enumerate(buckets):
        name = f'{w.SHARD_PREFIX}{index:0{width}d}.cpp'
        shard_functions = tuple(sorted(bucket, key=lambda item: item.entry))
        declaration_entries = {function.entry for function in shard_functions} | {
            target
            for function in shard_functions
            for _, target in function.direct_calls
            if target in functions_by_entry
        }
        decl_specs = tuple(
            (entry, functions_by_entry[entry].name)
            for entry in sorted(declaration_entries)
        )
        shard_tasks.append((name, shard_functions, decl_specs))
        shard_records.append({
            'file': name,
            'functions': len(shard_functions),
            'entries': [function.entry for function in shard_functions],
            'instructions': sum(
                len(block.instructions)
                for function in shard_functions
                for block in function.blocks
            ),
        })

    generated_files = {
        w.HEADER_NAME: w._render_header().encode('utf-8'),
        w.INTERNAL_HEADER_NAME: w._render_internal_header().encode('utf-8'),
    }
    workers = max(1, min(int(jobs), shard_count))
    try:
        with ProcessPoolExecutor(
            max_workers=workers,
            initializer=_init_shard_worker,
            initargs=(str(a32_dir), function_symbols, external_entries,
                      region_entries, memory_entries, local_state),
        ) as pool:
            for name, data in pool.map(_render_shard_worker, shard_tasks):
                generated_files[name] = data
    except (OSError, PermissionError, BrokenProcessPool, RuntimeError) as error:
        print(f'Parallel shard generation fell back to sequential mode: {error}', file=sys.stderr, flush=True)
        return w.generate(
            program_path, selection_path, code_path, output,
            shard_count=shard_count, shard_strategy=shard_strategy,
            region_entries=region_entries, memory_entries=memory_entries,
            local_state=local_state,
        )

    generated_files[w.SOURCE_NAME] = w._render_registry_source(functions).encode('utf-8')
    if memory_entries:
        for name, data in generated_files.items():
            if b'#include "oot3d_native_a32_memory_region.h"' in data:
                generated_files[name] = f'// memory-region contract: {memory_contract}\n'.encode() + data

    manifest = {
        'format': w.OUTPUT_FORMAT,
        'program_sha256': program_sha256,
        'selection_sha256': selection_sha256,
        'code_sha256': code_sha256,
        'generator_sha256': generator_sha256,
        'shard_count': shard_count,
        'shard_strategy': shard_strategy,
        'callback_free_regions': sorted(region_entries),
        'memory_regions': sorted(memory_entries),
        'memory_region_contract_sha256': memory_contract,
        **({'local_state': True} if local_state else {}),
        'shards': shard_records,
        'functions': [
            {
                'entry': function.entry,
                'name': function.name,
                'blocks': len(function.blocks),
                'instructions': sum(len(block.instructions) for block in function.blocks),
                'direct_calls': len(function.direct_calls),
                'resume_entries': list(function.resume_entries),
                'dispatch_entries': list(w._function_dispatch_entries(function)),
            }
            for function in functions
        ],
        'external_functions': sorted(external_entries),
        'files': {name: w._sha256(data) for name, data in generated_files.items()},
    }
    output.mkdir(parents=True, exist_ok=True)
    for stale in output.glob(f'{w.SHARD_PREFIX}*'):
        if stale.name not in generated_files:
            stale.unlink()
    if w.INTERNAL_HEADER_NAME not in generated_files:
        (output / w.INTERNAL_HEADER_NAME).unlink(missing_ok=True)
    for name, data in generated_files.items():
        w._write_if_different(output / name, data)
    w._write_if_different(
        output / w.MANIFEST_NAME,
        (json.dumps(manifest, indent=2, sort_keys=True) + '\n').encode('utf-8'),
    )
    return manifest


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('engine', 'program', 'selection', 'code', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--shards', type=int, default=64)
    parser.add_argument('--shard-strategy', choices=('stable', 'affinity', 'retuned-update'), default='stable')
    parser.add_argument('--observed-sites', type=Path)
    parser.add_argument('--jobs', type=int, default=0)
    args = parser.parse_args(argv)
    if args.shards < 1:
        parser.error('--shards must be positive')
    if args.jobs < 0:
        parser.error('--jobs must be non-negative')
    for source in (args.program, args.selection, args.code):
        if not source.is_file():
            parser.error('A local preparation input is missing: ' + source.name)
    if args.observed_sites:
        validate_resume_sites(args.program, args.code, args.observed_sites)
    jobs = default_generation_jobs() if args.jobs == 0 else args.jobs
    generate_parallel(
        args.engine, args.program, args.selection, args.code, args.output,
        shard_count=args.shards, shard_strategy=args.shard_strategy,
        region_entries=frozenset(), memory_entries=frozenset(),
        local_state=False, jobs=jobs,
    )
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
