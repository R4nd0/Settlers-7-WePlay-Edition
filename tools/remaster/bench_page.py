"""Local comparison page of the evidence bench: one HTML file beside its images folder."""
import html
import json

LABELS = {
    'flicker_pct': 'Flickering pixels, still view', 'flicker_1hz_pct': 'Flickering at least once a second',
    'live_flicker_pct': 'Brightness reversals, game running', 'still_frame_ms': 'Frame time, still', 'still_gpu_ms': 'GPU time, still', 'still_cpu_ms': 'CPU time, still', 'move_frame_ms': 'Frame time, moving',
    'move_frame_p95_ms': 'Frame time p95, moving', 'move_gpu_ms': 'GPU time, moving', 'move_cpu_ms': 'CPU time, moving', 'still_fsr_rejected': 'Frames without FSR, still',
    'move_fsr_rejected': 'Frames without FSR, moving', 'sharpness': 'Fine detail, still',
    'average_diff': 'Difference of 2 s averages to A, still', 'still_diff_mean': 'Mean difference to A, still', 'still_diff_changed_pct': 'Changed pixels, still', 'still_dissimilarity': 'Structure change, still',
    'path_diff_mean': 'Mean difference to A, moving', 'path_diff_changed_pct': 'Changed pixels, moving', 'path_dissimilarity': 'Structure change, moving'}

TEMPLATE = r'''<!DOCTYPE html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Remaster bench: @TITLE@</title>
<style>
body{margin:0;background:#17191c;color:#dfe3e6;font:15px/1.45 "Segoe UI",sans-serif}
main,header{padding:14px 22px;max-width:1960px;margin:auto}
h1{font-size:20px;margin:0 0 4px}p{margin:4px 0;color:#a9b1b7}
b.pass,b.better{color:#6fcf97}b.fail,b.worse{color:#ff8a75}b.changed{color:#e9c46a}b.same{color:#8b949a;font-weight:400}
nav{display:flex;flex-wrap:wrap;gap:6px;margin:10px 0}
button{background:#262a2e;color:inherit;border:1px solid #3a4046;border-radius:4px;padding:6px 12px;font:inherit;cursor:pointer}
button[aria-pressed=true]{background:#dfe3e6;color:#17191c}button:focus-visible,input:focus-visible{outline:2px solid #7fb7ff}
.gap{width:18px}
#stage{position:relative;overflow:auto;max-height:82vh;background:#000}
#stage img{display:block;width:100%}#stage.full img{width:1920px;max-width:none}
#stage.pair{display:grid;grid-template-columns:1fr 1fr;gap:4px}#stage.full.pair{grid-template-columns:1920px 1920px}
#slide{position:relative;width:100%}.full #slide{width:1920px}
#slide img+img{position:absolute;inset:0;clip-path:inset(0 0 0 var(--cut,50%))}
#slide i{position:absolute;top:0;bottom:0;left:var(--cut,50%);width:2px;margin-left:-1px;background:#fff;pointer-events:none}
#range{width:100%;margin:6px 0}
table{border-collapse:collapse;margin:12px 0;font-variant-numeric:tabular-nums}
th,td{padding:4px 12px;text-align:right;border-bottom:1px solid #2d3236}th:first-child,td:first-child{text-align:left}th{color:#a9b1b7;font-weight:600}
</style>
<header><h1>@TITLE@</h1><p id="gate"></p><p id="info"></p></header>
<main>
<nav id="scenes" aria-label="Scene"></nav>
<nav><span id="views" style="display:contents"></span><span class="gap"></span><span id="modes" style="display:contents"></span><span class="gap"></span><button id="zoom">Pixel size 1:1</button></nav>
<input id="range" type="range" min="0" max="100" value="50" aria-label="Slider position: left A, right B">
<div id="stage"></div><p id="caption"></p>
<table id="figures"></table><details><summary>GPU by process, host timers</summary><table id="detail"></table></details>
</main>
<script>
const data=@DATA@,labels=@LABELS@;
const names=Object.keys(data.scenes),$=id=>document.getElementById(id);
const again=data.scenes[names[0]].measures.sharpness.repeat!=null;
const state={scene:names[0],view:'still',mode:'slider',full:false,cut:50};
const views={still:'Still',path1:'Moving 1',path2:'Moving 2',flicker:'Flicker map'};
const modes={slider:'Slider',pair:'Side by side',diff:'Difference A/B',...(data.scenes[names[0]].measures.sharpness.repeat==null?{}:{noise:'Difference A/A'})};
const number=v=>v==null?'–':Math.abs(v)>=100?v.toFixed(0):Math.abs(v)>=1?v.toFixed(2):v.toFixed(3);
function el(tag,text,name){const e=document.createElement(tag);if(text!==undefined)e.textContent=text;if(name)e.className=name;return e}
function buttons(id,entries,key){$(id).replaceChildren(...Object.entries(entries).map(([value,text])=>{const b=el('button',text);b.setAttribute('aria-pressed',state[key]===value);b.onclick=()=>{state[key]=value;draw()};return b}))}
function image(path,alt){const e=new Image();e.src=path+'.png';e.alt=alt;return e}
function row(cells,tag='td'){const r=el('tr');cells.forEach(c=>{const d=el(tag);d.append(c);r.append(d)});return r}
function draw(){
  const scene=data.scenes[state.scene],flicker=state.view==='flicker';
  buttons('scenes',Object.fromEntries(names.map(n=>[n,data.scenes[n].title])),'scene');buttons('views',views,'view');
  if(flicker&&state.mode!=='slider')state.mode='pair';
  buttons('modes',flicker?{slider:modes.slider,pair:modes.pair}:modes,'mode');
  $('zoom').setAttribute('aria-pressed',state.full);$('range').hidden=state.mode!=='slider';
  const base=flicker?scene.flicker:scene.views[state.view],a=image(base+'-a','A'),b=image(base+'-b','B'),stage=$('stage');
  stage.className=(state.full?'full ':'')+(state.mode==='pair'?'pair':'');
  if(state.mode==='slider'){const s=el('div');s.id='slide';s.style.setProperty('--cut',state.cut+'%');s.append(a,b,el('i'));s.onpointermove=e=>{if(e.buttons){const r=s.getBoundingClientRect();cut(100*(e.clientX-r.left)/r.width)}};s.onpointerdown=s.onpointermove;s.ondragstart=()=>false;stage.replaceChildren(s)}
  else if(state.mode==='pair')stage.replaceChildren(a,b);
  else stage.replaceChildren(image(base+'-'+state.mode,modes[state.mode]));
  $('caption').textContent=flicker?'Brighter = more brightness reversals of 3 grey levels or more in two seconds.':state.mode==='diff'?'Absolute difference of A and B, 8 times amplified.':state.mode==='noise'?'Absolute difference of the two identical A runs, 8 times amplified: what the bench cannot tell apart.':'Left: A. Right: B.';
  $('figures').replaceChildren(row(['Measure','A',...again?['A again']:[],'B','B − A','Stored noise','Limit','Verdict'],'th'),...Object.entries(scene.measures).map(([key,m])=>row([labels[key]+' ('+m.unit+')',number(m.a),...again?[number(m.repeat)]:[],number(m.b),number(m.delta),number(m.noise),number(m.limit),el('b',m.verdict,m.verdict)])));
  const lines={};for(const [role,states] of Object.entries(scene.detail))for(const [s,d] of Object.entries(states)){const put=(k,v)=>((lines[s+': '+k]??={})[role]=v);for(const [u,m] of [['GPU',d.gpu_ms],['CPU',d.cpu_ms]])for(const [p,v] of Object.entries(m))put(u+' '+p+' ms',v);put('CPU cores busy with other programs',d.other_cpu);put('GPU busy with other programs',d.other_gpu);put('longest frame ms',d.longest_frame_ms??undefined);put('displayed fps',d.display_fps);put('display time scatter ms',d.display_sd_ms);for(const [k,v] of Object.entries(d.host.timers??{}))put(k,v)}
  $('detail').replaceChildren(row(['Per game frame','A',...again?['A again']:[],'B'],'th'),...Object.entries(lines).map(([k,v])=>row([k,number(v.a),...again?[number(v.repeat)]:[],number(v.b)])));
}
function cut(v){state.cut=Math.max(0,Math.min(100,v));$('range').value=state.cut;$('slide')?.style.setProperty('--cut',state.cut+'%')}
$('range').oninput=e=>cut(+e.target.value);$('zoom').onclick=()=>{state.full=!state.full;draw()};
$('gate').append(el('b',data.gate.passed?'Passed':'Not passed',data.gate.passed?'pass':'fail'),data.gate.failed.length?' – '+data.gate.failed.join('; '):' – no figure worse than the noise of identical runs; judge the look on the images'+(data.gate.expect==='same'?', no image changed.':'.'));
$('info').textContent=`A: ${data.a.name} | B: ${data.b.name} | ${data.gate.detected.length} differences above noise | ${data.size.join('×')} | ${data.phases.lease??'–'} s of machine time`+(data.gate.close.length?` | Close to the limit, repeat advised: ${data.gate.close.join(', ')}`:'')+(data.disturbed.length?` | Timing disturbed by other programs: ${data.disturbed.join(', ')}`:'');
draw();
</script></html>
'''


def embed(value):
    """JSON that cannot end its script element."""
    return json.dumps(value).replace('<', '\\u003c')


def render(result):
    title = html.escape(f'{result["a"]["name"]} / {result["b"]["name"]}')
    return TEMPLATE.replace('@TITLE@', title).replace('@LABELS@', embed(LABELS)).replace('@DATA@', embed(result))
