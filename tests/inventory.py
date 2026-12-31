"""Fail if CTest silently skipped a required capability in a CI configuration."""
import argparse
import json
from pathlib import Path
import platform
import subprocess

CORE = """frontend patch bridge clock signal pal fields display tape head magnetic audio vhs_surface rf
scan copier nipkow xy""".split()
FULL = CORE + """feedback lens render colour_reference sync_reference frontend_reference bridge_reference clock_reference xy_reference nipkow_reference copier_reference
scan_reference pedal_reference tape_reference head_reference cassette_image audio_reference
magnetic_reference pal_reference fields_reference vhs_geometry vhs_crosstalk vhs_comb
vhs_detail vhs_overwrite vhs_image vhs_playback vhs_audit pal_vhs_bench video_input
pal_presets pal_continuous av_pipeline media_pipeline field_order camera_history camera_fields video_study""".split()


def version(*cmd):
    result = subprocess.run(cmd, capture_output=True, text=True, check=True)
    return result.stdout.splitlines()[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=['core','full'])
    parser.add_argument('build', type=Path)
    args = parser.parse_args()
    data = json.loads(subprocess.check_output(['ctest','--show-only=json-v1'], cwd=args.build))
    tests = sorted(t['name'] for t in data['tests'])
    required = set(CORE if args.mode == 'core' else FULL)
    cache = (args.build/'CMakeCache.txt').read_text(encoding='utf-8')
    keys = ('CMAKE_C_COMPILER:', 'CMAKE_BUILD_TYPE:', 'DG_', 'PNG_LIBRARY:')
    settings = [line for line in cache.splitlines() if line.startswith(keys)]
    compiler = next(s.split('=',1)[1] for s in settings if s.startswith('CMAKE_C_COMPILER:'))
    report = dict(platform=platform.platform(), python=platform.python_version(),
                  cmake=version('cmake','--version'), compiler=version(compiler,'--version'),
                  revision=version('git','rev-parse','HEAD'), config=settings,
                  tests=tests, missing=sorted(required-set(tests)))
    report['working_tree_modified'] = bool(subprocess.check_output(
        ['git','status','--porcelain','--untracked-files=normal'], stderr=subprocess.DEVNULL))
    if args.mode == 'full':
        import numpy
        import PIL
        report.update(numpy=numpy.__version__, pillow=PIL.__version__)
        for tool in ('magick','ffmpeg','ffprobe'):
            try:
                report[tool] = version(tool,'-version')
            except (OSError,subprocess.CalledProcessError):
                report[tool] = 'unavailable'
                report['missing'].append(tool)
    text = json.dumps(report,indent=2)
    print(text)
    (args.build/'inventory.json').write_text(text+'\n',encoding='utf-8')
    if report['missing']:
        raise SystemExit('Missing requirements: '+', '.join(report['missing']))


if __name__ == '__main__':
    main()
