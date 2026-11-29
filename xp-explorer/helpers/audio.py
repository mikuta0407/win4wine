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


def outputs():
    for sink in entries('sinks'):
        ports = sink.get('ports') or []
        if not ports or any(port.get('availability') != 'not available' for port in ports):
            yield sink


def snapshot():
    default = pactl('get-default-sink').strip()
    for sink in outputs():
        emit('default' if sink['name'] == default else 'sink', sink, sink['description'])
    for stream in entries('sink-inputs'):
        props = stream['properties']
        label = props.get('application.name') or props.get('media.name') or f"#{stream['index']}"
        emit('application', stream, label)


def set_output(index):
    target = next((sink for sink in outputs() if sink['index'] == index), None)
    if target is None:
        raise ValueError('audio output is unavailable')
    name = target['name']
    pactl('set-default-sink', name)
    failed = set()
    # Streams can have their own target. Selecting the default also needs
    # to move those streams, including when this device was already default.
    for stream in entries('sink-inputs'):
        if stream['sink'] == index:
            continue
        try:
            pactl('move-sink-input', stream['index'], name)
        except subprocess.CalledProcessError:
            failed.add(stream['index'])
    if failed and any(item['index'] in failed and item['sink'] != index
                      for item in entries('sink-inputs')):
        raise ValueError('could not move all active audio streams')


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
