"""Exercise the authored Range scene twice through Editor Play and its Game view."""
import argparse
import json
import os
from pathlib import Path

from DemoSuitePlayerTests import run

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
            # Wait on simulation state rather than assuming an Editor frame duration.
            step['waitForRange'] = {'grounded': True, 'coolingDown': False, 'hits': hits}
        steps.append(step)

    check(2, 0, 0)
    click(3, 920, 680)
    click(5, 920, 26)
    check(7, 1, 0, paused=True, ready=False)
    click(8, 920, 680)
    check(14, 1, 0, paused=True, ready=False)
    click(15, 920, 26)
    check(18, 1, 1)
    for count in (2, 3, 4):
        frame = 20 + (count - 2) * 4
        click(frame, 920, 680)
        check(frame + 3, count, count)
    click(33, 230, 26)
    check(37, 0, 0)
    click(38, 920, 680)
    click(40, 920, 26)
    check(42, 1, 0, paused=True, ready=False)
    click(43, 230, 26)
    check(47, 0, 0)
    click(48, 920, 680)
    check(51, 1, 1)
    # Stop with a live projectile and cooldown to exercise cleanup on Play exit.
    click(52, 920, 680)
    check(54, 2, 1, ready=False)
    return steps


def verify(output, index):
    result = json.loads((output / f'RangeRun-{index}.json').read_text(encoding='utf-8'))
    assert result['injectedWindowInput'] and all(item['passed'] for item in result['evidence'])
    states = {item['frame']: item['state'] for item in result['evidence']}
    assert list(states) == [s['frame'] for s in recording()]
    baseline = states[2]['objects']
    for frame in (7, 14, 42, 54):
        assert BOLT in states[frame]['behaviours'] and states[frame]['objects'] == baseline + 1, frame
    assert states[7]['behaviours'][BOLT]['position'] == states[14]['behaviours'][BOLT]['position']
    for frame in (18, 23, 27, 31, 37, 47, 51):
        assert BOLT not in states[frame]['behaviours'] and states[frame]['objects'] == baseline, frame
    restore = json.loads((output / f'AuthorRestore-{index}.json').read_text(encoding='utf-8'))
    assert restore['dirty'] and restore['before'] == restore['after']
    objects = restore['after']['gameObjects']
    components = [c for obj in objects for c in obj['components']]
    fields = next(c['data']['scriptPayload']['Fields'] for c in components if c['data'].get('typeName') == PLAYER)
    assert fields['target']['$ursaReference']['Id'] in {o['id'] for o in objects if o['name'] == 'Target'}
    assert fields['followCamera']['$ursaReference']['Id'] in {c['id'] for c in components if c['type'] == 'ursa.Camera'}
    for frame in (2, 37, 47):
        current = states[frame]['behaviours'][PLAYER]
        assert fields['boltPrefab'] == current['boltPrefab']
        for reference in ('target', 'followCamera'):
            assert fields[reference]['$ursaReference']['Id'] == current[reference]['$ursaReference']['Id']


def main():
    parser = argparse.ArgumentParser()
    for name in ('editor', 'project', 'output'):
        parser.add_argument('--' + name, type=lambda p: Path(p).resolve(), required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    path = args.output / 'RangeReplay.json'
    path.write_text(json.dumps({'format': 'UrsaFrameReplay', 'version': 1, 'steps': recording()}), encoding='utf-8')
    run([args.editor, args.project, path, args.output, '--range'], args.output,
        dict(os.environ, URSA_USER_DATA_ROOT=str(args.output / 'user')))
    for index in range(2):
        verify(args.output, index)
    print('Two Range Play runs verified combat, pause, restart and author graph restoration with intact references.')


if __name__ == '__main__':
    main()
