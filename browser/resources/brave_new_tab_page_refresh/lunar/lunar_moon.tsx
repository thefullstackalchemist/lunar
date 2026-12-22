/* Copyright (c) 2026 The Lunar Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'

// Lunar's mark: a flat pastel moon with a shadowed crescent and craters.
const craters: Array<[number, number, number]> = [
  [31, 32, 11], [66, 22, 3.5], [78, 50, 8.5], [58, 56, 5],
  [21, 60, 4.5], [62, 75, 6], [37, 80, 7.5],
]

export function Moon(props: React.SVGProps<SVGSVGElement>) {
  const clip = 'moon' + React.useId().replace(/[^\w-]/g, '')
  return (
    <svg className='moon' viewBox='0 0 100 100' aria-hidden='true' {...props}>
      <defs>
        <clipPath id={clip}>
          <circle cx='50' cy='50' r='46' />
        </clipPath>
      </defs>
      <g clipPath={`url(#${clip})`}>
        <circle cx='50' cy='50' r='46' fill='#A99FC6' />
        <circle cx='57' cy='43' r='45' fill='#D6CFE8' />
        {craters.map(([x, y, r]) => (
          <React.Fragment key={`${x}-${y}`}>
            <circle cx={x + 1.8} cy={y + 1.4} r={r + 0.6} fill='#BDB4D6' />
            <circle cx={x} cy={y} r={r} fill='#E7E2F3' />
          </React.Fragment>
        ))}
      </g>
    </svg>
  )
}
