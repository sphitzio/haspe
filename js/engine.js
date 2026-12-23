/* Eight serial stages. Pitch IDs 1..13 span C to high C. Zero is accepted only for legacy data. */
const Haspe = (() => {
  'use strict';
  const notes = ['—','C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'];
  const divisions = {'1/4':24,'1/8':12,'1/8T':8,'1/16':6,'1/16T':4,'1/32':3,'1/32T':2,'1/64':1.5};
  const rates=Object.keys(divisions);
  // Keep the original eight global IDs. Stage IDs match the wire and
  // bank. The dial is sorted by duration, the pads by note family.
  const rateIds=["1/4","1/8","1/8T","1/16","1/16T","1/32","1/32T","1/64","1/2","1/2.","1/2T","1/2Q","1/4.","1/4T","1/4Q","1/8.","1/8Q","1/16.","1/16Q","1/32.","1/32Q","1/64.","1/64T","1/64Q","1/1","1/1.","1/1T","1/1Q","2/1","2/1.","2/1T","2/1Q"];
  const stageTicks=Object.fromEntries(rateIds.map((name,i)=>[name,[24,12,8,6,4,3,2,1.5,48,72,32,38.4,36,16,19.2,18,9.6,9,4.8,4.5,2.4,2.25,1,1.2,96,144,64,76.8,192,288,128,153.6][i]]));
  const rateKeys=[9,10,11,12,1,13,14,15,2,16,3,17,4,18,5,19,6,20,7,21,8,22,23,24,25,26,27,28,29,30,31,32].map(id=>rateIds[id-1]);
  const dialRates=[30,29,32,26,31,25,28,10,27,9,12,13,11,1,15,16,14,2,17,18,3,4,19,20,5,6,21,22,7,8,24,23].map(id=>rateIds[id-1]);
  const divisionAt=(s,i)=>s.steps[i].division??s.division;
  const clamp = (v,lo,hi) => Math.min(hi,Math.max(lo,v));
  const layers=['Octave random','Velocity random','Gate random','Note probability','Ratchet probability','Repeat probability','Chord','Scale','Scale root','Strum','Humanize','Velocity curve','Gate curve'];
  const chordNames=['Off','5th','Oct','Maj','Min','Sus2','Sus4','Maj7','Min7'];
  const scaleNames=['Off','Major','Minor','Dorian','Phrygian','Mixolydian','Harm. minor','Maj. pent.','Min. pent.'];
  const chords=[[],[7],[12],[4,7],[3,7],[2,7],[5,7],[4,7,11],[3,7,10]];
  const scales=[0xfff,0xab5,0x5ad,0x6ad,0x5ab,0x6b5,0x9ad,0x295,0x4a9];
  const settings=[0,0,0,100,100,100,0,0,0,100,0,100,100];
  const limits=[100,100,100,100,100,100,8,8,11,200,100,200,200];
  const rootNames=notes.slice(1);
  function curve(x,max,amount){
    return clamp(x+Math.trunc(x*(max-x)*(amount-100)/(100*max)),1,max);
  }
  function setLayer(t,k,value){
    const a=Object.assign([...settings],t.layers);a[k]=value;
    if(!a.slice(8).some((v,j)=>v!==settings[8+j]))a.length=8;
    if(a.some((v,j)=>v!==settings[j]))t.layers=a;else delete t.layers;
  }
  const layerValue=(t,k)=>t.layers?.[k]??settings[k];
  function pitch(step,octave){
    if(!step.note)return -1;
    const n=12*((step.octave??octave)+1)+step.note-1;
    const degree=(n+12-layerValue(step,8))%12,mask=scales[layerValue(step,7)];
    for(let d=0;d<=2;d++){
      if(mask&(1<<((degree+12-d)%12)))return n-d;
      if(mask&(1<<((degree+d)%12)))return n+d;
    }
    return n;
  }
  function label(step,octave){
    const oct=step.octave??octave;
    return step.note===13?'C'+(oct+1):notes[step.note]+(step.note?oct:'');
  }
  // Preserve the timing of old silent stages without leaving a non-pitch on the fader.
  function normalizePitch(t){
    if(t.note===0){t.note=1;t.mute=true}
    return t;
  }
  function step(note=0,pulses=1,mode='repeat',mute=false,ratchet=1) {
    return normalizePitch({note,pulses,mode,mute,ratchet});
  }
  // Random has its own rhythm templates, independent of factory performances.
  const rhythms=[[3,1,-2,2,1,-3,2,2],[1,2,-3,1,1,-2,1,1],
                 [-3,2,3,-2,1,-2,1,2],[3,1,1,-2,1,2,1,-2]];
  const examples=[
    ['Night Out in Lisbon', [1,6,8,3,1,6,11,2], [1,2,2,4,2,1,1,2], 'rohrhrrh'],
    ['Variation I', [10,5,8,5,10,8,9,1], [2,1,2,2,2,3,1,1], 'rrrrrhrr'],
    ['Variation II', [5,10,10,8,10,8,9,1], [1,2,2,3,2,3,1,1], 'rhrhrhrr'],
    ['Variation III', [5,10,10,8,10,8,9,1], [2,2,2,2,2,3,1,1], 'rrrhrhrr']
  ];
  function pattern(index=0){
    const [name,notes,pulses,modes]=examples[index],lisbon=index===0;
    const gates=lisbon?[76,64,65,76,0,73,75,78]:[71,75,80,79,78,80,73,77];
    const velocities=lisbon?[94,80,89,80,100,84,81,81]:[99,81,80,86,100,89,80,82];
    const steps=notes.map((note,i)=>{
      const t=step(note,pulses[i],({r:'repeat',o:'once',h:'hold'})[modes[i]]);
      if(gates[i])t.gate=gates[i];
      t.velocity=velocities[i];
      if(lisbon){
        if(i===2)t.octave=4;
        if(i!==4){setLayer(t,6,2);setLayer(t,7,4)}
      }else{
        if(i===(index===3?1:0))t.ratchet=2;
        if(i===0||i===2||(index===3&&i===1))t.division='1/8';
        if(i===1)t.octave=[0,4,2,3][index];
        if(i===2)t.octave=1;
        if(i===3)t.octave=2;
        if(i===2)setLayer(t,3,99);
        setLayer(t,6,i===0?2:i===1?0:4);
        setLayer(t,8,10);
        if(i===0)setLayer(t,9,106);
        if(i<4)setLayer(t,10,[89,52,82,85][i]);
      }
      return t;
    });
    return {name,direction:'forward',steps,bpm:135,octave:lisbon?2:3,seed:lisbon?225:211,
      division:rates[[2,0,0,4][index]],loop:{mode:'skip',start:lisbon?1:0,end:lisbon?0:3}};
  }
  // Baseline for legacy session migration and new editing buffers.
  function defaults(){
    const steps=[1,8,11,4,3,1,6,3].map((note,i)=>{
      const n=rhythms[0][i];
      return step(note,Math.abs(n),n<0?'hold':'repeat');
    });
    return {name:'Undertow',direction:'forward',steps,octave:4,bpm:135,division:'1/16',seed:185};
  }
  // The two halves share a tonic and a response. Use a minor pentatonic
  // pitch pool for free pitch, without turning on scale quantization.
  function generate(seed,source=step(),only=-1){
    let v=Math.imul(seed,0x9e3779b9)>>>0;
    const draw=n=>{v=(Math.imul(v,1664525)+1013904223)>>>0;return Math.floor(v*n/4294967296)};
    const chord=layerValue(source,6),scale=layerValue(source,7),root=layerValue(source,8);
    const pool=[];
    for(let k=0;k<12;k++)if(scales[scale||8]&(1<<k))pool.push(1+(root+k)%12);
    const rhythm=rhythms[draw(4)],rotation=draw(8),accent=draw(12);
    const reply=1+draw(pool.length-1);
    let previous=0;
    return Array.from({length:8},(_,i)=>{
      const j=(i+rotation)%8,pulses=Math.abs(rhythm[j]),held=rhythm[j]<0;
      const degree=only>=0?draw(pool.length):i%4===0?0:i%4===1?reply:
        1+(reply+draw(pool.length-2))%(pool.length-1);
      let n=pool[degree];
      if(only<0&&n===previous)n=pool[reply];
      if(i===only&&n===source.note)n=pool[(degree+1)%pool.length];
      previous=n;
      const t=step(n,pulses,held?'hold':'repeat',false,i===accent&&pulses===1?2:1);
      t.gate=64+draw(18);
      t.velocity=(i%4?80:94)+draw(10);
      if(chord||scale||root){
        setLayer(t,6,chord);setLayer(t,7,scale);setLayer(t,8,root);
      }
      return t;
    });
  }
  function rollStage(s,i){
    const old=normalizePitch(s.steps[i]);
    const seed=s.seed^Math.imul(i+1,0x9e3779b9)^Math.imul(old.note+14*old.pulses,0x85ebca6b);
    const next=generate(seed,old,i)[i];
    if(s.steps.some((t,j)=>i!==j&&t.ratchet>1))next.ratchet=1;
    s.steps[i]=next;
  }
  function deepRoll(s,i){
    clearSkips(s,i);
    if(i!==undefined)return rollStage(s,i);
    s.seed=(s.seed+1)>>>0;
    s.steps=generate(s.seed,s.steps[0]);
  }
  function restore(raw){
    const s=JSON.parse(raw);
    const int=(v,a,b)=>Number.isInteger(v)&&v>=a&&v<=b;
    if(!s||!Array.isArray(s.steps)||s.steps.length!==8||!int(s.octave,0,7)||!int(s.bpm,30,300)||
      !int(s.seed,0,4294967295)||!rates.includes(s.division)||typeof s.name!=='string'||
      !s.steps.every(t=>t&&int(t.note,0,13)&&int(t.pulses,0,8)&&typeof t.mute==='boolean'&&
        ['repeat','hold','once'].includes(t.mode))) throw Error('Invalid pattern');
    if(s.loop!==undefined){
      const l=s.loop;
      if(!l||!int(l.start,0,7)||!int(l.end,0,7)||l.start===l.end||
         !['mute','skip'].includes(l.mode))throw Error('Invalid loop');
    }
    if(s.direction===undefined)s.direction='forward';
    if(!['forward','reverse','pendulum','shuffle','random','walk'].includes(s.direction))throw Error('Invalid direction');
    for(const t of s.steps){
      if(t.layers!==undefined&&(!Array.isArray(t.layers)||![8,13].includes(t.layers.length)||
         !t.layers.every((n,k)=>int(n,0,limits[k]))))throw Error('Invalid stage layers');
      normalizePitch(t);
      if(t.ratchet===undefined)t.ratchet=1;
      if(t.gate!==undefined&&!int(t.gate,1,100))throw Error('Invalid stage gate');
      if(t.velocity!==undefined&&!int(t.velocity,1,127))throw Error('Invalid stage velocity');
      if(t.division!==undefined&&!rateIds.includes(t.division))throw Error('Invalid stage division');
      if(t.octave!==undefined&&!int(t.octave,0,7))throw Error('Invalid stage octave');
      if(!int(t.ratchet,1,8)||(t.ratchet!==1&&t.mode!=='repeat'))throw Error('Invalid ratchet');
    }
    return s;
  }
  const unpredictable=s=>s.direction==='random'||s.direction==='walk';
  // A range masks the stored steps. Crossing 8 wraps back to 1.
  function outside(s,i){
    const l=s.loop;
    return !!l&&(i-l.start+8)%8>(l.end-l.start+8)%8;
  }
  // Live skips belong to the performance. Saves, copies and exports only see the score.
  const liveMasks=new WeakMap();
  const liveSkipped=(s,i)=>!!(liveMasks.get(s)&(1<<i));
  const clearSkips=(s,i)=>i===undefined?liveMasks.delete(s):liveMasks.set(s,liveMasks.get(s)&~(1<<i));
  function toggleSkip(s,i,c){
    const free=unpredictable(s);
    const before=c&&!free?order(s):[];
    liveMasks.set(s,liveMasks.get(s)^(1<<i));
    if(c&&free){
      c.index=0;
      if(c.stage===i)c.sub=0;
    }else if(before.length){
      let pos=c.index<before.length?c.index:0;
      const returning=s.direction==='pendulum'&&pos>before.length/2;
      if(skipped(s,before[pos])){pos=(pos+1)%before.length;c.sub=0}
      const after=order(s),next=before[pos];
      c.index=Math.max(0,returning?after.lastIndexOf(next):after.indexOf(next));
    }
    return liveSkipped(s,i);
  }
  const skipped=(s,i)=>liveSkipped(s,i)||!s.steps[i].pulses||(s.loop?.mode==='skip'&&outside(s,i));
  const muted=(s,i)=>s.steps[i].mute||(s.loop?.mode==='mute'&&outside(s,i));
  function enabled(s){
    const start=s.loop?.mode==='skip'?s.loop.start:0,list=[];
    for(let n=0;n<8;n++){
      const i=(start+n)%8;
      if(!skipped(s,i))list.push(i);
    }
    return list;
  }
  function choose(s,c,list){
    const last=c.stage;
    c.seed=(Math.imul(c.seed??s.seed,1664525)+1013904223)>>>0;
    if(s.direction==='random')return list[Math.floor(c.seed*list.length/4294967296)];
    if(!list.includes(last))return list[0];
    const delta=c.seed<2147483648?-1:1;
    for(let n=1;n<=8;n++){
      const i=(last+n*delta+8)%8;
      if(list.includes(i))return i;
    }
  }
  function order(s){
    const list=enabled(s);
    if(!list.length)return list;
    if(unpredictable(s)){
      // File export is the first eight visits. Live playback keeps walking.
      const c={};
      return Array.from({length:8},()=>c.stage=choose(s,c,list));
    }
    if(s.direction==='reverse')return list.reverse();
    if(s.direction==='pendulum')return list.concat(list.slice(1,-1).reverse());
    if(s.direction==='shuffle'){
      let seed=s.seed>>>0;
      for(let end=list.length-1;end>0;end--){
        seed=(Math.imul(seed,1664525)+1013904223)>>>0;
        const j=Math.floor(seed*(end+1)/4294967296);
        [list[j],list[end]]=[list[end],list[j]];
      }
    }
    return list;
  }
  const total=s=>order(s).reduce((sum,i)=>sum+s.steps[i].pulses,0);
  const duration=(s,i)=>60*stageTicks[i===undefined?s.division:divisionAt(s,i)]/(24*s.bpm);
  // Auto uses 85% of a hit up to 50 ms.
  const gateTime=(spacing,percent)=>percent===undefined?Math.min(.05,spacing*.85):spacing*percent/100;
  // Sample the musical clock rather than accumulating rounded timer delays.
  const hitLit=(elapsed,pulse,rate)=>((elapsed*rate/pulse+1e-8)%1)<.5;
  // Truncate here to preserve the original 7-bit CC thresholds.
  function cc(i,value){
    if(i>=1&&i<=8)return [i-1,'pulses',1+Math.floor(value*7/127)];
    if(i>=9&&i<=16)return [i-9,'note',Math.max(1,Math.floor(value*12/127))];
    return null;
  }
  // Same fixed draw schedule as Haspe. Avoid changing the cursor's path fields.
  const streams=new WeakMap();
  function variation(s,c,sub,t){
    let r=streams.get(c);
    if(!r){r={seed:s.seed^0x48535032};streams.set(c,r)}
    const a=[];
    for(let i=0;i<6;i++){
      r.seed=(Math.imul(r.seed,1664525)+1013904223)>>>0;
      a.push(Math.floor(r.seed*100/4294967296));
    }
    if(!sub){
      r.omit=a[3]>=layerValue(t,3);
      r.oct=a[0]<layerValue(t,0)?(a[0]&1?12:-12):0;
    }
    return {...r,a};
  }
  function cursor(){return {index:0,sub:0}}
  function ratchetPass(seed,hit,chance){
    if(!hit||chance===100)return true;
    let x=seed^0x52415443;
    for(let j=0;j<hit;j++)x=(Math.imul(x,1664525)+1013904223)>>>0;
    return Math.floor(x*100/4294967296)<chance;
  }
  function advance(s,c,jump=null){
    const free=unpredictable(s),path=free?enabled(s):order(s);
    if(!path.length){c.index=c.sub=0;delete c.stage;return null}
    if(c.index>=path.length){c.index=0;c.sub=0}
    function next(){c.index=(c.index+1)%path.length;c.sub=0}
    if(path.includes(jump)){
      const returning=s.direction==='pendulum'&&c.index>path.length/2;
      c.index=returning?path.lastIndexOf(jump):path.indexOf(jump);
      c.sub=0;
      if(free)c.stage=jump;
    }else if(free){
      if(c.sub&&(!path.includes(c.stage)||c.sub>=s.steps[c.stage].pulses))next();
      if(!c.sub)c.stage=choose(s,c,path);
    }else if(c.sub>=s.steps[path[c.index]].pulses)next();
    const stage=free?c.stage:path[c.index], sub=c.sub,t=s.steps[stage],n=pitch(t,s.octave);
    const {a,oct,omit,seed}=variation(s,c,sub,t);
    const rest=muted(s,stage)||n<0||omit||(sub&&t.mode==='repeat'&&a[5]>=layerValue(t,5));
    const attack=!rest&&(sub===0||t.mode==='repeat');
    const result={stage,sub,note:rest?-1:n,attack,hold:!rest&&t.mode==='hold',len:t.pulses,ratchet:t.ratchet};
    if(t.gate!==undefined)result.gate=t.gate;
    if(t.velocity!==undefined)result.velocity=t.velocity;
    if(!rest&&n+oct>0&&n+oct<=115)result.note=n+oct;
    if(t.ratchet>1)result.hitSeed=seed;
    if(t.layers){
      const v=t.layers;
      if(v[11]!==undefined&&v[11]!==100)result.velocity=curve(t.velocity??100,127,v[11]);
      if(v[6])result.chord=v[6];
      if(v[1])result.velocity=clamp((result.velocity??100)+Math.trunc((2*a[1]-99)*v[1]/100),1,127);
      if(v[2]||layerValue(t,12)!==100){
        const spacing=Math.floor(duration(s,stage)*1e6/result.ratchet);
        const base=t.gate??Math.min(85,Math.floor(5000000/spacing));
        result.gate=clamp(curve(base,100,layerValue(t,12))+Math.trunc((2*a[2]-99)*v[2]/100),1,100);
      }
    }
    if(t.layers?.length===13){
      const amount=layerValue(t,10);
      if(amount){
        let x=seed^0x5354524d;
        const draw=n=>Math.floor(((x=(Math.imul(x,1664525)+1013904223)>>>0)*n)/4294967296);
        result.delay=draw(181)*amount;
        result.velocity=clamp((result.velocity??100)+Math.trunc((draw(21)-10)*amount/100),1,127);
      }
      if(t.layers[9]!==100)result.strum=t.layers[9]-100;
    }
    if(++c.sub>=t.pulses)next();
    return result;
  }
  // [pitch, attack, release] in seconds, relative to one hit. Gate controls
  // each tone's length. The hit interval sets the roll, even with Auto gate.
  function voicing(n,chord=0,strum=0,human=0,spacing=0,gate=spacing){
    const notes=[0,...chords[chord]].map(d=>n+d);
    if(strum<0)notes.reverse();
    // Remove binary rounding noise before truncating to the mixer's microseconds.
    const span=Math.floor(spacing*1e6+1e-7), length=Math.floor(gate*1e6+1e-7);
    const delay=length<6000?0:Math.min(human,Math.floor(length/4));
    const gap=span<6000||notes.length===1?0:
      Math.floor((span-delay)*Math.abs(strum)/(100*notes.length));
    const limit=span-Math.min(1000,Math.floor(span/16));
    return notes.map((note,j)=>[note,(delay+j*gap)/1e6,
      gap?Math.min(length+j*gap,limit)/1e6:gate]);
  }
  function rotate(s,amount){
    const notes=s.steps.map(t=>t.note);
    s.steps.forEach((t,i)=>{t.note=notes[(i-amount+8)%8]});
  }
  // 2 full, 1 half, 0 dark. Keep the original CC thresholds.
  function indicators(kind,value){
    const row=Array(8).fill(0);
    if(kind==='division'){const pos=rateKeys.indexOf(value);row[pos>>2]=[2,1,.5,.25][pos%4];return row}
    if(kind==='octave'){row[value]=2;return row}
    if(kind==='pulses'||kind==='ratchet')return row.fill(2,0,value);
    if(!value)return row;
    const keys=[1,3,5,6,8,10,12,13];
    const i=keys.findLastIndex(n=>n<=value);
    row[i]=keys[i]===value?2:1;
    return row;
  }
  const fader=(i,value)=>[i,'note',1+Math.round(value*12/127)];
  function mapButton(n){
    if(n>=17&&n<=48) return ['mute','hold','repeat','audition'][Math.floor((n-17)/8)];
    return ['play','stop','restart','prev','next','octDown','octUp','faster','slower','random','reset'][n-49];
  }
  // In Better SMC's factory page 1 faders send CC20..27 and encoders CC102..109.
  function input(profile,status,data,value){
    const kind=status&240;
    let ccnum=data;
    if(profile==='stock'){
      const ch=status&15;
      if(kind===224&&ch<8)return fader(ch,value);
      if(kind===176&&ch===0&&data>=16&&data<24&&(value&63))
        return [data-16,'relative',(value&64?-1:1)*(value&63)];
      if(kind!==144||!value||ch!==0)return null;
      if(data<32)return [data%8,['repeat','hold','mute','audition'][Math.floor(data/8)]];
      const button={91:'prev',92:'next',93:'stop',94:'play',95:'restart'}[data];
      return button?[0,button]:null;
    }
    if(profile==='extended'&&kind===176){
      if(data>=1&&data<=8)return [data-1,'pulses',Math.round(value*8/127)];
      if(data>=9&&data<=16)return fader(data-9,value);
    }
    if(profile==='better'){
      if(kind===176){
        if(data>=20&&data<=27) return fader(data-20,value);
        else if(data>=102&&data<=109)return [data-102,'pulses',Math.round(value*8/127)];
        else return null;
      }else if(kind===144&&value>0&&data>=48&&data<=90){
        ccnum=data>=80?data-80+49:41-Math.floor((data-48)/8)*8+(data%8);
        value=127;
      }else return null;
    }else if(kind!==176)return null;
    if(ccnum>=1&&ccnum<=16)return cc(ccnum,value);
    const action=mapButton(ccnum);
    return action&&value>=64 ? [(ccnum-17)%8,action] : null;
  }
  return {ratchetPass,rateIds,stageTicks,rateKeys,dialRates,deepRoll,layers,settings,limits,rootNames,setLayer,curve,voicing,chords,chordNames,scaleNames,layerValue,pitch,label,divisions,rates,divisionAt,clamp,step,pattern,examples,defaults,generate,restore,total,duration,
          outside,skipped,liveSkipped,toggleSkip,clearSkips,muted,enabled,order,unpredictable,rollStage,rotate,indicators,gateTime,hitLit,cc,cursor,advance,input};
})();
