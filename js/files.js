// Only musical state crosses the file boundary. MIDI routing remains local.
const HaspeFiles=(()=>{
  const T=Haspe;
  function clean(state){
    const {name,steps,octave,bpm,division,seed,direction,loop}=T.restore(JSON.stringify(state));
    if(!name.trim()||name.length>28||/[\x00-\x1f]/.test(name)||typeof division!=='string')
      throw Error('Invalid Haspe pattern');
    return {name,direction,steps:steps.map(({note,pulses,mode,mute,ratchet,division,octave,gate,velocity,layers})=>{
      const t=T.step(note,pulses,mode,mute,ratchet);
      if(division!==undefined)t.division=division;
      if(octave!==undefined)t.octave=octave;
      if(layers?.some((v,k)=>v!==T.settings[k]))
        t.layers=layers.slice(0,layers.some((v,k)=>k>=8&&v!==T.settings[k])?13:8);
      if(gate!==undefined)t.gate=gate;
      if(velocity!==undefined)t.velocity=velocity;
      return t;
    }),octave,bpm,division,seed,...(loop?{loop:{mode:loop.mode,start:loop.start,end:loop.end}}:{})};
  }
  function requiresV4(pattern){
    return T.unpredictable(pattern)||T.divisions[pattern.division]<3||
      pattern.steps.some(s=>s.pulses===0||s.ratchet>4||Object.hasOwn(s,'division')||Object.hasOwn(s,'octave'));
  }
  const requiresV5=p=>p.steps.some(t=>Object.hasOwn(t,'gate')||Object.hasOwn(t,'velocity'));
  function encode(state){
    const pattern=clean(state);
    // Earlier readers support 1–7 globally and 0–7 on individual stages.
    if(pattern.octave===0)return JSON.stringify({format:'HASPE9',pattern});
    if(pattern.steps.some(t=>t.layers?.length===13||(t.division&&!T.rates.includes(t.division))))return JSON.stringify({format:'TRINN8',pattern});
    if(pattern.steps.some(t=>t.layers))return JSON.stringify({format:'TRINN7',pattern});
    if(pattern.loop)return JSON.stringify({format:'TRINN6',pattern});
    if(requiresV5(pattern))return JSON.stringify({format:'TRINN5',pattern});
    if(requiresV4(pattern))
      return JSON.stringify({format:'TRINN4',pattern});
    if(pattern.steps.some(s=>s.note===13))return JSON.stringify({format:'TRINN3',pattern});
    if(pattern.direction!=='forward'||pattern.steps.some(t=>t.ratchet!==1))
      return JSON.stringify({format:'TRINN2',pattern});
    delete pattern.direction;
    for(const t of pattern.steps)delete t.ratchet;
    return JSON.stringify({format:'TRINN1',pattern});
  }
  function decode(raw){
    const file=JSON.parse(raw);
    if(file?.format==='HASPE9')return clean(file.pattern);
    if(file?.pattern?.octave===0)throw Error('Invalid octave version');
    if(file?.format==='TRINN8')return clean(file.pattern);
    if(file?.pattern?.steps?.some?.(t=>t?.layers?.length>8||(t?.division&&!T.rates.includes(t.division))))throw Error('Invalid extended layer version');
    if(file?.format==='TRINN7')return clean(file.pattern);
    if(file?.pattern?.steps?.some?.(t=>t?.layers!==undefined))throw Error('Invalid layer version');
    if(!['TRINN1','TRINN2','TRINN3','TRINN4','TRINN5','TRINN6'].includes(file?.format))throw Error('Unsupported Haspe file');
    if((file.format==='TRINN6')!==Object.hasOwn(file.pattern,'loop'))throw Error('Invalid loop version');
    if(!['TRINN5','TRINN6'].includes(file.format)&&requiresV5(file.pattern))throw Error('Invalid expression version');
    if(!['TRINN4','TRINN5','TRINN6'].includes(file.format)&&requiresV4(file.pattern))
      throw Error('Invalid timing version');
    if(['TRINN1','TRINN2'].includes(file.format)&&file.pattern.steps.some(t=>t.note===13))throw Error('Invalid pitch version');
    const extended=file.format!=='TRINN1';
    if(extended!==Object.hasOwn(file.pattern,'direction')||
       file.pattern.steps.some(t=>extended!==Object.hasOwn(t,'ratchet')))throw Error('Invalid Haspe version');
    return clean(file.pattern);
  }
  // Single-track MIDI at 960 PPQN. Sustain ends on the next stage boundary.
  function midi(state,channel=0){
    const s=clean(state), c=T.cursor(), track=[], us=Math.round(60000000/s.bpm);
    let previous=0,position=0;
    function event(t,...data){
      // Triplet divisions split into thirds can land between MIDI ticks.
      // Round the absolute position so the loop boundary never drifts.
      t=Math.round(t);
      let delta=t-previous;
      if(delta<0)throw Error('Invalid event order');
      previous=t;
      const bytes=[delta&127];
      while((delta>>>=7))bytes.unshift((delta&127)|128);
      track.push(...bytes,...data);
    }
    event(0,255,81,3,us>>16,(us>>8)&255,us&255);
    const total=T.total(s);
    for(let i=0;i<total;i++){
      const a=T.advance(s,c);
      const length=Math.round(40*T.stageTicks[T.divisionAt(s,a.stage)]),pulseStart=position;
      position+=length;
      if(!a.attack)continue;
      const spacing=length/a.ratchet;
      const gate=Math.round(Math.min(spacing*.85,.05*length/T.duration(s,a.stage)));
      for(let hit=0;hit<a.ratchet;hit++){
        if(!T.ratchetPass(a.hitSeed,hit,T.layerValue(s.steps[a.stage],4)))continue;
        const start=pulseStart+hit*spacing;
        const seconds=T.duration(s,a.stage)/a.ratchet;
        const notes=T.voicing(a.note,a.chord,a.strum,a.delay,seconds,a.hold?seconds:T.gateTime(seconds,a.gate));
        if(!a.hold&&notes.length>1&&notes[1][1]!==notes[0][1]){
          // Quantize each edge at its absolute position. Keep at least one
          // tick per tone and finish the chord before the next attack.
          const events=[],limit=Math.round(start+spacing)-1;
          for(const [pitch,offset,release] of notes){
            const on=Math.min(limit-1,Math.round(start+offset*16*s.bpm));
            const off=Math.min(limit,Math.max(on+1,Math.round(start+release*16*s.bpm)));
            events.push([on,144+channel,pitch,a.velocity??100],[off,128+channel,pitch,0]);
          }
          events.sort((a,b)=>a[0]-b[0]);
          for(const e of events)event(...e);
          continue;
        }
        const end=a.hold?start+a.len*length:a.gate===undefined?start+gate:
          Math.max(Math.round(start)+1,Math.round(start+spacing*a.gate/100));
        const last=Math.max(Math.round(start),Math.round(end)-1);
        for(const [pitch,offset] of notes)
          event(Math.min(last,start+offset*16*s.bpm),144+channel,pitch,a.velocity??100);
        for(const [pitch] of notes)event(end,128+channel,pitch,0);
      }
    }
    event(position,255,47,0);
    return new Uint8Array([77,84,104,100,0,0,0,6,0,0,0,1,3,192,77,84,114,107,
      0,0,track.length>>8,track.length&255,...track]);
  }
  return {encode,decode,midi};
})();
