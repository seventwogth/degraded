let active=document.querySelector("nav").dataset.initial, ctx, running=false, origin=0, position=0, frame;
function select(id) {
    active=id;
    for (const button of buttons) button.setAttribute("aria-pressed",button.dataset.id===id);
    show(id);
    get("download").download=id+".wav";
    get("download").href="data:audio/wav;base64,"+tracks[id].wav;
    for(const [key,t] of Object.entries(tracks))
        if(t.gain) t.gain.gain.setTargetAtTime(key===id?1:0,ctx.currentTime,.006);
}
buttons.forEach(b=>b.onclick=()=>select(b.dataset.id));
select(active);

// Start all six loops at the same sample. Only their gains change on selection.
async function prepare() {
    ctx=new AudioContext();
    await ctx.resume();
    await Promise.all(Object.values(tracks).map(async t=>{
        const data=Uint8Array.from(atob(t.wav),c=>c.charCodeAt(0));
        t.buffer=await ctx.decodeAudioData(data.buffer);
        t.gain=ctx.createGain();
        t.gain.connect(ctx.destination);
    }));
}
function start() {
    const when=ctx.currentTime+.02;
    origin=when-position;
    for (const [id,t] of Object.entries(tracks)) {
        t.gain.gain.cancelScheduledValues(ctx.currentTime);
        t.gain.gain.value=id===active?1:0;
        t.source=ctx.createBufferSource();
        t.source.loop=true;
        t.source.buffer=t.buffer;
        t.source.connect(t.gain);
        t.source.start(when,position);
    }
    running=true;
    get("play").textContent="Пауза";
    frame=requestAnimationFrame(update);
}
function pause() {
    cancelAnimationFrame(frame);
    running=false;
    for(const t of Object.values(tracks)) t.source.stop();
    get("play").textContent="Слушать";
}
function update() {
    if(!running) return;
    position=Math.max(0,ctx.currentTime-origin)%10;
    get("seek").value=position;
    clock();
    frame=requestAnimationFrame(update);
}
function clock() {get("clock").textContent=position.toFixed(1).replace(".",",")+" / 10 с"}
get("play").onclick=async()=>{
    if (running) {pause(); return}
    get("play").disabled=true;
    try {
        if (!ctx) await prepare();
        start();
    } catch(error) {
        get("hint").textContent="Браузер не смог начать воспроизведение. Можно скачать WAV выбранного варианта.";
        console.error(error);
    } finally {get("play").disabled=false}
};
get("seek").oninput=()=>{
    const resume=running;
    if (resume) pause();
    position=Number(get("seek").value);
    clock();
    if (resume) start();
};
