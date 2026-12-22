#!/usr/bin/env python3
# Copyright (c) 2026 The Lunar Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Builds Lunar's reload button icons from Leo icons: the same ring as the reload button (leo_browser_refresh) with a
small glyph (trash) shrunk into its centre.

Usage: make_reload_icons.py <leo icons-skia dir> <output dir>
"""
import os
import sys

SCALE = 0.45
# Leo glyphs are centred on 12; leo_browser_refresh's ring on 11.57.
GLYPH_CENTRE = 12.0
RING_CENTRE = 11.57

# Which arguments are absolute x/y coordinates, or relative lengths.
ABS = {'MOVE_TO': 'xy', 'LINE_TO': 'xy', 'H_LINE_TO': 'x', 'V_LINE_TO': 'y',
       'CUBIC_TO': 'xyxyxy', 'ARC_TO': 'rr--- xy'.replace(' ', '')}
REL = {'R_MOVE_TO': 'dd', 'R_LINE_TO': 'dd', 'R_H_LINE_TO': 'd',
       'R_V_LINE_TO': 'd', 'R_CUBIC_TO': 'dddddd', 'R_ARC_TO': 'rr---dd'}


def fmt(v):
  v = round(v, 3)
  return str(int(v)) if v == int(v) else f'{v}f'


def shrink(lines):
  out = []
  for line in lines:
    parts = [p.strip() for p in line.strip().rstrip(',').split(',')]
    cmd, args = parts[0], parts[1:]
    if cmd in ('CANVAS_DIMENSIONS', ''):
      continue
    if cmd == 'CLOSE':
      out.append('CLOSE,')
      continue
    kinds = ABS.get(cmd) or REL.get(cmd)
    if kinds is None or len(kinds) != len(args):
      sys.exit(f'unsupported: {line}')
    nums = [float(a.rstrip('f')) for a in args]
    new = []
    for k, n in zip(kinds, nums):
      if k in 'xy':
        new.append(RING_CENTRE + (n - GLYPH_CENTRE) * SCALE)
      elif k in 'dr':
        new.append(n * SCALE)
      else:
        new.append(n)
    out.append(f"{cmd}, {', '.join(fmt(n) for n in new)},")
  return out


def main(src, dst):
  ring = open(os.path.join(src, 'leo_browser_refresh.icon')).read().strip()
  for glyph, name in (('leo_trash', 'lunar_empty_cache_reload'),):
    inner = shrink(open(os.path.join(src, glyph + '.icon')).readlines())
    body = ring.rstrip(',') + ',\nNEW_PATH,\n' + '\n'.join(inner).rstrip(',')
    with open(os.path.join(dst, name + '.icon'), 'w') as f:
      f.write(body + '\n')


if __name__ == '__main__':
  main(sys.argv[1], sys.argv[2])
