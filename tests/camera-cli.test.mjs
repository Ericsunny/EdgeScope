import test from 'node:test'
import assert from 'node:assert/strict'
import {spawnSync} from 'node:child_process'
import {symlinkSync,mkdtempSync,unlinkSync,rmdirSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join,resolve} from 'node:path'
test('isolated camera alias stays passive and rejects ambiguous input',
  {skip:process.platform!=='linux'},()=>{
    const dir=mkdtempSync(join(tmpdir(),'es-test-')),alias=join(dir,'rkcammon')
    symlinkSync(resolve('build/edgescope'),alias)
    try{
      const panel=spawnSync(alias,['--basic','--count','1','--unit','missing.service'],{encoding:'utf8'})
      assert.equal(panel.status,0)
      assert.match(panel.stdout,/EdgeScope/)
      const command=resolve('build/edgescope')
      for(const [bin,args] of [[command,['camera','--legacy']],[alias,['--legacy']]]){
        const view=spawnSync(bin,[...args,'--unit','missing.service','--count','1'],{encoding:'utf8',timeout:3000})
        assert.equal(view.status,0)
        assert.match(view.stdout,/EdgeScope/)
      }
      for(const [bin,args] of [[command,['camera']],[command,[]],[alias,['--basic']]]){
        const failure=spawnSync(bin,[...args,'--supervisor','2147483647','--count','1'],{encoding:'utf8',timeout:3000})
        assert.equal(failure.status,1)
        assert.equal(failure.stdout,'')
        assert.match(failure.stderr,/v2 supervisor status unavailable or invalid/)
      }
      for(const args of [['--interval','0'],['--interval','61'],['--unit','a.service','--supervisor','1'],
        ['--supervisor','0'],['--supervisor','-1'],['--supervisor','2','--legacy'],
        ['--supervisor','2','--journal'],['--supervisor','2','--supervisor','3'],
        ['--journal','--count','201'],['--journal','--unit','bad;unit.service'],['--timing']])
        assert.equal(spawnSync(alias,args,{timeout:1500}).status,2)
    }finally{
      unlinkSync(alias)
      rmdirSync(dir)
    }
  })
