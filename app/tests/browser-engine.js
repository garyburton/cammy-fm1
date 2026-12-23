// The browser app's engine, verbatim from Camerons Sequencer.html. Config via argv[2] (JSON).
const fs = require('fs');
const cfg = JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
const PERIODS=[64,48,32,24,16,12,8,6,4,3,2];
const GROUND=36;
const state={lfos:cfg.lfos,scale:cfg.scale,bpm:cfg.bpm,poly:cfg.poly,range:cfg.range,env:{a:0,r:7}};
const SUB=16;
const freeHz=v=>.05*240**(v/30);
let anchor={tick:0,sec:0};
const secondsAt=tick=>anchor.sec+(tick-anchor.tick)*15/state.bpm/SUB;
function lfoValue(l,tick){
  if(l.sync){const p=PERIODS[l.rate];return Math.floor(tick/SUB)%p>=Math.ceil(p/2)?l.amount:0}
  return (secondsAt(tick)*freeHz(l.hz))%1>=.5?l.amount:0;
}
let transpose=0;
function quantise(v){
  for(let d=0;d<12;d++)for(const n of[v-d,v+d])if(state.scale.includes(n%12))return n;
  return v;
}
function layersAt(tick){
  let sum=0;
  return [0,...state.lfos.map((l,i)=>sum+=lfoValue(l,tick))]
    .map(v=>quantise(GROUND+Math.round(v*state.range/4))+transpose);
}
const pick=l=>state.poly?[...new Set(l)]:[l[l.length-1]];
let held=[], events=[];
for(let step=0; step<400; step++){
  let layers=layersAt(step), notes=pick(layers);
  notes.filter(n=>!held.includes(n)).forEach(n=>events.push([step,n]));
  held=notes;
}
console.log(JSON.stringify(events));