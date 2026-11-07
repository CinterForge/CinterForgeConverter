'use strict';
// Standalone, file-based host for the authored Blockify Babylon.js voxelizer.
// No duplicate voxelizer or network runtime. Input is local; exported edits remain separate.
(() => {
  const $ = id => document.getElementById(id);
  const canvas = $('preview');
  let engine, scene, voxelized = null, lastSource = '', currentIsDemo = false;
  let selectedAsset = null;
  let spreadsheetPlan = null;
  let batchRunning = false;
  let stopBatch = false;
  const completedAssets = new Map();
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
    const name = file.name;
    const extension = /\.gltf$/i.test(name) ? '.gltf' : /\.glb$/i.test(name) ? '.glb' : '';
    if (!extension) throw new Error('Use GLB or GLTF; use Assimp to convert other 3D formats first');
    if (file.url) {
      // Spreadsheet models use the same-origin library so GLTF sidecar URLs
      // resolve correctly. Reject external URLs and arbitrary local file paths.
      const url = new URL(file.url, location.origin);
      if (url.origin !== location.origin || !url.pathname.startsWith('/assets/')) {
        throw new Error('Spreadsheet model must be hosted by the local Converter');
      }
      const slash = url.pathname.lastIndexOf('/');
      await BABYLON.SceneLoader.ImportMeshAsync(null, url.pathname.slice(0, slash + 1),
        url.pathname.slice(slash + 1), target, undefined, extension);
      await target.whenReadyAsync();
      return name;
    }
    const url = URL.createObjectURL(file);
    try {
      await BABYLON.SceneLoader.ImportMeshAsync(null, '', url, target, undefined, extension);
      await target.whenReadyAsync();
    } finally { URL.revokeObjectURL(url); }
    return name;
  }
  async function perform(file=null, project=null) {
    $('download').disabled = true; $('pack-draft').disabled = true; $('blockify').disabled = true; $('sample').disabled = true;
    try {
      show('Loading model into Babylon.js…');
      if (project) {
        const size = project.resolution / 16;
        for (const axis of ['width', 'height', 'depth']) $(axis).value = String(size);
      }
      const dims=dimensions(), name=await makeScene(file);
      currentIsDemo = !file;
      show(`Voxelizing ${name} at ${dims.width} × ${dims.height} × ${dims.depth} blocks…`);
      // Single authoritative algorithm, also used by IFPlayer.
      const result=await CIFBlockify.VoxelizeBlockifyScene(scene,dims,'frame0');
      if (!Array.isArray(result.voxels) || !result.voxels.length) throw new Error('No occupied voxels produced');
      // Base and edits are separate; any authored edit overlay is preserved by downstream consumer.
      voxelized={schema:'cinterforge-blockify-v3',source_name:name,dimensions:dims,
                 resolution:project?.resolution || 16,base_voxels:result.voxels,voxel_edits:[],
                 source_bounds:result.source_bounds,source_to_voxel_scale:result.source_to_voxel_scale};
      lastSource=name.replace(/\.(glb|gltf)$/i,'');
      $('stats').textContent = `${result.voxels.length.toLocaleString()} voxels`;
      show(`Blockify complete: ${result.voxels.length.toLocaleString()} occupied voxels. Export JSON to save.`);
      $('download').disabled=false; $('pack-draft').disabled=false;
    } catch(e) {
      voxelized=null;show(`Blockify failed: ${e.message||e}`);console.error(e);
      if (project) throw e; // Batch must record failures, never count them as completed.
    }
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
  async function savePackDraft(project=null) {
    if (!voxelized) throw new Error('Blockify has not produced any voxels');
    let preview_png = '';
    try { preview_png = canvas.toDataURL('image/png'); } catch (_) { /* optional */ }
    if (preview_png.length > 4_000_000) preview_png = '';
    if (!project && selectedAsset && !currentIsDemo && !$('confirm-selected-source').checked) {
      throw new Error('Confirm that your GLB matches the selected catalog source before attaching attribution');
    }
    const attributed = project ? null : selectedAsset && !currentIsDemo ? selectedAsset : null;
    const source = {provider: attributed?.provider || (project ? 'shared-assets' : ''),
                    asset_id: attributed?.id || project?.uci || '',
                    title: attributed?.title || project?.minecraft_name || lastSource,
                    creator: attributed?.creator || '', license: attributed?.license || '',
                    source_url: attributed?.source_url || '', source_name: lastSource};
    const response = await fetch('/creative-suite/media-encoder/api/blockify/draft', {
      method: 'POST', headers: {'Content-Type':'application/json'},
      body: JSON.stringify({blockify:voxelized, source, preview_png,
                           ...(project ? {project:{uci:project.uci}} : {})})
    });
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || `HTTP ${response.status}`);
    return result;
  }
  function downloadDraft(result) {
    const a=document.createElement('a');
    a.href = result.download; a.download = `ConverterDraft-${result.id}.zip`; a.click();
  }
  $('pack-draft').addEventListener('click', async () => {
    $('pack-draft').disabled = true;
    try {
      show('Saving Pack authoring draft into Builds for Plugins…');
      const result = await savePackDraft();
      downloadDraft(result);
      show('Pack authoring draft saved. Plugins must review it before publication.');
    } catch (error) { show(`Pack draft could not be saved: ${error.message || error}`); }
    finally { $('pack-draft').disabled = false; }
  });

  // Spreadsheet authoring is sequential and reuses the very same perform()
  // voxelizer as the single-asset button. Nothing runs across repository trees.
  const packSelect = $('spreadsheet-pack');
  const batchStatus = message => { $('spreadsheet-status').textContent = message; };
  function spreadsheetRows() {
    if (!spreadsheetPlan) return [];
    return spreadsheetPlan.rows.filter(row => !packSelect.value || row.pack_name === packSelect.value);
  }
  function drawSpreadsheet() {
    const rows = spreadsheetRows();
    const ready = rows.filter(row => row.available).length;
    const complete = rows.filter(row => completedAssets.has(row.uci)).length;
    batchStatus(`${rows.length} assets · ${ready} models available · ${rows.length-ready} missing · ${complete} drafted this session`);
    $('process-spreadsheet').disabled = batchRunning || !ready;
    const list = $('spreadsheet-assets');
    list.replaceChildren();
    for (const row of rows) {
      const item = document.createElement('div'); item.className = 'spreadsheet-row';
      const label = document.createElement('span');
      label.textContent = `${row.minecraft_name || row.name} · ${row.resolution ? row.resolution + ' blocks' : 'Solid'}`;
      const detail = document.createElement('small');
      detail.textContent = `${row.source_path} · ${row.available ? row.pack_name : 'Source missing'}`;
      if (!row.available) detail.className = 'missing';
      label.appendChild(detail); item.appendChild(label);
      if (completedAssets.has(row.uci)) {
        const a = document.createElement('a');
        a.textContent = 'Draft ZIP'; a.href = completedAssets.get(row.uci).download;
        a.download = `ConverterDraft-${completedAssets.get(row.uci).id}.zip`;
        item.appendChild(a);
      }
      const button = document.createElement('button');
      button.type = 'button'; button.className = 'secondary'; button.textContent = 'Process';
      button.disabled = batchRunning || !row.available;
      button.addEventListener('click', () => {
        if (batchRunning) return;
        batchRunning = true;
        drawSpreadsheet();
        void processSpreadsheetRow(row)
          .then(() => batchStatus(`Authoring draft saved for ${row.name}. Download the ZIP from its row.`))
          .catch(error => batchStatus(`Failed: ${error.message || error}`))
          .finally(() => { batchRunning = false; drawSpreadsheet(); });
      });
      item.appendChild(button); list.appendChild(item);
    }
  }
  async function loadSpreadsheet() {
    const response = await fetch('/creative-suite/media-encoder/api/packs/plan');
    const payload = await response.json();
    if (!response.ok) throw new Error(payload.error || `HTTP ${response.status}`);
    spreadsheetPlan = payload;
    packSelect.replaceChildren();
    packSelect.add(new Option('All Packs', ''));
    for (const pack of payload.packs) packSelect.add(new Option(`${pack.name} (${pack.assets})`, pack.name));
    packSelect.disabled = false;
    drawSpreadsheet();
  }
  async function processSpreadsheetRow(row) {
    if (!row.available) throw new Error(`Model missing: ${row.source_path}`);
    if (row.kind === 'solid') {
      const response = await fetch('/creative-suite/media-encoder/api/packs/solid', {
        method:'POST', headers:{'Content-Type':'application/json'},
        body: JSON.stringify({uci:row.uci})
      });
      const result = await response.json();
      if (!response.ok) throw new Error(result.error || `HTTP ${response.status}`);
      completedAssets.set(row.uci, result); return result;
    }
    await perform({name:row.source_path.split('/').pop(), url:row.model_url}, row);
    // perform() intentionally uses the existing JavaScript CIFBlockify algorithm.
    if (!voxelized) throw new Error('No Blockify result');
    const draft = await savePackDraft(row);
    completedAssets.set(row.uci, draft); return draft;
  }
  $('import-spreadsheet').addEventListener('click', async () => {
    const file = $('spreadsheet-file').files?.[0];
    if (!file) { batchStatus('Choose a CSV exported from your spreadsheet.'); return; }
    if (!/\.csv$/i.test(file.name) || file.size > 4 * 1024 * 1024) {
      batchStatus('Use a UTF-8 CSV file of 4 MiB or less.'); return;
    }
    $('import-spreadsheet').disabled = true;
    try {
      const response = await fetch('/creative-suite/media-encoder/api/packs/spreadsheet', {
        method:'POST', headers:{'Content-Type':'text/csv; charset=utf-8'}, body:file
      });
      const receipt = await response.json();
      if (!response.ok) throw new Error(receipt.error || `HTTP ${response.status}`);
      await loadSpreadsheet();
      batchStatus(`Imported ${receipt.total} rows · ${receipt.available} models available · ` +
                  `${receipt.missing} models missing. Previous project sheet preserved as a backup.`);
    } catch(error) { batchStatus(`CSV import failed: ${error.message || error}`); }
    finally { $('import-spreadsheet').disabled = false; }
  });
  $('load-spreadsheet').addEventListener('click', () => {
    void loadSpreadsheet().catch(error => batchStatus(`Spreadsheet unavailable: ${error.message || error}`));
  });
  packSelect.addEventListener('change', drawSpreadsheet);
  $('process-spreadsheet').addEventListener('click', async () => {
    if (batchRunning) return;
    batchRunning = true; stopBatch = false;
    $('stop-spreadsheet').disabled = false;
    const rows = spreadsheetRows().filter(row => row.available && !completedAssets.has(row.uci));
    let succeeded = 0, failed = 0;
    drawSpreadsheet();
    for (let index=0; index<rows.length && !stopBatch; index++) {
      const row = rows[index];
      batchStatus(`Asset ${index+1} of ${rows.length}: ${row.name} · ${succeeded} drafted · ${failed} failed`);
      try { await processSpreadsheetRow(row); succeeded++; }
      catch(error) { failed++; console.error('Content Packs', row.uci, error); }
      // Give the UI a chance to render and accept a stop request between models.
      await new Promise(resolve => setTimeout(resolve, 0));
    }
    batchRunning = false; $('stop-spreadsheet').disabled = true;
    drawSpreadsheet();
    batchStatus(`${stopBatch ? 'Stopped' : 'Finished'}: ${succeeded} new drafts, ${failed} failures. ` +
      'Missing models were skipped. Draft ZIPs are still authoring inputs, not published Packs.');
  });
  $('stop-spreadsheet').addEventListener('click', () => { stopBatch = true; });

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
