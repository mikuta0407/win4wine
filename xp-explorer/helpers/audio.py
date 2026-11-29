#!/usr/bin/env python3
"""PulseAudio and PipeWire-Pulse operations for the Win2k audio dialog."""
import argparse
import json
import os
import subprocess
import sys


def pactl(*args):
    return subprocess.run(
        ['pactl', *map(str, args)], env=dict(os.environ, LC_ALL='C'),
        capture_output=True, text=True, check=True, timeout=2,
    ).stdout


def entries(kind):
    return json.loads(pactl('--format=json', 'list', kind))


def level(entry):
    channels = (entry.get('volume') or {}).values()
    return round(max((channel['value'] for channel in channels), default=0) * 100 / 65536)


def emit(kind, entry, label):
    label = ' '.join(label.split())
    print(kind, entry['index'], level(entry), int(entry['mute']), label, sep='\t')


def snapshot():
    default = pactl('get-default-sink').strip()
    for sink in entries('sinks'):
        emit('default' if sink['name'] == default else 'sink', sink, sink['description'])
    for stream in entries('sink-inputs'):
        props = stream['properties']
        label = props.get('application.name') or props.get('media.name') or f"#{stream['index']}"
        emit('application', stream, label)


def set_output(index):
    default = pactl('get-default-sink').strip()
    sinks = entries('sinks')
    previous = next((sink['index'] for sink in sinks if sink['name'] == default), None)
    if index == previous:
        return
    streams = entries('sink-inputs')
    pactl('set-default-sink', index)
    for stream in streams:
        if stream['sink'] == previous:
            try:
                pactl('move-sink-input', stream['index'], index)
            except subprocess.CalledProcessError:
                # A playback stream may have ended or been moved already.
                if any(item['index'] == stream['index'] and item['sink'] != index
                       for item in entries('sink-inputs')):
                    raise


def main():
    parser = argparse.ArgumentParser()
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('snapshot')
    commands.add_parser('output').add_argument('index', type=int)
    set_control = commands.add_parser('set')
    set_control.add_argument('target', choices=('sink', 'sink-input'))
    set_control.add_argument('index', type=int)
    set_control.add_argument('control', choices=('volume', 'mute'))
    set_control.add_argument('value', type=int)
    args = parser.parse_args()
    if args.command == 'snapshot':
        snapshot()
    elif args.command == 'output':
        set_output(args.index)
    else:
        value = f'{max(0, min(150, args.value))}%' if args.control == 'volume' else int(bool(args.value))
        pactl(f'set-{args.target}-{args.control}', args.index, value)
    print('OK')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError):
        print('ERROR')
        sys.exit(1)
