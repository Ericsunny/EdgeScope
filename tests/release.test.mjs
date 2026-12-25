import {test} from 'node:test'
import assert from 'node:assert/strict'
import {execFileSync} from 'node:child_process'
import {cpSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'

const programs = ['edgescope', 'edgescope-trace', 'edgescope-timing']

function temporaryDirectory(t) {
  const dir = mkdtempSync(join(tmpdir(), 'edgescope-release-'))
  t.after(() => rmSync(dir, {recursive:true, force:true}))
  return dir
}

test('changing only VERSION rebuilds all native programs', t => {
  const cwd = temporaryDirectory(t)
  for (const path of ['Makefile', 'agent', 'trace', 'timing'])
    cpSync(new URL('../' + path, import.meta.url), join(cwd, path), {recursive:true})
  for (const version of ['0.1.0', '0.1.1']) {
    writeFileSync(join(cwd, 'VERSION'), version + '\n')
    execFileSync('make', ['-j2', 'BUILD=out', 'CXXFLAGS=-O0'], {cwd})
    for (const name of programs)
      assert.equal(execFileSync(join(cwd, 'out', name), ['--version'], {encoding:'utf8'}).trim(), name + ' ' + version)
  }
})

test('an incomplete tarball leaves the old installation intact, then a complete upgrade succeeds', t => {
  const cwd = temporaryDirectory(t)
  const prefix = join(cwd, 'prefix')
  mkdirSync(join(prefix, 'bin'), {recursive:true})
  mkdirSync(join(cwd, 'bin'))
  mkdirSync(join(cwd, 'scripts'))
  cpSync(new URL('../scripts/install.sh', import.meta.url), join(cwd, 'scripts/install.sh'))
  const install = () => execFileSync('sh', ['scripts/install.sh'], {
    cwd, env:{...process.env, PREFIX:prefix}, stdio:'pipe'
  })
  for (const name of programs)
    writeFileSync(join(prefix, 'bin', name), 'old ' + name)
  for (const name of programs.slice(0, 2))
    writeFileSync(join(cwd, 'bin', name), 'new ' + name)
  assert.throws(install, /missing .*edgescope-timing/)
  for (const name of programs)
    assert.equal(readFileSync(join(prefix, 'bin', name), 'utf8'), 'old ' + name)
  writeFileSync(join(cwd, 'bin/edgescope-timing'), 'new edgescope-timing')
  install()
  for (const name of programs)
    assert.equal(readFileSync(join(prefix, 'bin', name), 'utf8'), 'new ' + name)
})
