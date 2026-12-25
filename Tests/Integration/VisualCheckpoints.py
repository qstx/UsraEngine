"""Tie named visual assertions to replay steps. Only explicit recording can update references."""
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'Tools'))
from VisualDiff import compare_images, compress_capture


def mark_captures(steps, checkpoints):
    indexed = {step['frame']: step for step in steps}
    for frame in checkpoints:
        indexed[frame]['capture'] = True


def verify_captures(output, suite, checkpoints, prefixes, record=False):
    if not checkpoints or len(prefixes) < 2 or len(set(prefixes)) != len(prefixes):
        raise ValueError("Visual checks require checkpoints and independent captures")
    root = Path(__file__).resolve().parent / 'Baselines' / suite
    report = output / 'VisualDiff.json'
    results = []
    for frame, name in checkpoints.items():
        baseline = root / f'{name}.png'
        images = [output / f'{prefix}Frame-{frame}.png' for prefix in prefixes]
        # Recording requires agreement between independent runs (loose/Pak or two Editor Play sessions).
        reference = images[0] if record else baseline
        for image in images:
            diff = compare_images(reference, image)
            results.append(dict(frame=frame, name=name, baseline=str(baseline), actual=str(image), **diff))
            if not diff['passed']:
                print(f"{suite}/{name} frame {frame}: {image}, changedPixels={diff['changedPixels']}, "
                      f"diffRect={diff['diffRect']} {diff.get('error', '')}")
    passed = all(item['passed'] for item in results)
    report.write_text(json.dumps(dict(suite=suite, recording=record, passed=passed, checkpoints=results),
                                 ensure_ascii=False, indent=2), encoding='utf-8')
    if not passed:
        raise AssertionError(f'Visual checks failed. See {report}')
    if record:
        root.mkdir(parents=True, exist_ok=True)
        for frame, name in checkpoints.items():
            compress_capture(output / f'{prefixes[0]}Frame-{frame}.png', root / f'{name}.png')
    print(f"{suite}: {len(results)} visual checks passed. {report}")
