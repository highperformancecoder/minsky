// Tests ravelCAPI::Ravel delegating to the Ravel wasm plugin (jsravel.js).
// Needs a licence token valid for localhost:8000, in $RAVEL_TOKEN or the file wasm/ravelToken.
// usage: node test/ravel.js
const assert=require('assert');
const fs=require('fs');
const tokenFile=require('path').join(__dirname,'../ravelToken');
const token=process.env.RAVEL_TOKEN||(fs.existsSync(tokenFile)&&fs.readFileSync(tokenFile,'utf8').trim());
if (!token) {console.log('no Ravel token (RAVEL_TOKEN or wasm/ravelToken), skipping'); process.exit(0);}
if (!fs.existsSync(require('path').join(__dirname,'../jsravel.js'))) {console.log('jsravel.js not present, skipping'); process.exit(0);}
const createMinsky=require('../jsminsky.js');
// jsravel.js is not modularised: it initialises a global Module asynchronously
const R=require('../jsravel.js');
const {makeMockContext}=require('./mockCanvas.js');

(async()=>{
  const M=await createMinsky();
  for (let i=0; !R.Ravel; ++i) {
    if (i>400) throw new Error('timed out waiting for the Ravel plugin');
    await new Promise(r=>setTimeout(r,50));
  }
  const {ctx,log}=makeMockContext(800,600);
  const m=new M.Minsky(ctx);
  // the plugin checks its licence against the page location
  const loc=new URL('http://localhost:8000/');
  global.window={location:loc};
  global.document={location:loc,getElementById:()=>({innerHTML:'',setAttribute(){}}),
                   createElement:()=>({setAttribute(){}}),getElementsByTagName:()=>[]};
  const call=(p,...a)=>JSON.parse(m.call(p,JSON.stringify(a)).json());

  M.setRavelPlugin(()=>new R.Ravel(ctx,token));
  call('canvas.addRavel'); // the first Ravel is in editor mode
  const r='canvas.itemFocus.';
  const hc={xvectors:[
    {name:'country',dimension:{type:'string',units:''},slices:['AU','NZ','US']},
    {name:'year',dimension:{type:'string',units:''},slices:['2000','2001']}]};
  call(r+'populateHypercube',hc);
  assert.strictEqual(call(r+'numHandles'),2);
  assert.strictEqual(call(r+'handleDescription',0),'country');
  assert.strictEqual(call(r+'numSliceLabels',0),3);
  assert.deepStrictEqual(call(r+'allSliceLabelsAxis',0),['AU','NZ','US']);
  assert.strictEqual(call(r+'selectedHandle'),-1);
  call(r+'setHandleDescription',1,'Y');
  assert.strictEqual(call(r+'handleDescription',1),'Y');

  // state round trips through the plugin, with enums as names
  assert.strictEqual(call(r+'setHandleSortOrder','reverse',0),'reverse');
  call(r+'handleSetReduction',0,'max');
  const state=call(r+'getState');
  assert.strictEqual(state.handleStates[0].order,'reverse');
  assert.strictEqual(state.handleStates[0].reductionOp,'max');
  assert.strictEqual(state.handleStates[1].description,'Y');

  // mouse and key events reach the plugin without error
  call(r+'onMouseOver',5,5);
  call(r+'onMouseDown',5,5);
  call(r+'onMouseMotion',6,6);
  call(r+'onMouseUp',6,6);
  call(r+'onMouseLeave');
  call(r+'adjustSlicer',1);
  call(r+'redistributeHandles');

  // in editor mode the plugin draws into the shared canvas context
  assert.strictEqual(call(r+'editorMode'),true);
  log.length=0;
  m.render(800,600);
  assert(log.length>0,'nothing drawn');
  assert.strictEqual(log.filter(l=>l==='save').length,log.filter(l=>l==='restore').length,
                     'unbalanced save/restore');

  console.log('ok');
})().catch(e=>{console.error(e,e.stack); process.exit(1);});
