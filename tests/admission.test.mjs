import {test} from 'node:test'
import assert from 'node:assert/strict'
import {admission} from '../web/camera.mjs'

test('backlog, stalled writer, asynchronous apply, recovery and v2 unknowns',()=>{
  for(const [wanted,applied] of [[1,0],[1,1],[2,2],[3,3],[0,3],[0,0]]){
    const g=admission({admission:wanted,blocked_ms:1400,orphans:1,orphan_bytes:27},
      {admission:applied,preroll_ready:1,cooldown:0,throttled:0,open_reject:[1,2,3,4,5,6]},1)
    assert.equal(g.allowed,!(wanted|applied))
    assert.equal(g.mismatch,wanted!==applied)
    assert.equal(g.seconds,1.4)
    assert.equal(g.bytes,27)
    assert.deepEqual(g.counters,[1,2,3,4,5,6])
  }
  assert.equal(admission({admission:0},{admission:0,preroll_ready:1},1).allowed,null)
  assert.equal(admission({admission:1},{admission:1},1).allowed,false)
})
