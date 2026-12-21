"""Build the offline comparison for the 72-second Tokyo run described in feedback.md."""
import argparse
import csv
import json
from pathlib import Path
import shutil
import subprocess


def build(source, signals, folder):
    movie = folder/'tokyo.mp4'
    if not movie.is_file():
        raise ValueError(f'expected the showcase render in {movie}')
    streams = json.loads(subprocess.check_output(['ffprobe', '-v', 'error', '-count_frames',
                         '-show_streams', '-of', 'json', movie]))['streams']
    if (len(streams) != 2 or streams[0].get('nb_read_frames') != '3600' or
            streams[1].get('channels') != 2 or any(float(s['duration']) != 72 for s in streams)):
        raise ValueError('expected 72 seconds at 50 fps with matching stereo audio')
    with (signals/'light.csv').open() as f:
        rows = list(csv.DictReader(f))
    if len(rows) != 3600:
        raise ValueError('the Tokyo comparison expects exactly 3600 fields')
    for name in ('light.csv', 'scan.csv', 'monitor.json', 'recordings/recording.json'):
        shutil.copyfile(signals/name, folder/Path(name).name)
    credit = ('Guillaume J. Lauzier, CC BY 3.0 https://creativecommons.org/licenses/by/3.0/ • '
              'https://commons.wikimedia.org/wiki/File:First_nights_in_Tokyo.webm • '
              "4:3 crop • Music: The Subs - Don't Stop (Autoerotique remix)")
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-ss', '26', '-i', source, '-t', '72',
                    '-vf', 'fps=25,crop=960:720,scale=768:576,setsar=1',
                    '-c:v', 'libx264', '-preset', 'fast', '-crf', '17', '-c:a', 'aac', '-b:a', '256k',
                    '-movflags', '+faststart', '-metadata', 'title=First nights in Tokyo • 00:26 – 01:38',
                    '-metadata', 'comment='+credit, folder/'original.mp4'], check=True)
    data = [[round(float(r[key]), 5) for key in ('input','gain','zoom','degrees','light')] for r in rows]
    page = Path(__file__).with_name('tokyo.html').read_text()
    (folder/'index.html').write_text(page.replace('/*TRACE*/[]', json.dumps(data, separators=(',',':'))))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('source', 'signals', 'folder'):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    build(args.source, args.signals, args.folder)
