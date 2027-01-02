"""The RecompLauncher manifest (recomplauncher.json) for the Counter-Strike release, and the Windows ZIP that carries it. The
AppImage has the same file at its root (port/linux/build_appimage.sh, --json-only).

    python scripts/recomplauncher_manifest.py --version 1.0.0 [--build build_release/RelWithDebInfo] [--out installer/Output]

The same text is kept as recomplauncher.json at the top of the repository (--write makes it, --check says whether it is up
to date). Without either, the script writes CounterStrike-v<version>-Windows-x64.zip (game, importer, settings program, recomplauncher.json) and its .sha256. Level 3 of the RecompLauncher guide (https://recomplauncher.com/sdk):
prepare (headless cs_import --prepare) and game.dumps (Redump). The Inno Setup installer stays the choice for players
who do not use the launcher.

The game relaunches itself for every map change (src/cs_launch.c), inside the window of the process the launcher
started (src/cs_frame.c), which waits for the last relaunch: the launcher sees one session, and its exit code.
"""
import argparse
import hashlib
import json
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_options  # noqa: E402

# Redump, Microsoft Xbox, Counter-Strike (USA) (En,Fr,Es,It,Ko) (http://redump.org/disc/35835/): the image this build
# was made from, checked by CRC-32.
DUMPS = [{'name': 'Counter-Strike', 'size': 7825162240, 'crc32': '275fb9f8'}]

DATA = '{data}'                                 # what the game writes: settings, keys, saves, shader cache, logs (cs_data_dir)
GAME = '{install}/game_files'
APPIMAGE = 'CounterStrikeXB-x86_64.AppImage'    # the launcher finds the release's own name for it


def manifest():
    """The settings are the F1 menu's (src/cs_options.json), but those only a phone has and the pad's buttons, which change
    places with each other (the game does that)."""
    settings = []
    for o in make_options.load()['options']:
        if o.get('action') or o.get('on') in ('android', 'touch') or o['tab'] == 'Buttons' or o.get('launcher') is False:
            continue
        settings.append({
            'id': o['id'], 'label': o['label'], 'group': o['heading'] if 'heading' in o else settings[-1]['group'],
            'help': o.get('launcher_help', o['help']) + (' Windows only.' if o.get('on') == 'windows' else '')
                    + (' Takes effect at the next start.' if o.get('next_start') else ''),
            'choices': [{'label': ' '.join(text.split()), 'set': {o['ini']: ini}} for text, _, ini in o['choices']],
            'defaults': {o['ini']: next(ini for _, value, ini in o['choices'] if value == o['default'])},
        })
    return {
        '$schema': 'https://recomplauncher.com/schema/recomplauncher.json',
        'format': 1,
        'name': 'Counter-Strike',
        'repo': 'dalves408/CounterStrikeXB',
        'inputs': [{
            'id': 'game',
            'role': 'game',
            'label': 'Your Counter-Strike Xbox disc image (the USA release), or the folder with its files (the one that holds default.xbe).',
            'help': 'A full Redump image or a trimmed XISO. The title update is made from it.',
            'formats': [{'type': 'file', 'extensions': ['iso', 'xiso']}, {'type': 'folder'}],
            'check': {'file': 'default.xbe', 'xdvdfs': 'default.xbe'},
            'dumps': DUMPS,
        }],
        'start': {'program': ['cs2_xbox_recomp.exe', APPIMAGE], 'opens': 'game'},
        # The same for both systems (installer/cs_import.c, port/src/firstrun_posix.c). It runs again for every release:
        # complete files stay, and need no disc.
        'prepare': {
            'program': ['cs_import.exe', APPIMAGE],
            'args': ['--prepare', '--game={input:game}', '--out=' + GAME],
            'done': [GAME + '/default.xbe'],
            'keeps_copy': True,
            'options': [{
                'id': 'hd_textures', 'label': 'Hi-res textures',
                'note': '2.9 GB to download, 6.3 GB on the drive (9.3 GB while they are put in). F1 in the game turns them off and on.',
                'default': False, 'args': ['--fetch-hd-textures'],
            }],
            'label': 'Game files from your disc, with the title update',
        },
        'config': [{
            'format': 'ini',
            'file': [{'path': DATA + '/settings.ini'}],
            'new': {key: value for row in settings for key, value in row['defaults'].items()},
        }],
        'settings': settings,
        'saves': [DATA + '/SaveData'],
        'folders': {
            'game': [{'path': GAME}],
            'saves': [{'path': DATA + '/SaveData'}],
            'data': [{'path': DATA}],
            # One log per run and per map change, the last five kept. The launcher puts the newest in a crash report.
            'logs': [{'path': DATA + '/logs'}],
        },
        'actions': [
            {'id': 'open-saves', 'label': 'Open the save folder', 'open': 'saves'},
            {'id': 'open-data', 'label': 'Open the settings folder', 'open': 'data',
             'help': 'settings.ini, keymap.ini (the keyboard; F1 in the game changes it), borders for your own border pictures, and your Xbox Live identity if you added one.'},
            {'id': 'open-logs', 'label': 'Open the logs folder', 'open': 'logs',
             'help': 'One log per run and per map change, the last five kept. Attach the newest to a problem report.'},
        ],
        'exit_codes': {'20': 'The game files are not there. Press Set Up Again on the game\'s page.'},
        'looks': {'graphics_key': 'display/renderer', 'in': 'main', 'lines': 480},
        'system': {
            'windows': {'version': '10', 'graphics': {'d3d11': '11_0'}},
            'linux': {'glibc': '2.35', 'graphics': {'vulkan': '1.1'}},      # port/linux/build_appimage.sh checks the glibc
            'minimum': {
                'os': 'Windows 10 or 11 64-bit, or 64-bit Linux from 2022 or newer',
                'gpu': 'A graphics card with Direct3D 11 (Windows) or Vulkan',
                'storage': '2 GB\n8.5 GB with the hi-res texture pack',
            },
        },
    }


def main():
    here = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--version', help='release version, e.g. 1.0.0')
    parser.add_argument('--build', type=Path, default=here / 'build_release' / 'RelWithDebInfo')
    parser.add_argument('--out', type=Path, default=here / 'installer' / 'Output')
    parser.add_argument('--json-only', action='store_true', help='print recomplauncher.json and exit')
    parser.add_argument('--write', action='store_true', help='write recomplauncher.json at the top of the repository and exit')
    parser.add_argument('--check', action='store_true', help='fail when that file is not up to date')
    args = parser.parse_args()
    text = json.dumps(manifest(), indent=2) + '\n'
    kept = here / 'recomplauncher.json'
    if args.write:
        kept.write_text(text, encoding='utf-8', newline='\n')
        return
    if args.check or not args.json_only:
        if not kept.exists() or kept.read_text(encoding='utf-8') != text:
            sys.exit('recomplauncher.json is not up to date: python scripts/recomplauncher_manifest.py --write')
        if args.check:
            return
    if args.json_only:
        sys.stdout.write(text)
        return
    if not args.version:
        parser.error('--version is needed')
    args.out.mkdir(parents=True, exist_ok=True)
    archive = args.out / f'CounterStrike-v{args.version}-Windows-x64.zip'
    with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED) as package:
        for name in ('cs2_xbox_recomp.exe', 'cs_import.exe', 'config.exe', 'insignia_setup.exe', 'cs_tu.xbepatch',
                     'SDL3.dll', 'SDL3-LICENSE.txt', 'Vulkan-LICENSES.txt'):
            package.write(args.build / name, name)
        borders = Path(__file__).resolve().parent.parent / 'borders'
        for p in sorted(borders.rglob('*')):
            if p.is_file():
                package.write(p, 'borders/' + p.relative_to(borders).as_posix())
        package.writestr('recomplauncher.json', text)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    archive.with_suffix('.zip.sha256').write_text(f'{digest}  {archive.name}\n', newline='\n')
    print(f'RecompLauncher ZIP: {archive}\nSHA-256: {digest}')


if __name__ == '__main__':
    main()
