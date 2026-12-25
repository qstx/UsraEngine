"""Drive the third-person range through Player window events and inspect actual poses."""
import argparse
import json
import math
import os
from pathlib import Path

from DemoSuitePlayerTests import run
from VisualCheckpoints import mark_captures, verify_captures

CAPTURES = {15: 'Landed', 50: 'Paused', 158: 'Complete', 180: 'Restarted'}


def key(code, down=True):
    return {'type': 'KeyDown' if down else 'KeyUp', 'key': code}


def move(x, y):
    return {'type': 'Move', 'x': x, 'y': y}


def play(args, name, rate, events, capture=None, start_menu=False, package=None):
    folder = args.output / name
    folder.mkdir(parents=True, exist_ok=True)
    replay = folder / 'Replay.json'
    steps = [{'frame': frame, 'events': inputs} for frame, inputs in sorted(events.items())]
    if capture:
        mark_captures(steps, capture)
    replay.write_text(json.dumps({'format': 'UrsaFrameReplay', 'version': 1,
                                 'framesPerSecond': rate, 'steps': steps}), encoding='utf-8')
    startup = ['--pak', package] if package else ['--project', args.project]
    command = [args.player, *startup, '--hidden', '--frames', steps[-1]['frame'], '--replay', replay]
    if not start_menu:
        command += ['--scene', 'Tests/Range/Range.ursascene']
    run(command, folder, dict(os.environ, URSA_USER_DATA_ROOT=str(folder / 'user')))
    result = json.loads((folder / 'ReplayResult.json').read_text(encoding='utf-8'))
    assert result['injectedWindowInput'] and all(e['passed'] for e in result['evidence'])
    states = {e['frame']: e['state'] for e in result['evidence']}
    assert sorted(states) == sorted(events)
    return states


def ranger(states, frame):
    state = states[frame]
    assert state['scene'] == 'Range' and state['buildIndex'] == 2 and not state['hasLoadError'], state
    data = state['behaviours']['Ursa.Demo.Tests.RangeController, Ursa.Game']
    assert data['activeScenePath'] == 'Tests/Range/Range.ursascene'
    return data


def slide(args, rate):
    start = rate // 2 + 1
    end = start + rate * 3 // 2
    states = play(args, f'wall-{rate}', rate, {
        1: [], start - 1: [], start: [key(6), key(9)], start + rate: [],
        end - 1: [], end: [key(6, False), key(9, False)]}, [start - 1] if rate == 30 else None)
    assert not ranger(states, 1)['grounded']
    resting = ranger(states, start - 1)
    assert resting['grounded'] and abs(resting['position'][1]) < 0.01, resting
    wall, moved = ranger(states, start + rate), ranger(states, end - 1)
    assert wall['sliding'] and moved['sliding'] and moved['grounded'], (wall, moved)
    assert abs(moved['position'][0] - 2.89) < 0.03 and moved['position'][2] < wall['position'][2] - 1.4
    assert abs(moved['position'][2] + 7.5 / math.sqrt(2)) < 0.01, moved
    for i in range(3):
        travel = moved['position'][i] - resting['position'][i]
        follow = moved['cameraPosition'][i] - resting['cameraPosition'][i]
        assert abs(travel - follow) < 0.001, (resting, moved)
    return moved['position']


def course(args):
    states = play(args, 'ramp', 30, {
        16: [key(7)], 40: [key(7, False), key(6)], 66: [],
        99: [key(6, False)], 101: [], 102: [key(8)], 154: [key(8, False)]})
    mid, top, base = [ranger(states, i) for i in (66, 101, 154)]
    assert all(p['grounded'] for p in (mid, top, base)), (mid, top, base)
    assert 0.7 < mid['position'][1] < 1.6 and abs(top['position'][1] - 2) < 0.05, (mid, top)
    assert abs(base['position'][1]) < 0.03 and base['position'][2] > -0.3, base


def focus_and_turn(args):
    states = play(args, 'input', 30, {
        1: [], 2: [move(100, 215), {'type': 'Down'}], 3: [{'type': 'Up'}],
        21: [move(320, 300), {'type': 'Down', 'button': 1}],
        22: [move(470, 300)], 23: [{'type': 'Up', 'button': 1}, key(6)],
        29: [], 30: [{'type': 'Focus', 'focused': False}],
        35: [move(100, 500), {'type': 'Focus', 'focused': True}],
        39: [], 40: [key(6, False)], 41: [key(6)], 45: [key(6, False)],
        46: [move(64, 26), {'type': 'Down'}], 47: [{'type': 'Up'}], 49: []}, start_menu=True)
    assert states[1]['scene'] == states[49]['scene'] == 'Menu'
    turned = ranger(states, 22)
    assert abs(turned['heading'] - 30) < 0.001 and turned['cameraPosition'][0] < -2, turned
    before = ranger(states, 29)['position']
    assert before[0] > 0.4 and before[2] < -0.8, before
    for frame in (30, 35, 39, 40):
        assert math.dist(before, ranger(states, frame)['position']) < 0.001
    assert math.dist(before, ranger(states, 45)['position']) > 0.6


BOLT = 'Ursa.Demo.Tests.RangeBolt, Ursa.Game'


def tap(code):
    return [key(code), key(code, False)]


def muzzle_clearance(args):
    states = play(args, 'clearance', 30, {
        15: [], 16: tap(1), 17: [], 35: [], 42: tap(1), 43: [], 63: [],
        68: [key(9)], 88: [key(9, False), move(200, 350), {'type': 'Down', 'button': 1}],
        89: [move(650, 350)], 90: [{'type': 'Up', 'button': 1}],
        91: tap(1), 95: []})
    initial = ranger(states, 15)
    assert initial['grounded'] and initial['health'] == 100, initial
    for frame in (16, 17, 35, 42, 43, 63):
        hero = ranger(states, frame)
        assert math.dist(initial['position'], hero['position']) < 0.0001, (frame, hero)
        assert math.dist(initial['cameraPosition'], hero['cameraPosition']) < 0.0001, (frame, hero)
    for frame, shots in ((16, 1), (42, 2)):
        assert ranger(states, frame)['shots'] == shots and BOLT in states[frame]['behaviours']
    assert ranger(states, 63)['hits'] == 2 and ranger(states, 63)['health'] == 50
    wall = ranger(states, 90)
    assert abs(wall['heading'] - 90) < 0.001 and abs(wall['position'][0] - 2.89) < 0.03, wall
    for frame in (91, 95):
        hero = ranger(states, frame)
        assert hero['shots'] == 2 and not hero['coolingDown'] and BOLT not in states[frame]['behaviours'], hero
        assert math.dist(wall['position'], hero['position']) < 0.0001, hero


def battle(args, package=None):
    # Space and P are real key taps. Keep Space down over the second scene replacement.
    states = play(args, 'battle-pak' if package else 'battle', 30, {
        15: [], 16: tap(1), 17: tap(1), 19: tap(41), 24: tap(1),
        34: [move(500, 400), {'type': 'Down'}], 35: [{'type': 'Up'}], 50: [],
        51: tap(41), 52: tap(1), 69: [], 80: [],
        82: [move(500, 400), {'type': 'Down'}], 83: [{'type': 'Up'}], 106: [],
        108: tap(1), 132: [], 134: tap(1), 158: [], 159: tap(1), 161: [],
        162: [move(220, 26), {'type': 'Down'}], 163: [{'type': 'Up'}], 165: [], 180: [],
        182: [key(1)], 185: tap(41), 187: [move(220, 26), {'type': 'Down'}],
        188: [{'type': 'Up'}], 190: [], 218: [], 219: [key(1, False)], 220: tap(1), 245: []}, CAPTURES, package=package)
    baseline = states[15]['objects']

    def check(frame, shots, hits, cooldown=False, paused=False, flying=False):
        state = states[frame]
        hero = ranger(states, frame)
        assert (hero['shots'], hero['hits'], hero['health']) == (shots, hits, 100 - 25 * hits), (frame, hero)
        assert (hero['coolingDown'], hero['paused']) == (cooldown, paused), (frame, hero)
        assert (BOLT in state['behaviours']) == flying and state['objects'] == baseline + flying, state

    check(15, 0, 0)
    check(16, 1, 0, True, flying=True)
    check(17, 1, 0, True, flying=True)
    frozen = states[19]['behaviours'][BOLT]['position']
    assert frozen[2] < states[16]['behaviours'][BOLT]['position'][2]
    for frame in (19, 24, 34, 35, 50):
        check(frame, 1, 0, True, True, True)
        assert states[frame]['behaviours'][BOLT]['position'] == frozen
    check(51, 1, 0, True, flying=True)
    check(52, 1, 0, True, flying=True)
    assert states[52]['behaviours'][BOLT]['position'][2] < frozen[2]
    check(69, 1, 1, True)
    for frame, count in ((80, 1), (106, 2), (132, 3), (158, 4), (161, 4)):
        check(frame, count, count)
    assert len({states[f]['token'] for f in (15, 165, 190)}) == 3
    check(182, 1, 0, True, flying=True)
    check(185, 1, 0, True, True, True)
    for frame in (165, 180, 190, 218, 219):
        check(frame, 0, 0)
    assert ranger(states, 218)['grounded']
    check(220, 1, 0, True, flying=True)
    check(245, 1, 1)
    print('Four hits, paused projectile and cooldown, two reloads and held input passed.')


def main():
    parser = argparse.ArgumentParser()
    for option in ('player', 'project', 'output'):
        parser.add_argument('--' + option, type=lambda p: Path(p).resolve(), required=True)
    parser.add_argument('--package-tool', type=Path, required=True)
    parser.add_argument('--configuration', required=True)
    parser.add_argument('--record-baselines', action='store_true')
    args = parser.parse_args()
    slow, fast = slide(args, 30), slide(args, 120)
    assert math.dist(slow, fast) < 0.0001, (slow, fast)
    print('Wall slide at 30 and 120 FPS:', slow, fast)
    course(args)
    focus_and_turn(args)
    muzzle_clearance(args)
    battle(args)
    package = args.output / 'Range.pak'
    run([args.package_tool.resolve(), '--project-root', args.project, '--configuration', args.configuration,
         '--output', package], args.output, dict(os.environ, URSA_USER_DATA_ROOT=str(args.output / 'user')))
    battle(args, package)
    verify_captures(args.output, 'RangePlayer', CAPTURES, ['battle/', 'battle-pak/'], args.record_baselines)
    print('Range landing, slope traversal, camera follow, turn, focus suppression and menu round trip passed.')


if __name__ == '__main__':
    main()
