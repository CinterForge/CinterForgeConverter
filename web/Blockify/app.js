'use strict';
// Standalone, file-based host for the authored Blockify Babylon.js voxelizer.
// No duplicate voxelizer or network runtime. Input is local; exported edits remain separate.
(() => {
  const $ = id => document.getElementById(id);
  const canvas = $('preview');
  let engine, scene, voxelized = null, lastSource = '', currentIsDemo = false;
  let selectedAsset = null;
  try {
    const stored = sessionStorage.getItem('cfconverter.selectedAsset.v1');
    selectedAsset = stored ? JSON.parse(stored) : null;
  } catch (_) { selectedAsset = null; }
  if (selectedAsset && typeof selectedAsset === 'object') {
    $('selected-asset').hidden = false;
    $('selected-title').textContent = selectedAsset.title || 'Selected catalog asset';
    $('selected-license').textContent = `Provider: ${selectedAsset.provider || 'unknown'} · License: ${selectedAsset.license || 'not specified'} · Creator: ${selectedAsset.creator || 'not specified'}`;
    try {
      const uri = new URL(String(selectedAsset.source_url || ''));
      if (['http:', 'https:'].includes(uri.protocol)) { $('selected-source').href = uri.href; $('selected-source').hidden = false; }
    } catch (_) { /* no usable provider URL */ }
  }

  const show = message => { $('status').textContent = message; };
  function dimensions() {
    const result = {};
    for (const axis of ['width','height','depth']) {
      const n = Number($(axis).value);
      if (!Number.isInteger(n) || n < 1 || n > 64) throw new Error(`${axis} must be an integer from 1 to 64`);
      result[axis] = n;
    }
    if (result.width * result.height * result.depth > 512) throw new Error('Size exceeds desktop preview limit (512 cubic blocks)');
    return result;
  }
  function setupScene() {
    if (!window.BABYLON || typeof CIFBlockify === 'undefined') throw new Error('Packaged Babylon.js or Blockify is missing');
    if (!engine) engine = new BABYLON.Engine(canvas, true, {preserveDrawingBuffer: true});
    scene?.dispose(); scene = new BABYLON.Scene(engine);
    scene.clearColor = new BABYLON.Color4(.07,.11,.17,1);
    const camera = new BABYLON.ArcRotateCamera('orbit',Math.PI/3,Math.PI/3.2,5, BABYLON.Vector3.Zero(),scene);
    camera.attachControl(canvas,true); camera.wheelPrecision=60;
    const light = new BABYLON.HemisphericLight('ambient',new BABYLON.Vector3(0,1,0),scene);light.intensity=.95;
    engine.stopRenderLoop(); engine.runRenderLoop(()=>scene?.render());
    return scene;
  }
  async function makeScene(file) {
    const target = setupScene();
    if (!file) {
      const mesh = BABYLON.MeshBuilder.CreateBox('demo-cube',{size:1.8},target);
      const material = new BABYLON.StandardMaterial('demo-blue',target);
      material.diffuseColor = new BABYLON.Color3(.26,.62,.93);mesh.material=material;
      return 'Demo cube';
    }
    const extension = file.name.toLowerCase().endsWith('.gltf') ? '.gltf' :
                      file.name.toLowerCase().endsWith('.glb') ? '.glb' : '';
    if (!extension) throw new Error('Use GLB or GLTF; use Assimp to convert other 3D formats first');
    const url = URL.createObjectURL(file);
    try {await BABYLON.SceneLoader.ImportMeshAsync(null, '', url, target, undefined, extension);
      await target.whenReadyAsync();
    } finally { URL.revokeObjectURL(url); }
    return file.name;
  }
  async function perform(file=null) {
    $('download').disabled = true; $('pack-draft').disabled = true; $('blockify').disabled = true; $('sample').disabled = true;
    try {
      show('Loading model into Babylon.js…');
      const dims=dimensions(), name=await makeScene(file);
      currentIsDemo = !file;
      show(`Voxelizing ${name} at ${dims.width} × ${dims.height} × ${dims.depth} blocks…`);
      // Single authoritative algorithm, also used by IFPlayer.
      const result=await CIFBlockify.VoxelizeBlockifyScene(scene,dims,'frame0');
      if (!Array.isArray(result.voxels) || !result.voxels.length) throw new Error('No occupied voxels produced');
      // Base and edits are separate; any authored edit overlay is preserved by downstream consumer.
      voxelized={schema:'cinterforge-blockify-v3',source_name:name,dimensions:dims,
                 resolution:16,base_voxels:result.voxels,voxel_edits:[],
                 source_bounds:result.source_bounds,source_to_voxel_scale:result.source_to_voxel_scale};
      lastSource=name.replace(/\.(glb|gltf)$/i,'');
      $('stats').textContent = `${result.voxels.length.toLocaleString()} voxels`;
      show(`Blockify complete: ${result.voxels.length.toLocaleString()} occupied voxels. Export JSON to save.`);
      $('download').disabled=false; $('pack-draft').disabled=false;
    } catch(e) {voxelized=null;show(`Blockify failed: ${e.message||e}`);console.error(e);}
    finally {$('blockify').disabled=false;$('sample').disabled=false;}
  }
  $('blockify').addEventListener('click',()=>{const f=$('model').files?.[0];if(!f){show('Select a GLB or GLTF first');return;}void perform(f);});
  $('sample').addEventListener('click',()=>void perform());
  $('download').addEventListener('click',()=>{
    if(!voxelized)return;
    const url=URL.createObjectURL(new Blob([JSON.stringify(voxelized,null,2)],{type:'application/json'}));
    const a=document.createElement('a');a.href=url;a.download=(lastSource||'Blockify')+'.blockify.json';a.click();
    setTimeout(()=>URL.revokeObjectURL(url),1500);
  });
  $('pack-draft').addEventListener('click', async () => {
    if (!voxelized) return;
    $('pack-draft').disabled = true;
    try {
      show('Saving Pack authoring draft into Builds for Plugins…');
      let preview_png = '';
      try { preview_png = canvas.toDataURL('image/png'); } catch (_) { /* optional preview */ }
      if (preview_png.length > 4_000_000) preview_png = '';
      if (selectedAsset && !currentIsDemo && !$('confirm-selected-source').checked) {
        throw new Error('Confirm that your GLB file matches the selected source before attaching catalog attribution');
      }
      const attributed = selectedAsset && !currentIsDemo ? selectedAsset : null;
      const source = {provider:attributed?.provider || '', asset_id:attributed?.id || '',
                      title:attributed?.title || lastSource, creator:attributed?.creator || '',
                      license:attributed?.license || '', source_url:attributed?.source_url || '',
                      source_name:lastSource};
      const response = await fetch('/creative-suite/media-encoder/api/blockify/draft', {
        method:'POST', headers:{'Content-Type':'application/json'},
        body:JSON.stringify({blockify:voxelized, source, preview_png})
      });
      const result = await response.json();
      if (!response.ok) throw new Error(result.error || `HTTP ${response.status}`);
      const a = document.createElement('a');
      a.href = result.download; a.download = `ConverterDraft-${result.id}.zip`; a.click();
      show('Pack draft saved in Builds/Intermediates/Packs/ConverterImports. Download the draft ZIP for Plugins review; it is not a published Collection Pack.');
    } catch (error) { show(`Pack draft could not be saved: ${error.message || error}`); }
    finally { $('pack-draft').disabled = false; }
  });
  async function importCompletedJob() {
    const query = new URLSearchParams(location.search);
    const job = query.get('job') || '';
    if (!/^[a-f0-9]{32}$/.test(job)) return;
    const filename = (query.get('name') || 'converted.glb').split(/[\\/]/).pop();
    if (!/\.glb$/i.test(filename)) throw new Error('Only completed GLB jobs can open in Blockify');
    show('Loading converted GLB from Media Encoder…');
    const result = await fetch('/creative-suite/media-encoder/api/download/' + job);
    if (!result.ok) throw new Error('Conversion job is not completed or no longer exists');
    const blob = await result.blob();
    if (blob.size > 128 * 1024 * 1024) throw new Error('GLB exceeds Blockify import limit');
    await perform(new File([blob], filename, {type:'model/gltf-binary'}));
  }
  $('native-convert').addEventListener('click',()=>{
    if(window.webkit?.messageHandlers?.converter)window.webkit.messageHandlers.converter.postMessage({action:'convert'});
    else $('native-status').textContent='Use the bundled Converter CLI for FFmpeg, ImageMagick, and Assimp in a browser.';
  });
  window.CFConverterDesktop = {setNativeStatus:(text)=>{$('native-status').textContent=String(text)}};
  window.addEventListener('resize',()=>engine?.resize());
  window.addEventListener('DOMContentLoaded',()=>{
    try { setupScene(); show('Ready. Choose a GLB/GLTF or use a completed Media Encoder GLB.');
      void importCompletedJob().catch(e=>show(`GLB import failed: ${e.message || e}`));
    } catch(e) { show(String(e)); }
  });
})();
