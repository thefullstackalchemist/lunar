// Copyright (c) 2026 The Lunar Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Lunar: renames "Brave" to "Lunar" in the string files that branding.js
// copies into the Chromium tree, and in a Lunar copy of Brave's own strings
// (brave_generated_resources.grd), so brave-core's sources stay untouched.
// Translations are keyed by the English text, so renamed messages show in
// English until Lunar has its own translations.

import fs from 'fs-extra'
import path from 'node:path'

// Names of Brave's services Lunar still uses, and attribution, stay as is.
const BRAVE_WORD = /\bBrave\b(?! (?:Search|Software|Authors))/g

const isStringFile = (file) => /\.grdp?$/.test(file)

const rename = (text) => text.replace(BRAVE_WORD, 'Lunar')

// Returns the Lunar-branded content for `sourceFile`, or null if the file is
// copied as is.
const transform = (sourceFile) => {
  if (!isStringFile(sourceFile)) {
    return null
  }
  return rename(fs.readFileSync(sourceFile, 'utf8'))
}

const writeIfChanged = (file, content) => {
  if (!fs.existsSync(file) || fs.readFileSync(file, 'utf8') !== content) {
    fs.outputFileSync(file, content)
  }
}

// Writes chrome/app/lunar/brave_generated_resources.grd and its parts, which
// //brave/app:brave_generated_resources builds instead of Brave's. Parts are
// read next to the .grd; translations from brave/app/resources.
const writeBraveGeneratedResources = (braveAppDir, chromeAppDir) => {
  const outDir = path.join(chromeAppDir, 'lunar')
  const grd = path.join(braveAppDir, 'brave_generated_resources.grd')
  const baseDir = path.relative(outDir, braveAppDir)
  let content = rename(fs.readFileSync(grd, 'utf8'))
  // Translations are read relative to base_dir, which stays this directory
  // (grit resolves the resource ids file against it too).
  content = content.replaceAll(
    '<file path="resources/',
    `<file path="${baseDir}/resources/`,
  )
  writeIfChanged(path.join(outDir, 'brave_generated_resources.grd'), content)
  for (const [, part] of content.matchAll(/<part file="([^"]+)"/g)) {
    writeIfChanged(
      path.join(outDir, part),
      rename(fs.readFileSync(path.join(braveAppDir, part), 'utf8')),
    )
  }
}

export default { transform, writeBraveGeneratedResources }
