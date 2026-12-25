"""Exercise the authored Range scene twice through Editor Play and its Game view."""
import argparse
import json
import os
from pathlib import Path

from DemoSuitePlayerTests import run
from VisualCheckpoints import mark_captures, verify_captures

CAPTURES = {15: 'Landed', 28: 'Paused', 135: 'Complete', 155: 'Restarted'}

PLAYER = 'Ursa.Demo.Tests.RangeController, Ursa.Game'
BOLT = 'Ursa.Demo.Tests.RangeBolt, Ursa.Game'


def recording():
    steps = []

    def click(frame, x, y):
        steps.append({'frame': frame, 'events': [{'type': 'Move', 'x': x, 'y': y}, {'type': 'Down'}]})
        steps.append({'frame': frame + 1, 'events': [{'type': 'Up'}]})

    def check(frame, shots, hits, paused=False, ready=True):
        values = {'shots': shots, 'hits': hits, 'health': 100 - 25 * hits,
                  'paused': paused, 'coolingDown': not ready}
        step = {'frame': frame, 'expect': {'scene': 'Range', 'behaviours': {PLAYER: values}}}
        if ready:
            values['grounded'] = True
        steps.append(step)

    # 30 Hz. Leave 25 frames for each 0.75 s cooldown, including button release.
    check(15, 0, 0)
    click(16, 920, 680)
    click(18, 920, 26)
    check(20, 1, 0, paused=True, ready=False)
    click(21, 920, 680)
    check(28, 1, 0, paused=True, ready=False)
    click(29, 920, 26)
    check(55, 1, 1)
    for count in (2, 3, 4):
        frame = 56 + (count - 2) * 27
        click(frame, 920, 680)
        check(frame + 25, count, count)
    click(137, 230, 26)
    check(155, 0, 0)
    click(156, 920, 680)
    click(158, 920, 26)
    check(160, 1, 0, paused=True, ready=False)
    click(161, 230, 26)
    check(179, 0, 0)
    click(180, 920, 680)
    check(205, 1, 1)
    # Stop with a live projectile and cooldown to exercise cleanup on Play exit.
    click(206, 920, 680)
    check(208, 2, 1, ready=False)
    mark_captures(steps, CAPTURES)
    return steps


def verify(output, index):
    result = json.loads((output / f'RangeRun-{index}.json').read_text(encoding='utf-8'))
    assert result['injectedWindowInput'] and all(item['passed'] for item in result['evidence'])
    states = {item['frame']: item['state'] for item in result['evidence']}
    assert list(states) == [s['frame'] for s in recording()]
    baseline = states[15]['objects']
    for frame in (20, 28, 160, 208):
        assert BOLT in states[frame]['behaviours'] and states[frame]['objects'] == baseline + 1, frame
    assert states[20]['behaviours'][BOLT]['position'] == states[28]['behaviours'][BOLT]['position']
    for frame in (55, 81, 108, 135, 155, 179, 205):
        assert BOLT not in states[frame]['behaviours'] and states[frame]['objects'] == baseline, frame
    restore = json.loads((output / f'AuthorRestore-{index}.json').read_text(encoding='utf-8'))
    assert restore['dirty'] and restore['before'] == restore['after']
    objects = restore['after']['gameObjects']
    components = [c for obj in objects for c in obj['components']]
    fields = next(c['data']['scriptPayload']['Fields'] for c in components if c['data'].get('typeName') == PLAYER)
    assert fields['target']['$ursaReference']['Id'] in {o['id'] for o in objects if o['name'] == 'Target'}
    assert fields['followCamera']['$ursaReference']['Id'] in {c['id'] for c in components if c['type'] == 'ursa.Camera'}
    for frame in (15, 155, 179):
        current = states[frame]['behaviours'][PLAYER]
        assert fields['boltPrefab'] == current['boltPrefab']
        for reference in ('target', 'followCamera'):
            assert fields[reference]['$ursaReference']['Id'] == current[reference]['$ursaReference']['Id']


def main():
    parser = argparse.ArgumentParser()
    for name in ('editor', 'project', 'output'):
        parser.add_argument('--' + name, type=lambda p: Path(p).resolve(), required=True)
    parser.add_argument('--record-baselines', action='store_true')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    path = args.output / 'RangeReplay.json'
    path.write_text(json.dumps({'format': 'UrsaFrameReplay', 'version': 1, 'framesPerSecond': 30, 'steps': recording()}), encoding='utf-8')
    run([args.editor, args.project, path, args.output, '--range'], args.output,
        dict(os.environ, URSA_USER_DATA_ROOT=str(args.output / 'user')))
    for index in range(2):
        verify(args.output, index)
    verify_captures(args.output, 'RangeEditor', CAPTURES, ['Run-0-', 'Run-1-'], args.record_baselines)
    print('Two Range Play runs verified combat, pause, restart and author graph restoration with intact references.')


if __name__ == '__main__':
    main()
