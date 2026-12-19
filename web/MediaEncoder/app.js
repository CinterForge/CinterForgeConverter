"use strict";
const api = "/creative-suite/media-encoder/api";
const elements = Object.fromEntries(["add","remove","start","stop","drop","files","rows","empty","message","count","preset","resolution","quality","outputName","apply","engine"].map(id => [id, document.getElementById(id)]));
let jobs = [];
let selectedId = null;
let uploading = false;
async function request(path, options = {}) {
    const response = await fetch(api + path, options);
    const data = await response.json();
    if (!response.ok) throw new Error(data.error || `HTTP ${response.status}`);
    return data;
}
function error(message) { elements.message.textContent = message || ""; }
function settings() { return {preset:elements.preset.value,resolution:elements.resolution.value,quality:elements.quality.value,output_name:elements.outputName.value.trim()}; }
function select(job) {
    selectedId = job.id;
    elements.preset.value = job.preset;
    elements.resolution.value = job.resolution;
    elements.quality.value = job.quality;
    elements.outputName.value = job.output_name || "";
    render();
}
function render() {
    elements.rows.replaceChildren();
    elements.empty.hidden = jobs.length > 0;
    elements.count.textContent = `${jobs.length} item${jobs.length === 1 ? "" : "s"}`;
    for (const job of jobs) {
        const row = document.createElement("tr");
        if (job.id === selectedId) row.classList.add("selected");
        row.addEventListener("click", () => select(job));
        const source = document.createElement("td");
        const name = document.createElement("div");
        name.className = "filename";
        name.textContent = job.filename;
        source.append(name);
        const details = document.createElement("div");
        details.className = "sub";
        details.textContent = job.size ? `${(job.size / 1048576).toFixed(1)} MB` : "";
        source.append(details);
        const preset = document.createElement("td");
        preset.textContent = job.preset.toUpperCase();
        const state = document.createElement("td");
        const status = document.createElement("span");
        status.className = `pill ${job.state}`;
        status.textContent = job.state === "running" ? `${Math.floor(job.progress || 0)}% Encoding` : job.state;
        state.append(status);
        if (job.state === "running") {
            const track = document.createElement("div");
            track.className = "progress";
            const bar = document.createElement("span");
            bar.style.width = `${job.progress || 0}%`;
            track.append(bar);
            state.append(track);
        }
        if (job.error) { const detail = document.createElement("div"); detail.className="error"; detail.textContent=job.error; state.append(detail); }
        const output = document.createElement("td");
        if (job.state === "done") {
            const link = document.createElement("a");
            link.className = "download";
            link.href = `${api}/download/${encodeURIComponent(job.id)}`;
            link.textContent = job.output_name;
            link.addEventListener("click", event => event.stopPropagation());
            output.append(link);
            if (/\.glb$/i.test(job.output_name)) {
                const use = document.createElement('a');
                use.className = 'download';
                use.style.display = 'block';
                use.textContent = 'Open';
                use.href = '/Blockify/?job=' + encodeURIComponent(job.id) + '&name=' + encodeURIComponent(job.output_name);
                use.addEventListener('click', event => {
                    event.stopPropagation();
                    let native = false;
                    try { native = window.top.CINTERFORGE_DESKTOP_HOST === true; } catch (_) {}
                    if (!native) return;
                    event.preventDefault();
                    sessionStorage.setItem('cfconverter.selectedAsset.v1',JSON.stringify({provider:'Converter',id:job.id,title:job.output_name,converted:true}));
                    location.href = '/assets-library/asset?candidate=1';
                });
                output.append(use);
            }
        } else output.textContent = job.output_name || "—";
        row.append(source,preset,state,output);
        elements.rows.append(row);
    }
}
async function refresh() {
    try {
        const data = await request("/jobs");
        jobs = data.jobs;
        elements.engine.textContent = [data.ffmpeg ? "● FFmpeg" : "⚠ FFmpeg", data.imagemagick ? "● ImageMagick" : "⚠ ImageMagick", data.assimp ? "● Assimp" : "⚠ Assimp"].join("  ·  ");
        render();
    } catch (cause) { error(cause.message); }
}
/** Upload progress is a real byte count, independent of encoding progress. */
function uploadWithProgress(form, file, position, totalFiles) {
    return new Promise((resolve, reject) => {
        const transfer = new XMLHttpRequest();
        transfer.open("POST", `${api}/upload`);
        transfer.upload.addEventListener("progress", event => {
            const uploaded = (event.loaded / 1048576).toFixed(1);
            const total = event.lengthComputable ? ` / ${(event.total / 1048576).toFixed(1)} MiB (${Math.floor(100 * event.loaded / event.total)}%)` : " MiB";
            elements.message.textContent = `Uploading ${position}/${totalFiles}: ${file.name} — ${uploaded}${total}`;
        });
        transfer.addEventListener("load", () => {
            let result;
            try { result = JSON.parse(transfer.responseText); }
            catch (_) { reject(new Error(`Upload returned invalid JSON (HTTP ${transfer.status})`)); return; }
            if (transfer.status < 200 || transfer.status >= 300) {
                reject(new Error(result.error || `Upload HTTP ${transfer.status}`));
            } else resolve(result);
        });
        transfer.addEventListener("error", () => reject(new Error(`Network failure uploading ${file.name}`)));
        transfer.addEventListener("abort", () => reject(new Error(`Upload cancelled: ${file.name}`)));
        transfer.send(form);
    });
}
async function upload(files) {
    if (uploading || !files.length) return;
    uploading = true;
    error("");
    try {
        for (const [index, file] of files.entries()) {
            const form = new FormData();
            form.append("file", file, file.name);
            form.append("settings", JSON.stringify(settings()));
            const data = await uploadWithProgress(form, file, index + 1, files.length);
            selectedId = data.job.id;
            await refresh();
        }
        elements.message.textContent = `Uploaded ${files.length} file(s). Ready to convert.`;
    } catch (cause) { error(cause.message); }
    finally { uploading = false; elements.files.value = ""; }
}
elements.add.addEventListener("click", () => elements.files.click());
elements.drop.addEventListener("click", () => elements.files.click());
elements.files.addEventListener("change", () => upload([...elements.files.files]));
elements.drop.addEventListener("dragover", event => {event.preventDefault();elements.drop.classList.add("over");});
elements.drop.addEventListener("dragleave", () => elements.drop.classList.remove("over"));
elements.drop.addEventListener("drop", event => {event.preventDefault();elements.drop.classList.remove("over");upload([...event.dataTransfer.files]);});
async function action(path, body) {
    error("");
    try { await request(path,{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(body)});await refresh(); }
    catch (cause) { error(cause.message); }
}
elements.apply.addEventListener("click", () => {if(selectedId)action(`/settings/${selectedId}`,settings());else error("Select a queued file first.");});
elements.start.addEventListener("click", () => action("/start",{}));
elements.stop.addEventListener("click", () => selectedId && action(`/cancel/${selectedId}`,{}));
elements.remove.addEventListener("click", () => selectedId && action(`/remove/${selectedId}`,{}).then(() => {selectedId=null;}));
refresh();setInterval(refresh,1000);
