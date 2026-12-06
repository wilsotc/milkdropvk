#!/usr/bin/env python3
"""Fetch the original MilkDrop presets and shared texture pack for MilkDropVK."""
import argparse
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

BASE = 'https://github.com/projectM-visualizer/'
PRESETS = 'presets-milkdrop-original'
TEXTURES = 'presets-milkdrop-texture-pack'
IMAGE_SUFFIXES = {'.jpg', '.jpeg', '.png', '.bmp', '.dds', '.tga', '.gif',
                  '.tif', '.tiff', '.webp', '.pcx', '.hdr'}


def git(*args, capture=False):
    return subprocess.run(['git', *map(str, args)], check=True, text=True,
                          stdout=subprocess.PIPE if capture else None)


def fetch(root, name, subdir, update):
    repo = root / name
    url = BASE + name + '.git'
    if not repo.exists():
        print(f'Cloning {url}', flush=True)
        git('clone', '--depth', '1', '--', url, repo)
    elif not (repo / '.git').exists():
        if update:
            raise RuntimeError(f'Not a Git checkout; refusing to update: {repo}')
        print(f'Using existing directory: {repo}')
    elif update:
        origin = git('-C', repo, 'remote', 'get-url', 'origin', capture=True).stdout.strip()
        allowed = {url, url.removesuffix('.git'),
                   f'git@github.com:projectM-visualizer/{name}.git',
                   f'git@github.com:projectM-visualizer/{name}'}
        if origin.rstrip('/') not in allowed:
            raise RuntimeError(f'Unexpected origin for {repo}: {origin}')
        if git('-C', repo, 'status', '--porcelain', capture=True).stdout.strip():
            raise RuntimeError(f'Uncommitted changes; refusing to update: {repo}')
        print(f'Updating {repo}', flush=True)
        git('-C', repo, 'pull', '--ff-only')
    else:
        print(f'Using existing checkout: {repo}')
    assets = repo / subdir
    if not assets.is_dir():
        raise RuntimeError(f'Expected asset directory not found: {assets}')
    return assets


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, default=Path.home(),
                        help='Parent directory for both repositories (default: home)')
    parser.add_argument('--update', action='store_true',
                        help='Fast-forward clean existing checkouts from upstream')
    args = parser.parse_args()
    if not shutil.which('git'):
        parser.error('Git must be installed and available in PATH')
    root = args.root.expanduser().resolve()
    try:
        root.mkdir(parents=True, exist_ok=True)
        presets = fetch(root, PRESETS, 'Milkdrop-Original', args.update)
        textures = fetch(root, TEXTURES, 'textures', args.update)
        preset_count = sum(p.is_file() and p.suffix.lower() == '.milk'
                           for p in presets.rglob('*'))
        texture_count = sum(p.is_file() and p.suffix.lower() in IMAGE_SUFFIXES
                            for p in textures.rglob('*'))
        print(f'\nPresets:  {preset_count:,}  ({presets})')
        print(f'Textures: {texture_count:,}  ({textures})')
        if not preset_count or not texture_count:
            raise RuntimeError('One or both collections contain no recognized assets')
        print('\nFor MilkDropVK, run this in your shell:')
        print('export MILKDROPVK_TEXTURE_DIR=' + shlex.quote(str(textures)))
    except (OSError, RuntimeError, subprocess.CalledProcessError) as exc:
        print(f'Error: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
