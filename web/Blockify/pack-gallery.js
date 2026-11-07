'use strict';
// Read-only Pack review uses the same Blockify Babylon mesh builder as IFPlayer.
// Script-based payloads are deliberate: ZIPs can be reviewed from file:// without
// fetch(), which browsers prohibit for local sibling JSON files.
(() => {
  const entries = Array.isArray(window.CF_PACK_GALLERY) ? window.CF_PACK_GALLERY : [];
  const list = document.getElementById('assets');
  const status = document.getElementById('status');
  const detail = document.getElementById('detail');
  const canvas = document.getElementById('preview');
  const title = document.getElementById('title');
  title.textContent = String(window.CF_PACK_NAME || 'Pack Review');
  const engine = window.BABYLON ? new BABYLON.Engine(canvas, true, {preserveDrawingBuffer:true}) : null;
  const loaded = window.CF_PACK_LOAD = {};
  let scene = null, chosen = -1;
  const setStatus = message => {status.textContent = String(message)};
  function frame(s) {
    const meshes = s.meshes.filter(m => m.getTotalVertices && m.getTotalVertices() > 0 && m.getBoundingInfo);
    let minimum = null, maximum = null;
    for (const mesh of meshes) {
      mesh.computeWorldMatrix(true);
      const bounds = mesh.getBoundingInfo().boundingBox;
      minimum = minimum ? BABYLON.Vector3.Minimize(minimum, bounds.minimumWorld) : bounds.minimumWorld.clone();
      maximum = maximum ? BABYLON.Vector3.Maximize(maximum, bounds.maximumWorld) : bounds.maximumWorld.clone();
    }
    const target = minimum ? minimum.add(maximum).scale(.5) : BABYLON.Vector3.Zero();
    const size = minimum ? Math.max(...maximum.subtract(minimum).asArray(),.1) : 2;
    const camera = new BABYLON.ArcRotateCamera('orbit', Math.PI/2.8,Math.PI/2.6,size*2.5,target,s);
    camera.attachControl(canvas,true);
    new BABYLON.HemisphericLight('ambient',new BABYLON.Vector3(0,1,0),s).intensity = 1.4;
    s.activeCamera = camera;
  }
  async function select(index) {
    chosen = index;
    const row = entries[index];
    if (!row || !engine) {setStatus('Babylon.js is not available');return;}
    for (const [i, el] of Array.from(list.children).entries()) el.classList.toggle('active', i===index);
    detail.replaceChildren();
    const label = document.createElement('strong');label.textContent = row.name;
    const info = document.createElement('small');info.textContent = `${row.kind==='solid'?'Original animation/solid':'Blockified'} · ${row.creator||'Creator unknown'} · ${row.license||'License review required'}`;
    detail.append(label,info);
    setStatus(`Loading ${row.name}…`);
    try {
      scene?.dispose();scene=null;
      if (row.kind==='solid') {
        const next = new BABYLON.Scene(engine);
        try {
          const filename = row.solid;
          const slash = filename.lastIndexOf('/');
          await BABYLON.SceneLoader.ImportMeshAsync(null,filename.slice(0,slash+1),filename.slice(slash+1),next,undefined,'.glb');
          scene=next;
        } catch(e) {next.dispose();throw e;}
      } else {
        if (!loaded[row.key]) {
          const script = document.createElement('script');
          script.src = row.data;
          await new Promise((resolve,reject) => {script.onload=resolve;script.onerror=()=>reject(new Error('Voxel data unavailable'));document.body.appendChild(script);});
          script.remove();
        }
        if (chosen!==index) return;
        const base = loaded[row.key];
        if (!base || !Array.isArray(base.base_voxels)) throw new Error('Blockify data missing');
        scene = CIFBlockifyBatch.MigrationBlockScene(base.base_voxels,base.dimensions,engine);
      }
      if (chosen!==index) {scene?.dispose();scene=null;return;}
      frame(scene);
      if (scene.animationGroups.length) scene.animationGroups[0].start(true);
      engine.stopRenderLoop();engine.runRenderLoop(()=>scene?.render());
      engine.resize();setStatus(`Previewing ${row.name}`);
    } catch(e) {setStatus(`Could not preview ${row.name}: ${e.message||e}`);console.error(e);}
  }
  for (const [index,row] of entries.entries()) {
    const button=document.createElement('button');button.type='button';button.className='asset';
    const img=document.createElement('img');img.src=row.thumb||'';img.alt='';img.loading='lazy';
    const label=document.createElement('span');label.textContent=row.name;
    const meta=document.createElement('small');meta.textContent=row.kind==='solid'?'Animation / solid':'Blockify';label.append(meta);
    button.append(img,label);button.addEventListener('click',()=>{void select(index)});list.append(button);
  }
  window.addEventListener('resize',()=>engine?.resize());
  if(entries.length) void select(0);
})();
