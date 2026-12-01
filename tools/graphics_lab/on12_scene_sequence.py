"""Read-only reprojection analysis of two to four pre-UI scene captures.

Requires NumPy. Metrics use displayed RGB sampled at render-pixel centres.
They describe temporal change and edge energy, not ground-truth image quality,
ghosting absence or performance. Diagnostic readbacks perturb frame pacing.
"""
import argparse
import json
import math
import struct

import numpy as np

from . import recover

HEADER = struct.Struct('<4IQ2I')
KINDS = {'output': (21, 22), 'spatial-reference': (21, 22),
         'depth': (114,), 'geometry-motion': (116,), 'reactive-mask': (0,)}


def metadata(case, sequence):
    if type(sequence) is not int or not 1 <= sequence <= 0xffffffff:
        raise ValueError('Use a positive capture sequence.')
    case = recover.lab(case)
    paths = list(case.glob(f'on12-scene-frame-{sequence}-*.private.json'))
    if not 2 <= len(paths) <= 4:
        raise ValueError('A complete bounded sequence of two to four frames is required.')
    rows = []
    for path in paths:
        row = json.loads(recover._read(path, 8192)[0])
        if (row.get('format') not in ('s7-on12-scene-frame-v1','s7-on12-scene-frame-v2') or row.get('sequence') != sequence
                or type(row.get('frame')) is not int or row['frame'] <= 0
                or type(row.get('epoch')) is not int or row['epoch'] <= 0
                or type(row.get('previous_frame')) is not int or row['previous_frame'] < 0
                or type(row.get('taa_applied')) is not bool or type(row.get('taa_reused')) is not bool):
            raise ValueError('Invalid scene frame or reconstruction metadata.')
        if row['format']=='s7-on12-scene-frame-v1':
            if row['taa_applied'] is not True:raise ValueError('TAA was not applied.')
        if type(row.get('output_unjittered',False))is not bool:raise ValueError('Unknown scene output grid.')
        if type(row.get('current_source_captured',False)) is not bool:
            raise ValueError('Unknown raw current-source capture status.')
        if 'spatial_reference_antialiasing' in row and (type(row['spatial_reference_antialiasing']) not in (int,float)
                or not math.isfinite(row['spatial_reference_antialiasing']) or not 0<=row['spatial_reference_antialiasing']<=1):
            raise ValueError('Unknown spatial-reference filtering.')
        if row['format']=='s7-on12-scene-frame-v2':
            if row.get('output_unjittered',True)is not True:raise ValueError('SDK output must use its unjittered grid.')
            provider=row.get('sdk_provider')
            if (row.get('sdk_applied') is not True or row['taa_applied'] or row['taa_reused']
                    or not isinstance(provider,str) or not 1<=len(provider)<=63 or any(ord(c)<32 or ord(c)>126 for c in provider)
                    or any(type(row.get(k)) is not int or row[k]<=0 for k in ('sdk_submitted','sdk_generation','sdk_command_sequence','jitter_phases'))
                    or not 8<=row['jitter_phases']<=256):
                raise ValueError('SDK output lacks an exclusive applied-frame identity.')
            warmup=row.get('warmup_frames',0)
            if type(warmup)is not int or not 0<=warmup<=256 or row['sdk_submitted']<=warmup:raise ValueError('SDK warmup was not completed before capture.')
            antialiasing=row.get('fallback_antialiasing',0)
            if type(antialiasing)not in(int,float) or not math.isfinite(antialiasing) or not 0<=antialiasing<=1:raise ValueError('Unknown SDK fallback AA state.')
        if path.name != f'on12-scene-frame-{sequence}-{row["frame"]}.private.json':
            raise ValueError('Frame filename and metadata disagree.')
        for name, length in (('render_size', 2), ('output_size', 2), ('jitter', 2), ('camera', 16), ('depth_threshold', 2)):
            values = row.get(name)
            if (not isinstance(values, list) or len(values) != length
                    or any(type(x) not in (int, float) or not math.isfinite(x) for x in values)):
                raise ValueError('Invalid finite scene metadata.')
        if (any(type(x) is not int or not 1 <= x <= 4096 for x in row['render_size'] + row['output_size'])
                or row['render_size'][0] * row['output_size'][1] != row['render_size'][1] * row['output_size'][0]
                or any(abs(x) > .5 for x in row['jitter'])
                or type(row.get('depth_scale')) not in (int, float)
                or not math.isfinite(row['depth_scale']) or row['depth_scale'] <= 0
                or not 0 <= row['depth_threshold'][0] <= .25 or not 0 <= row['depth_threshold'][1] <= 100):
            raise ValueError('Unsupported scene extents, jitter or depth scale.')
        rows.append(row)
    rows.sort(key=lambda row: row['frame'])
    for before, now in zip(rows, rows[1:]):
        if now.get('output_unjittered',False)!=before.get('output_unjittered',False):raise ValueError('Scene output grid changed.')
        if (now['frame'] != before['frame'] + 1 or now['previous_frame'] != before['frame']
                or any(now[k] != before[k] for k in ('format','epoch', 'render_size', 'output_size', 'depth_threshold'))):
            raise ValueError('Scene continuity or history reuse was not demonstrated.')
        if now['format']=='s7-on12-scene-frame-v1':
            if not now['taa_reused']:raise ValueError('TAA history was not reused.')
        elif (now['sdk_submitted']!=before['sdk_submitted']+1
                or now.get('warmup_frames',0)!=before.get('warmup_frames',0)
                or now.get('fallback_antialiasing',0)!=before.get('fallback_antialiasing',0)
                or any(now[k]!=before[k] for k in ('sdk_provider','sdk_generation','sdk_command_sequence','jitter_phases'))):
            raise ValueError('SDK frame sequence or reconstruction context changed.')
    return case, rows


def plane(case, row, kind):
    raw_source = kind == 'current-source'
    if kind not in KINDS and not raw_source:
        raise ValueError('Unknown scene plane kind.')
    if raw_source and row.get('current_source_captured') is not True:
        raise ValueError('This capture does not contain the raw current source.')
    prefix = 'on12-' + kind if kind in ('geometry-motion', 'reactive-mask') else 'on12-scene-' + kind
    path = case / f'{prefix}-{row["sequence"]}-{row["frame"]}.private.bin'
    size = row['output_size'] if kind in ('output', 'spatial-reference') else row['render_size']
    width, height = size
    stride = 16 if kind == 'geometry-motion' else 4
    raw, _ = recover._read(path, HEADER.size + width * height * stride)
    if (len(raw) != HEADER.size + width * height * stride
            or HEADER.unpack_from(raw)[:6] != (32, 1, width, height, row['frame'], row['sequence'])
            or HEADER.unpack_from(raw)[6] not in (KINDS['spatial-reference'] if raw_source else KINDS[kind])):
        raise ValueError('Scene plane identity, shape or format differs.')
    if kind in ('output', 'spatial-reference', 'current-source'):
        bgra = np.frombuffer(raw, np.uint8, offset=32).reshape(height, width, 4)
        return bgra[:, :, [2, 1, 0]].astype(np.float32) / 255
    shape = (height, width, 4) if kind == 'geometry-motion' else (height, width)
    values = np.frombuffer(raw, '<f4', offset=32).reshape(shape)
    if not np.isfinite(values).all():
        raise ValueError('Scene plane contains nonfinite values.')
    # Graded reactive coverage writes values between 0 and 1.
    if kind == 'reactive-mask' and ((values < 0) | (values > 1)).any():
        raise ValueError('Reactive mask is outside [0, 1].')
    return values


def taps(image, x, y):
    """Coordinates are zero-based texel centres; unused taps have zero weight."""
    height, width = image.shape[:2]
    ix, iy = np.floor(x).astype(np.int32), np.floor(y).astype(np.int32)
    fx, fy = x - ix, y - iy
    for by in range(2):
        for bx in range(2):
            weight = (fx if bx else 1 - fx) * (fy if by else 1 - fy)
            yield weight, image[np.clip(iy + by, 0, height - 1), np.clip(ix + bx, 0, width - 1)]


def sample(image, x, y):
    result = np.zeros(x.shape + image.shape[2:], np.float64)
    for weight, value in taps(image, x, y):
        result += value * (weight[:, :, None] if image.ndim == 3 else weight)
    return result


def statistics(values):
    return (dict(count=int(values.size), mean=float(values.mean()), p95=float(np.percentile(values, 95)),
                 maximum=float(values.max())) if values.size else dict(count=0, mean=None, p95=None, maximum=None))


def sdk_output_coverage(row, planes):
    """Exclude current-only footprints on both legacy and corrected source grids.

    Five taps around the nearest centre cover the four cubic taps even when a
    reciprocal UV round-trip straddled an integer in older capture runtimes.
    """
    width,height=row['render_size'];ow,oh=row['output_size'];motion=planes['geometry-motion']
    known=((motion[:,:,3]==1)&(motion[:,:,2]>0)&(planes['reactive-mask']==0)
           &(planes['depth']>0)&(planes['depth']<1)&(abs(motion[:,:,0])<=width)&(abs(motion[:,:,1])<=height))
    y,x=np.mgrid[:oh,:ow];sx=(x+.5)*width/ow-.5;sy=(y+.5)*height/oh-.5
    covered=np.ones((oh,ow),bool)
    for jx,jy in ((0,0),row['jitter']):
        ix=np.rint(sx+jx).astype(np.int32);iy=np.rint(sy+jy).astype(np.int32)
        for by in range(-2,3):
            for bx in range(-2,3):covered&=known[np.clip(iy+by,0,height-1),np.clip(ix+bx,0,width-1)]
    return covered


def compare(before, now, previous, current):
    """Separate depth-qualified stationary and moving samples without a quality verdict."""
    width, height = now['render_size']; ow, oh = now['output_size']
    y, x = np.mgrid[:height, :width].astype(np.float64)
    motion = current['geometry-motion']
    px = x + motion[:, :, 0] + before['jitter'][0] - now['jitter'][0]
    py = y + motion[:, :, 1] + before['jitter'][1] - now['jitter'][1]
    valid = ((motion[:, :, 3] >= .999) & (motion[:, :, 2] > 0) & (current['reactive-mask'] == 0)
             & (current['depth'] > 0) & (current['depth'] < 1) & (px >= 0) & (py >= 0) & (px <= width - 1) & (py <= height - 1))
    threshold = np.maximum(now['depth_threshold'][1], now['depth_threshold'][0] * motion[:, :, 2])
    px, py = np.clip(px, 0, width - 1), np.clip(py, 0, height - 1)
    for weight, old_depth in taps(previous['depth'], px, py):
        valid &= (weight == 0) | ((old_depth > 0) & (old_depth < 1) & (abs(old_depth * before['depth_scale'] - motion[:, :, 2]) <= threshold))
    for kind in ('reactive-mask', 'geometry-motion'):
        for weight, old in taps(previous[kind], px, py):
            valid &= (weight == 0) | ((old == 0) if kind == 'reactive-mask' else (old[:, :, 3] >= .999))
    ox, oy = (x + .5) * ow / width - .5, (y + .5) * oh / height - .5
    old_x, old_y = (px + .5) * ow / width - .5, (py + .5) * oh / height - .5
    luma = np.array([.2126, .7152, .0722])
    current_luma = {}; current_rgb = {}; errors = {}
    for kind in ('output', 'spatial-reference'):
        cx,cy,previous_x,previous_y=ox,oy,old_x,old_y
        if kind=='output' and (now.get('format')=='s7-on12-scene-frame-v2' or now.get('output_unjittered',False)):
            # Reconstruction resolves to an unjittered presentation grid.
            # Depth/motion still describe the jittered render-pixel locations.
            cx=ox-now['jitter'][0]*ow/width;cy=oy-now['jitter'][1]*oh/height
            previous_x=old_x-before['jitter'][0]*ow/width;previous_y=old_y-before['jitter'][1]*oh/height
            valid&=(cx>=0)&(cy>=0)&(cx<=ow-1)&(cy<=oh-1)&(previous_x>=0)&(previous_y>=0)&(previous_x<=ow-1)&(previous_y<=oh-1)
            if now.get('format')=='s7-on12-scene-frame-v2':
                for row,planes,sx,sy in ((now,current,cx,cy),(before,previous,previous_x,previous_y)):
                    for weight,covered in taps(sdk_output_coverage(row,planes),sx,sy):valid&=(weight==0)|covered
        current_rgb[kind] = sample(current[kind], cx, cy)
        current_luma[kind] = current_rgb[kind] @ luma
        errors[kind] = abs(current_luma[kind] - sample(previous[kind], previous_x, previous_y) @ luma) * 255
    speed = np.linalg.norm(motion[:, :, :2], axis=2)
    groups = {}
    for label, mask in (('all', valid), ('stationary', valid & (speed <= .05)), ('moving', valid & (speed > .05))):
        groups[label] = {kind: statistics(values[mask]) for kind, values in errors.items()}
        reference = groups[label]['spatial-reference']['mean']; resolved = groups[label]['output']['mean']
        groups[label]['temporal_change_ratio'] = resolved / reference if reference is not None and reference > 0 else None
    edges = {}
    for kind, values in current_luma.items():
        horizontal = valid[:, 1:] & valid[:, :-1]; vertical = valid[1:] & valid[:-1]
        edges[kind] = statistics(np.concatenate((abs(np.diff(values, axis=1))[horizontal], abs(np.diff(values, axis=0))[vertical])) * 255)
    known = (motion[:, :, 3] >= .999) & (motion[:, :, 2] > 0)
    qualified_speed = speed[valid]
    motion_summary = dict(units='render_pixels_per_frame', known=statistics(speed[known]),
                          qualified=statistics(qualified_speed),
                          qualified_median=float(np.median(qualified_speed)) if qualified_speed.size else None,
                          qualified_over_one_pixel=int((qualified_speed > 1).sum()))
    return dict(frame=now['frame'], previous_frame=before['frame'], render_pixels=width * height,
                camera_changed=now['camera'] != before['camera'], depth_and_reactive_qualified=int(valid.sum()),
                qualified_fraction=float(valid.mean()), motion=motion_summary,
                groups=groups, edge_energy=edges,
                current_reference_difference=statistics((abs(current_luma['output'] - current_luma['spatial-reference']) * 255)[valid]),
                current_reference_rgb_difference=statistics((abs(current_rgb['output'] - current_rgb['spatial-reference']).mean(axis=2) * 255)[valid]))


def analyze(case, sequence):
    case, rows = metadata(case, sequence)
    results = []; previous = {kind: plane(case, rows[0], kind) for kind in KINDS}
    for before, now in zip(rows, rows[1:]):
        current = {kind: plane(case, now, kind) for kind in KINDS}
        results.append(compare(before, now, previous, current)); previous = current
    return dict(format='s7-on12-scene-sequence-analysis-v1', sequence=sequence, frames=[r['frame'] for r in rows],
                method='sdk' if rows[0]['format']=='s7-on12-scene-frame-v2' else 'taa',sdk_provider=rows[0].get('sdk_provider'),warmup_frames=rows[0].get('warmup_frames',0),
                output_unjittered=rows[0].get('output_unjittered',rows[0]['format']=='s7-on12-scene-frame-v2'),
                pairs=results, cpu_only_analysis=True, performance_measured=False, quality_pass=None,
                limitations=['Displayed RGB is sampled at render-pixel centres; native UI is excluded.',
                             'Reprojection uses motion, actual jitter and all contributing previous-depth taps.',
                             'SDK output uses its unjittered grid and excludes current-only compositor footprints.',
                             'Lower temporal change can also reflect blur; edge energy is descriptive, not ground truth.',
                             'A changed camera matrix alone does not establish a meaningful camera pan; inspect motion magnitudes and qualified coverage.',
                             'Current-reference differences compare against a spatial reconstruction, not a native-resolution ground truth; luma and mean absolute RGB use 0..255 units.',
                             'SDK dispatch continuity does not establish how much history the vendor model used.',
                             'This short capture does not prove ghosting absence or performance.'])


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--case', required=True)
    parser.add_argument('--sequence', type=int, default=1); args = parser.parse_args()
    print(json.dumps(analyze(args.case, args.sequence), indent=2, allow_nan=False))


if __name__ == '__main__':
    main()
