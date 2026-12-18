// SPDX-License-Identifier: MIT
const fs=require('fs'),assert=require('assert').strict;
const src=fs.readFileSync('DM32-IQ-Check.html','utf8').split('<script>')[1].split('</script>')[0];
const {frame,parse,snapshot}=Function('document',src+';return {frame,parse,snapshot}')({getElementById:()=>({})});
async function test(){
 assert.equal(Buffer.from(frame(2,1,[])).toString('hex'),'a55a02010000985e');
 assert.equal(Buffer.from(frame(32,2,[0,0,48])).toString('hex'),'a55a20020300000030f9cc');
 const reply=frame(160,2,[0,52,18,0,0]),bad=reply.slice();bad[6]^=8;
 const buf=[9,10,...bad,...frame(160,1,[0]),...reply.slice(0,-1)];
 assert.equal(parse(buf,32,2),undefined);buf.push(reply[reply.length-1]);
 assert.deepEqual([...parse(buf,32,2)],[52,18,0,0]);
 assert.throws(()=>parse([...frame(255,2,[4])],32,2));
 for(const board of ['DM-32UV','wrong']){
  let count=0;
  const ask=async(c,p)=>{
   if(count++===0){assert.equal(c,2);assert.equal(p.length,0);return Buffer.from('board='+board+'\nproto=1\ngit=809b28c0\n')}
   assert.equal(c,32);assert.equal(p.length,3);assert.deepEqual(p.slice(0,2),[0,0]);return [7,227,0,0]
  };
  if(board==='wrong'){await assert.rejects(snapshot(ask,'FM'));assert.equal(count,1)}
  else{const result=await snapshot(ask,'FM');assert.equal(count,31);assert.equal(result.samples[1]['0x76'],'0xe307')}
 }
 console.log('Protocol tests passed');
}
test().catch(e=>{console.error(e);process.exitCode=1});
