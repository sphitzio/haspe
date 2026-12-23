'use strict';
const HASPE_FEATURE = {index: 0, pattern: Haspe.pattern(0)};
const $=id=>document.getElementById(id);
const key='vald.trinn.current.6';
const {clamp,label,pitch}=Haspe,historyStack=[];
let hasSession=false,state=Haspe.defaults(),access=null,inPort=null,patternIndex=0,active=null;
try{const saved=localStorage.getItem(key)||localStorage.getItem('vald.trinn.current.5')||localStorage.getItem('vald.trinn.current.4')||localStorage.getItem('vald.trinn.current.3')||localStorage.getItem('vald.trinn.current.2')||localStorage.getItem('vald.trinn.current.1')||localStorage.getItem('vald.rekke.smc.preview.1');if(saved){
    const prior=Haspe.restore(saved);
    // Keep edits, but use the new division if the preceding trial was untouched.
    if(localStorage.getItem(key)||localStorage.getItem('vald.trinn.current.5')||saved!==JSON.stringify({...Haspe.defaults(),division:'1/8'})){state=prior;hasSession=true}
  }}catch(e){}
const player=new Player(()=>state,changed);
const strips=[],suggestion='SPACE   PLAY / STOP';
let transient, storageError=false;
function status(msg){
  clearTimeout(transient);
  $('status').textContent=msg;
  transient=setTimeout(()=>{$('status').textContent=storageError?'Storage unavailable':suggestion},2400);
}
function changed(msg){
  $('play').setAttribute('aria-pressed',String(player.running));
  $('stop').setAttribute('aria-pressed',String(!player.running));
  if(!player.running||(player.follow&&player.last===null))setActive(null);
  if(msg)status(msg);
  lamps.sync();
}
function start(){player.play().catch(()=>{player.stop();status('Audio unavailable')})}
function toggle(){if(player.running)player.stop();else start()}
function edit(){
  const old=JSON.stringify(state);
  if(historyStack.at(-1)!==old)historyStack.push(old);
  if(historyStack.length>64)historyStack.shift();
}
function save(){
  try{localStorage.setItem(key,JSON.stringify(state));storageError=false}
  catch(e){storageError=true;status('Storage unavailable')}
}
function undo(){
  if(loop.waiting()){loop.cancel();return}
  if(!historyStack.length)return;
  presets.select(-1);state=Haspe.restore(historyStack.pop());refresh();status('Edit undone');
}
const arrowRow=$('arrows');
const arrowPaths=[
  'M12 3L2 10l10 7zM23 3L13 10l10 7z',
  'M2 3l10 7-10 7zM13 3l10 7-10 7z',
  'M10 2L2 10l8 8 2-2-6-6 6-6zM20 2l-8 8 8 8 2-2-6-6 6-6z',
  'M4 2l8 8-8 8-2-2 6-6-6-6zM14 2l8 8-8 8-2-2 6-6-6-6z',
  'M2 17L12 2 22 17ZM6 15H18L12 6Z','M2 3L12 18 22 3ZM6 5H18L12 14Z',
  'M19 1L3 10l16 9zM17 5v10L8 10Z','M5 1l16 9-16 9zM7 5v10l9-5Z'
];
arrowRow.innerHTML=arrowPaths.map((path,j)=>'<span title="Indicator '+(j+1)+'"><svg viewBox="0 0 24 20"><path fill-rule="evenodd" d="'+path+'"/></svg></span>').join('');
const loop=setupLoop(),surface=setupSurface(),lamps=setupLamps(),haspeInput=setupHaspeInput();
let arrowTimeout,preview=null;
function clearArrows(){
  clearTimeout(arrowTimeout);preview=null;
  arrowRow.classList.remove('dim','showing-value');
  for(const el of arrowRow.children){delete el.dataset.light;el.style.removeProperty('--brightness');el.style.removeProperty('--legend')}
  arrowRow.setAttribute('aria-label','Stage settings');
}
function clockPeriod(){
  return player.solo==null&&player.follow&&player.extPeriod?player.extPeriod:60/(24*state.bpm);
}
function blinkArrows(now){
  const ticks=Haspe.stageTicks[Haspe.divisionAt(state,preview.stage)];
  const pulse=ticks*clockPeriod();
  // Anchor to this strip when it plays. Other strips may use different divisions.
  if(active?.stage===preview.stage&&active.ticks===ticks)
    preview.start=now-(player.ctx.currentTime-active.t)*1000;
  arrowRow.classList.toggle('dim',!Haspe.hitLit((now-preview.start)/1000,pulse,preview.value));
}
function meter(value,max,width=8){
  const level=Math.round(width*8*value/max);
  return Array.from({length:width},(_,i)=>clamp(level-i*8,0,8));
}
function showLevels(levels){
  clearArrows();arrowRow.classList.add('showing-value');
  levels.forEach((level,i)=>{
    if(!level)return;
    const lamp=arrowRow.children[i];
    lamp.dataset.light='level';
    lamp.style.setProperty('--brightness',level/8);
    lamp.style.setProperty('--legend',level>=4?'#111':'white');
  });
}
function layerFeedback(index,value){
  let levels=Array(8).fill(0);
  if(index===8)levels=Haspe.indicators('note',value+1).map(x=>x===2?8:x);
  else if(Haspe.limits[index]===200){
    const half=meter(Math.abs(value-100),100,4);
    levels.splice(value<100?0:4,4,...(value<100?half.reverse():half));
  }else if([1,2,10].includes(index))levels=meter(value,100);
  else if(value)levels[index<6?Math.ceil(value*8/100)-1:value-1]=8;
  showLevels(levels);
  arrowRow.setAttribute('aria-label',Haspe.layers[index]+' · '+surface.valueName(index,value));
  arrowTimeout=setTimeout(clearArrows,1800);
}
function feedback(i,k,value){
  if(k==='gate'||k==='velocity'){
    const n=surface.read(state.steps[i],k);
    showLevels(k==='gate'?meter(n,100):meter(n-1,126));
    const text='Stage '+(i+1)+' · '+(k==='gate'?'Gate '+(n?n+'%':'Auto')+(state.steps[i].mode==='hold'?' · S holds':''):'Velocity '+n);
    arrowRow.setAttribute('aria-label',text);status(text);
    if(surface.kind())surface.drawKnobs();else arrowTimeout=setTimeout(clearArrows,1800);
    return;
  }
  if(k==='chance'){layerFeedback(3,value);arrowRow.setAttribute('aria-label','Stage '+(i+1)+' · Chance '+value+'%');return}
  if(!['note','pulses','ratchet','octave','division'].includes(k))return;
  value??=state[k];
  const levels=Haspe.indicators(k,value);
  const info={ratchet:'Ratchet ×'+value,pulses:value+' pulses',division:'Division '+value,
    octave:'Octave '+value,note:label(state.steps[i],state.octave)}[k];
  arrowRow.setAttribute('aria-label','Stage '+(i+1)+' · '+info);
  if(k==='division'){
    showLevels(levels.map(n=>4*n));
    arrowRow.setAttribute('aria-label','Stage '+(i+1)+' · '+info);
  }else for(let j=0;j<8;j++){arrowRow.children[j].style.removeProperty('--brightness');arrowRow.children[j].style.removeProperty('--legend');arrowRow.children[j].dataset.light=levels[j]}
  clearTimeout(arrowTimeout);
  const now=performance.now();
  if(preview?.stage!==i||preview.kind!==k||preview.value!==value)preview={stage:i,kind:k,value,start:now};
  if(k==='ratchet')blinkArrows(now);
  else arrowRow.classList.remove('dim');
  if(['ratchet','division','octave'].includes(k)){
    status('Stage '+(i+1)+' · '+info);
    if(modifier()===k)return;
  }
  arrowTimeout=setTimeout(clearArrows,1800);
}
function change(i,k,value,record=true,alt=false){
  const t=state.steps[i];
  if(k==='note')value=clamp(value,1,13);
  if(k==='layer'||k==='chance'){
    surface.markTurn();
    const index=k==='chance'?3:surface.stageLayer();
    if(index<0)return;
    const all=k==='layer'&&(surface.all()||alt),targets=all?state.steps:[t];
    if(targets.some(step=>Haspe.layerValue(step,index)!==value)){
      if(record)edit();
      for(const step of targets)Haspe.setLayer(step,index,value);
      state.name='Custom';refresh();
    }
    if(k==='layer'&&!player.running)player.previewStage(i).catch(()=>{player.endPreview();status('Audio unavailable')});
    layerFeedback(index,value);
    status((all?'ALL':'0'+(i+1))+' · '+surface.valueName(index,value));
    return;
  }
  if((k==='gate'&&value===0)||(k==='velocity'&&value===100))value=undefined;
  if(t[k]===value){feedback(i,k,value);return}
  if(record)edit();
  if(value===undefined)delete t[k];else t[k]=value;
  if(k==='ratchet'&&value>1)t.mode='repeat';
  if(k==='mode'&&value!=='repeat')t.ratchet=1;
  state.name='Custom';refresh();feedback(i,k,value);
}
function clearPattern(i,init=false){
  player.endPreview();Haspe.clearSkips(state,i);edit();
  if(Number.isInteger(i)){
    state.steps[i]=Haspe.step();state.name='Custom';
  }else{
    loop.cancel();delete state.loop;state.direction='forward';state.name=init?'Init':'Empty';
    state.steps=Array.from({length:8},()=>Haspe.step(1,1,'repeat',!init));player.queued=null;
  }
  refresh();status(init?'INIT · C'+state.octave+' · 8 PULSES':Number.isInteger(i)?'Stage '+(i+1)+' cleared':'Pattern cleared');

}
// The selected layer is independent of the underlying faders and playback.
// Reset in place so a running phrase or solo preview keeps its clock.
function resetLayer(page,stage){
  const value=Haspe.settings[page],targets=stage==null?state.steps:[state.steps[stage]];
  if(targets.some(t=>Haspe.layerValue(t,page)!==value)){
    edit();
    for(const t of targets)Haspe.setLayer(t,page,value);
    state.name='Custom';refresh();
  }
  layerFeedback(page,value);
  status((stage==null?'ALL':'0'+(stage+1))+' · '+Haspe.layers[page]+' · '+surface.valueName(page,value));
}
function resetControl(i,k){
  if(k==='chance'){resetLayer(3,i);return}
  // Removing the stage override restores the actual global division or octave.
  // Gate and velocity use the engine's implicit defaults of Auto and 100.
  change(i,k,Haspe.step()[k]);
}
function randomize(){
  edit();Haspe.deepRoll(state);state.name='Random '+state.seed;refresh();
}
function randomStage(i){
  edit();Haspe.deepRoll(state,i);state.name='Custom';refresh();
  const t=state.steps[i];
  feedback(i,'pulses',t.pulses);
  status('Random '+(i+1)+' · '+label(t,state.octave)+' · '+t.pulses+' pulses');

}
function preset(i){
  loop.cancel();edit();delete state.loop;patternIndex=(i+Haspe.examples.length)%Haspe.examples.length;
  presets.select(-1);state=Haspe.pattern(patternIndex);
  player.queued=null;player.pos=Haspe.cursor();refresh();
}
function selectPreset(delta){
  const choices=Haspe.examples.map((_,i)=>({index:i}));
  let current=patternIndex;
  for(let i=0;i<16;i++){
    try{
      const raw=presets.raw(i);
      if(!raw)continue;
      const saved=HaspeFiles.decode(raw);
      if(i===presets.selected())current=choices.length;
      choices.push({saved,slot:i+1});
    }catch{} // An unreadable slot stays untouched.
  }
  const target=choices[(current+delta+choices.length)%choices.length];
  if(target.saved)presets.open(target.slot-1,target.saved);
  else preset(target.index);
  if(player.running){player.queued=null;player.pos=Haspe.cursor()}
  status((target.slot?'U'+String(target.slot).padStart(2,'0')+' · ':'')+state.name);
}
function globalEdit(name,v){
  if(state[name]===v)return;
  edit();state[name]=v;refresh();
}
function audition(i){
  if(player.running){
    if(Haspe.skipped(state,i)){status('Stage '+(i+1)+' · skipped');return}
    player.jump(i);
    strips.forEach(({root,values},j)=>{for(const el of [values,root])el.classList.toggle('queued',i===j)});
    return;
  }
  const t=state.steps[i], el=strips[i].root;
  player.audition(pitch(t,state.octave),Haspe.curve(t.velocity??100,127,Haspe.layerValue(t,11)),t.layers?.[6],Haspe.layerValue(t,9)-100).catch(()=>status('Audio unavailable'));
  clearTimeout(strips[i].flash);el.classList.add('preview');
  strips[i].flash=setTimeout(()=>el.classList.remove('preview'),165);
}
// Each gesture owns the buttons that started it. Turning another strip's
// encoder selects the edited stage, including in press-only CC mode.
const gates=new Map(),modifiers=new Set();
function held(){return [...modifiers].at(-1)}
function modifier(){return surface.stageLayer()>=0?'layer':held()?.target}
function forgetChord(c){
  if(!c)return;
  modifiers.delete(c);
  for(const g of c.keys)g.chord=null;
  surface.drawKnobs();
}
function turnDial(i){
  const c=held();
  if(!c)return;
  c.last=i;c.turned=true;c.pick=-1;
  for(const g of c.keys)if(g.oneShot)armOneShot(g.i,g);

}
function readDial(i,k,stateForDial=state){
  const t=stateForDial.steps[i];
  if(k==='chance')return Haspe.layerValue(t,3);
  if(k==='layer')return Haspe.layerValue(t,surface.stageLayer());
  if(k==='gate'||k==='velocity')return surface.read(t,k);
  if(k==='division')return Haspe.dialRates.indexOf(Haspe.divisionAt(stateForDial,i))+1;
  if(k==='octave')return (t.octave??stateForDial.octave)+1;
  return t[k];
}
function dialValue(k,n){
  return k==='division'?Haspe.dialRates[n-1]:k==='octave'?n-1:n;
}
function directValue(a){
  const c=held();
  if(!c)return false;
  if(c.target==='layer'&&surface.stageLayer()<0)return false;
  c.choice=c.pick===a?(c.choice+1)%4:0;c.pick=a;c.turned=true;
  const n=4*a+c.choice,k=c.target;
  let value=Math.round(n*100/31);
  if(k==='division')value=Haspe.rateKeys[n];
  if(k==='ratchet')value=a+1;
  if(k==='octave')value=a;
  if(k==='velocity')value=1+Math.round(n*126/31);
  if(k==='layer'){
    const page=surface.stageLayer();
    if(page===8)value=[0,2,4,5,7,9,11,0][a]+Number(!!(c.choice%2)&&[0,1,3,4,5].includes(a));
    else if(page===6||page===7)value=c.choice%2?0:a+1;
    else if(Haspe.limits[page]===200)value=n<16?Math.round(n*100/16):100+Math.round((n-16)*100/15);
  }
  change(c.last,k,value);
  if(k==='chance')showLevels(Array.from({length:8},(_,i)=>i===a?[8,4,2,1][c.choice]:0));
  return true;
}
function gateButton(i,fn,down,source){
  if(down)surface.consumeTap();
  const key=source+'-'+i;
  const bankButton=strips[i].buttons[['mute','hold','repeat','audition'].indexOf(fn)];
  bankButton?.classList.toggle('finger',down);
  const modeKey=fn==='hold'||fn==='repeat';
  if(modeKey&&down)lamps.sync();
  let g=gates.get(key);
  if(down){
    if(!g){g={i,source,pressed:new Set(),used:false};gates.set(key,g)}
    if(g.pressed.has(fn))return;
    surface.cancelReset();
    g.pressed.add(fn);
    if(g.used)return;
    if(surface.stageLayer()>=0){
      g.used=true;
      if(fn!=='audition')return;
    }else if(surface.endpoint(g,fn))return;
    if(fn==='audition'&&surface.squareDown(g))return;
    if(surface.bankMode()||surface.recalling()){g.used=true;return}
    const target=fn==='audition'?(surface.stageLayer()>=0?'layer':surface.kind()||'octave'):
      {mute:'chance',hold:'division',repeat:'ratchet'}[fn];
    if(g.chord){forgetChord(g.chord);g.used=true}
    const c={keys:[g],target,last:i,turned:false,pick:-1};
    if(target==='gate'||target==='velocity'){g.used=true;surface.captureExpression()}
    modifiers.add(c);g.chord=c;surface.drawKnobs();
    if(target==='layer')layerFeedback(surface.stageLayer(),readDial(i,target));
    else feedback(i,target,dialValue(target,readDial(i,target)));
    return;
  }
  if(!g||!g.pressed.delete(fn))return;
  if(fn==='audition')surface.squareUp(g);
  if(g.chord){
    const c=g.chord;
    forgetChord(c);
    if(c.turned)g.used=true;
    if(!c.turned)clearArrows();
    else if(c.target!=='layer')feedback(c.last,c.target,dialValue(c.target,readDial(c.last,c.target)));
  }
  if(!g.pressed.size){
    clearTimeout(g.timer);gates.delete(key);
    if(!g.used)action(i,fn);
  }
  if(modeKey)lamps.sync();
}
function action(i,fn,value,record=true){
  const t=state.steps[i];
  switch(fn){
    case 'chance':case 'layer':case 'gate':case 'velocity':case 'division':case 'octave':case 'ratchet':case 'pulses':case 'note':change(i,fn,value,record);break;
    case 'mute':change(i,'mute',!t.mute);break;
    case 'hold':case 'repeat':
      change(i,'mode',t.mode===fn?'once':fn);
      break;
    case 'audition':audition(i);break;
    case 'play':surface.consumeTap();surface.cancelReset();if(!surface.armRecall()&&!surface.paste())start();break;
    case 'stop':player.stop();break;
    case 'restart':player.stop();start();break;
    case 'reset':clearPattern();break;
    case 'random':randomize();break;
    case 'faster':case 'slower':globalEdit('bpm',clamp(state.bpm+(fn==='faster'?1:-1),30,300));break;
    case 'octUp':case 'octDown':globalEdit('octave',clamp(state.octave+(fn==='octUp'?1:-1),0,7));break;
    case 'prev':case 'next':preset(patternIndex+(fn==='next'?1:-1));break;
  }
}
function bindSlider(el,i,k,min,max){
  const isPitch=k==='note',target=()=>isPitch?surface.kind()||k:modifier()||k,read=()=>readDial(i,target());
  el.setAttribute('aria-valuemin',min);el.setAttribute('aria-valuemax',max);
  let drag=null,last=-1e4;
  function apply(v,record,alt=false){
    const param=target();
    if(isPitch)surface.touchFader(i);else {surface.consumeTap();turnDial(i)}
    v=clamp(v,['pulses','gate','chance','layer'].includes(param)?0:1,param==='note'?max:surface.max(param));
    const value=dialValue(param,v);
    if(v===read()&&param!=='layer'){feedback(i,param,value);return false}
    change(i,param,value,record,alt);
    if(param==='note'&&!player.running)audition(i);
    return true;
  }
  function update(e){
    const rect=el.firstElementChild.getBoundingClientRect();
    const lo=target()==='gate'?0:1,hi=target()==='note'?13:surface.max(target());
    const v=isPitch?lo+Math.round((rect.bottom-e.clientY)*(hi-lo)/rect.height):
        drag.v+Math.round((drag.y-e.clientY+e.clientX-drag.x)/(hi>=100?1.5:15));
    if(apply(v,!drag.edited,e.altKey))drag.edited=true;
  }
  el.onpointerdown=e=>{
    if(e.button!==0||drag)return;
    el.focus({preventScroll:true});el.setPointerCapture(e.pointerId);
    drag={param:target(),x:e.clientX,y:e.clientY,v:read(),id:e.pointerId,edited:false};
    if(isPitch)update(e);
  };
  el.onpointermove=e=>{if(drag&&drag.id===e.pointerId&&drag.param===target())update(e)};
  el.onpointerup=e=>{
    if(!drag||drag.id!==e.pointerId||drag.param!==target())return;
    if(!isPitch&&!drag.edited&&Math.hypot(e.clientX-drag.x,e.clientY-drag.y)<6){
      const r=el.getBoundingClientRect();apply(read()+(e.clientX<r.left+r.width/2?-1:1),true,e.altKey);
    }
    drag=null;
  };
  el.onlostpointercapture=el.onpointercancel=()=>{drag=null};
  el.addEventListener('wheel',e=>{
    if(!e.deltaY)return;
    e.preventDefault();const n=performance.now();if(n-last<58)return;
    apply(read()-Math.sign(e.deltaY),n-last>320,e.altKey);last=n;
  },{passive:false});
  el.onkeydown=e=>{
    const values={ArrowUp:read()+1,ArrowRight:read()+1,ArrowDown:read()-1,ArrowLeft:read()-1,Home:0,End:target()==='note'?max:surface.max(target())};
    if(Object.hasOwn(values,e.key)){e.preventDefault();apply(values[e.key],!e.repeat,e.altKey)}
  };
}
const controls=[['mute','M','Mute · SHIFT + M toggles live skip · hold for note chance'],['hold','S','Sustain · hold for division'],['repeat','R','Retrigger · hold for ratchet'],['audition','','Tap to audition or jump. Hold and turn any dial for octave. REC copies, Play pastes.']];
for(let i=0;i<8;i++){
  const n=i+1, root=document.createElement('section');
  root.className='strip';root.setAttribute('aria-label','Stage '+n);
  root.innerHTML='<div class="identity"><b>0'+n+'</b><label class="note-pick"><output></output><select class="oct-pick" aria-label="Stage '+n+' octave" title="Octave for this stage"></select></label></div>'+
    '<div class="dial" role="slider" tabindex="0" aria-label="Stage '+n+' pulses" title="Drag, scroll or click either side to set pulses">'+
    '<svg viewBox="0 0 100 94" aria-hidden="true"></svg><span class="knob"></span></div><div class="pulse"><span>Pulses</span><label class="div-pick"><b></b><select aria-label="Stage '+n+' division" title="Division for this stage"></select></label></div><div class="encoder-led" aria-hidden="true"></div>'+
    '<div class="lower"><div tabindex="0" role="slider" aria-orientation="vertical" aria-label="Stage '+n+' pitch" title="Pitch · C to high C · M mutes" class="track">'+
    '<div class="lane"><div class="thumb"></div></div></div><div class="bank"></div></div>';
  const rat=document.createElement('select');
  rat.className='ratchet';rat.setAttribute('aria-label','Stage '+n+' ratchet');
  for(let v=1;v<=8;v++)rat.add(new Option('×'+v,v));
  rat.onchange=()=>change(i,'ratchet',+rat.value);const values=document.createElement('div');
  values.className='values';
  $('values').append(values);
  values.append(root.querySelector('.identity'),root.querySelector('.pulse'),rat);
  const dots=document.createElement('div');
  dots.innerHTML='<i></i>'.repeat(8);$('dots').append(dots);
  $('strips').append(root);
  const q=s=>root.querySelector(s)||values.querySelector(s),track=q('.track'),dial=q('.dial');
  const oct=q('.oct-pick'),div=q('.div-pick select');
  for(const [menu,kind,values] of [[oct,'octave',[0,1,2,3,4,5,6,7]],[div,'division',Haspe.dialRates]]){
    menu.add(new Option('Follow global',''));
    for(const value of values)menu.add(new Option(value,value));
    menu.onchange=()=>change(i,kind,menu.value===''?undefined:kind==='octave'?+menu.value:menu.value);
  }
  const arc='<path d="M16 77 A45 45 0 1 1 84 77" stroke-width="10" fill="none" stroke-linecap="round" pathLength="100"';
  q('svg').innerHTML=arc+' stroke="var(--groove)"/>'+arc+' class="arc" stroke="var(--lit)"/>';
  for(let j=0;j<=12;j++){
    const tick=document.createElement('i');tick.className='tick'+(j%3?'':' major');
    tick.style.bottom=j*100/12+'%';q('.lane').append(tick);
  }
  const buttons=controls.map(([fn,txt,tip])=>{
    const btn=document.createElement('button');btn.textContent=txt;btn.title=tip;
    btn.className=fn==='audition'?'pad':fn;btn.setAttribute('aria-label','Stage '+n+' '+tip);
    btn.onpointerdown=e=>{
      if(e.button!==0)return;
      btn.setPointerCapture(e.pointerId);
      if(fn==='audition'&&e.altKey){randomStage(i);return}
      gateButton(i,fn,true,'panel');
    };
    btn.onpointerup=e=>{if(e.button===0)gateButton(i,fn,false,'panel')};
    btn.onpointercancel=()=>{
      const g=gates.get('panel-'+i);
      if(g){forgetChord(g.chord);gates.delete('panel-'+i)}
      for(const b of buttons)b.classList.remove('finger');
      surface.reset();
    };
    btn.onclick=e=>{
      if(e.detail)return;
      if(surface.bankMode()||surface.recalling()||surface.stageLayer()>=0){
        gateButton(i,fn,true,'keys');gateButton(i,fn,false,'keys');
      }else action(i,fn);
    };
    if(fn==='audition'){
      btn.onkeydown=e=>{
        if((e.metaKey||e.ctrlKey)&&['KeyC','KeyV'].includes(e.code)){
          e.preventDefault();e.stopPropagation();
          if(!e.repeat)surface.clipboard(i,e.code==='KeyC');
        }
      };
      btn.oncontextmenu=e=>{e.preventDefault();audition(i)};
      btn.onwheel=e=>{
        e.preventDefault();
        if(e.deltaY)change(i,'octave',clamp((state.steps[i].octave??state.octave)-Math.sign(e.deltaY),0,7));
      };
    }
    q('.bank').append(btn);return btn;
  });
  bindSlider(track,i,'note',1,13);bindSlider(dial,i,'pulses',0,8);
  strips.push({root,values,oct,div,divLabel:q('.div-pick b'),buttons,dots,rat,dial,track,knob:q('.knob'),note:q('output'),arcs:q('svg').children});
}

function draw(pattern=state){
  const n=Haspe.total(pattern), w=140;
  let x=0,d='';
  for(let j=0;j<13;j++){
    d+='<rect y="'+j*8+'" width="1120" height="7.4" fill="'+([2,4,6,9,11].includes(j)?'var(--pitch-black)':'var(--pitch-white)')+'"/>';
  }
  for(const [i,s] of pattern.steps.entries()){
    if(x)d+='<path d="M'+x+' 0v104" stroke="var(--groove)" stroke-width="1"/>';
    const y=.5+(13-s.note)*8;
    if(Haspe.outside(pattern,i))d+='<rect x="'+x+'" width="140" height="104" fill="var(--groove)" opacity=".43"/>';
    const color=Haspe.skipped(pattern,i)||Haspe.muted(pattern,i)?'var(--rest)':'var(--hot)';
    d+='<rect class="bar" x="'+(x+3)+'" y="'+y+'" width="134" height="6.4" fill="'+color+'" rx="1"/>';
    x+=w;
  }
  $('roll').innerHTML=d;
  $('length').textContent=!n?'ALL SKIPPED':Haspe.unpredictable(pattern)?Haspe.enabled(pattern).length+' ACTIVE':n+' PULSES';
}
// One fixed column per stage. A complete pitch drag is one undo.
let dragStage=null,firstRollPress=null;
function rollStrip(e){
  const r=$('roll').getBoundingClientRect();
  return clamp(Math.floor(8*(e.clientX-r.left)/r.width),0,7);
}
function rollPitch(e){
  if(!dragStage||e.pointerId!==dragStage.id)return;
  const r=$('roll').getBoundingClientRect(), i=dragStage.i;
  const n=clamp(13-Math.floor((e.clientY-r.top)*13/r.height),1,13);
  if(state.steps[i].note!==n){
    change(i,'note',n,!dragStage.edited);dragStage.edited=true;
    if(!player.running)audition(i)
  }
}
$('roll').onpointerdown=e=>{
  if(e.button!==0||dragStage)return;
  const i=rollStrip(e);
  dragStage={id:e.pointerId,i,step:state.steps[i],note:state.steps[i].note,edited:false};
  $('roll').setPointerCapture(e.pointerId);rollPitch(e);
};
$('roll').onpointermove=rollPitch;
$('roll').onlostpointercapture=$('roll').onpointercancel=$('roll').onpointerup=()=>{dragStage=null};
// Pointer-down edits pitch immediately. A double-click is a single mute gesture,
// so keep the pitch and the undo snapshot from before its first press.
$('roll').onmousedown=e=>{if(e.detail===1)firstRollPress=dragStage};
$('roll').ondblclick=e=>{
  const i=rollStrip(e),step=state.steps[i],first=firstRollPress;
  firstRollPress=null;
  const restore=first?.step===step&&first.edited;
  if(restore)step.note=first.note;
  change(i,'mute',!step.mute,!restore);
  if(!player.running)player.silence();
};
function setActive(a){
  const newPulse=a!==active;
  active=a;
  if(!a||player.queued===null)strips.forEach(({root,values})=>{for(const el of [values,root])el.classList.remove('queued')});
  strips.forEach(({root},i)=>{
    root.classList.toggle('current',!!a&&a.stage===i);
    strips[i].values.classList.toggle('current',!!a&&a.stage===i);
    if(newPulse)root.classList.remove('between-hits');
  });
  for(const [i,v] of strips.entries()){
    const dot=v.dots.querySelector('.now');
    if(dot)dot.classList.remove('now');
    if(a&&a.stage===i)v.dots.children[a.sub].classList.add('now');
  }
  $('beam').hidden=!a;
  if(!a){
    $('position').textContent=player.running?Haspe.total(state)?'WAITING FOR CLOCK':'ALL SKIPPED':'READY';
    if(isHaspe(inPort))haspeInput.show();
    return;
  }
  $('beam').style.left=a.stage*12.5+'%';
  $('beam').style.width='12.5%';
  $('position').textContent=(player.solo!=null?'LOOP 0':'0')+(a.stage+1)+'   /   '+(a.sub+1)+' OF '+a.len;
}
function frame(now){
  if((player.running||player.solo!=null)&&player.ctx){
    let a;
    while(player.lights.length&&player.lights[0].t<=player.ctx.currentTime)a=player.lights.shift();
    if(a){
      setActive(a.silent?null:a);
      if(a.silent)$('position').textContent='ALL SKIPPED';
    }
    if(active?.attack&&active.ratchet>1){
      const elapsed=player.ctx.currentTime-active.t,span=active.ticks*clockPeriod(),rate=active.ratchet;
      const pass=Haspe.ratchetPass(active.hitSeed,Math.min(rate-1,Math.floor(elapsed*rate/span)),Haspe.layerValue(state.steps[active.stage],4));
      strips[active.stage].root.classList.toggle('between-hits',!pass||!Haspe.hitLit(elapsed,span,rate));
    }
  }
  if(preview?.kind==='ratchet')blinkArrows(now);
  lamps.sync();
  requestAnimationFrame(frame);
}
function patternIndexForState(){
  return Haspe.examples.findIndex((x,i)=>x[0]===state.name&&JSON.stringify(Haspe.pattern(i).steps)===JSON.stringify(state.steps));
}
function refresh(persist=true){
  surface.cancelReset();
  if(preview&&preview.value!==(state.steps[preview.stage]?.[preview.kind]??state[preview.kind]))clearArrows();
  drawPattern(state);
  const index=patternIndexForState();
  if(index!==-1)patternIndex=index;
  $('pattern').options[0].textContent=index===-1?state.name:'Custom';
  presets.identity(index);surface.showSlots();
  surface.drawKnobs();draw();loop.render();setActive(active);lamps.sync();if(persist)save();
}
const add=(id,text,val)=>$(id).add(new Option(text,val));
add('pattern','Custom',-1);$('pattern').options[0].disabled=true;
Haspe.examples.forEach(([name],i)=>add('pattern','0'+(i+1)+'  '+name,i));
for(const n in Haspe.divisions)add('division',n,n);
for(let i=0;i<=7;i++)add('octave',i,i);
for(let i=0;i<16;i++)add('channel',i+1,i);
const userGroup=document.createElement('optgroup');
userGroup.label='User presets';userGroup.id='userPatterns';$('pattern').append(userGroup);
presets.updateMenu();
$('pattern').onchange=e=>{
  const v=e.target.value;
  if(v.startsWith('U'))presets.tap(+v.slice(1)-1,false);
  else preset(+v);
};
$('direction').onchange=e=>{
  globalEdit('direction',e.target.value);
  const pos=e.target.selectedIndex;
  showLevels(Array.from({length:8},(_,i)=>i===pos?8:0));
  preview={kind:'direction',value:state.direction};
  arrowRow.setAttribute('aria-label','Direction · '+e.target.selectedOptions[0].textContent);
  arrowTimeout=setTimeout(clearArrows,1800);
  if(player.running)player.pos=Haspe.cursor();
};
for(const [id,d] of [['left',-1],['right',1]])$(id).onclick=()=>{
  edit();Haspe.rotate(state,d);state.name='Custom';refresh();
};
$('division').onchange=e=>globalEdit('division',e.target.value);
$('octave').onchange=e=>globalEdit('octave',+e.target.value);
$('bpm').onchange=e=>{globalEdit('bpm',clamp(Math.round(+e.target.value||state.bpm),30,300));e.target.value=state.bpm};
$('bpm').onkeydown=e=>{if(e.key==='Enter')e.target.blur()};
$('tone').onchange=e=>player.tone=e.target.value;
$('monitor').oninput=e=>player.level(e.target.value/100);
$('btInfo').onclick=()=>$('routing').showModal();
$('play').onpointerdown=e=>{if(e.button===0)action(0,'play')};
$('play').onclick=e=>{if(!e.detail)action(0,'play')};
$('random').onclick=randomize;$('clear').onclick=()=>clearPattern();$('undo').onclick=undo;
$('help').onclick=()=>$('guide').showModal();
$('midi').onclick=()=>$('routing').showModal();
document.addEventListener('keydown',e=>{

  if(e.defaultPrevented||document.querySelector('dialog[open]')||e.target.matches('input[type=number]'))return;
  if(e.code==='Space'){e.preventDefault();if(!e.repeat&&!surface.armRecall())toggle();return}
  if(e.repeat)return;
  if((e.metaKey||e.ctrlKey)&&e.key==='z'){e.preventDefault();undo();return}
  if(e.metaKey||e.ctrlKey||e.altKey||e.target.matches('select,input'))return;
  if(e.key==='Escape'){if(loop.waiting())loop.cancel();else player.stop()}
  const digit=/^[1-8]$/.test(e.key)?e.key:/^Digit[1-8]$/.test(e.code)?e.code.slice(-1):null;
  if(digit){const i=+digit-1;if(held()||surface.stageLayer()>=0){surface.press(i,true,'key');surface.press(i,false,'key');return}if(surface.bankMode()||surface.recalling()||surface.recordHeld()){
    gateButton(i,'audition',true,'keys');gateButton(i,'audition',false,'keys');
  }else audition(i)}
  if(e.code==='KeyR'){if(surface.bankMode())$('restart').click();else randomize()}
});
window.addEventListener('pagehide',()=>{player.stop();lamps.release()});
document.addEventListener('visibilitychange',()=>{if(document.hidden)player.stop()});
let lastCC='',stamp=-1000;
// The legacy controller profile sends a single CC 0 for M/S/R, without release.
// Give a second button time to form a chord. Keep an edited chord active
// through a continuous turn. The square still sends real press/release.
function finishOneShot(i,g){
  clearTimeout(g.timer);
  if(gates.get('midi-'+i)!==g)return;
  for(const key of [...g.pressed])if(key!=='audition')gateButton(i,key,false,'midi');
}
function armOneShot(i,g){
  clearTimeout(g.timer);
  g.timer=setTimeout(()=>finishOneShot(i,g),g.chord?.turned?1500:300);
}
function userButton(cc,value){
  const i=(cc-17)%8,fn=['mute','hold','repeat','audition'][Math.floor((cc-17)/8)];
  const key='midi-'+i;
  // A press-only chord ends on a fresh button, wherever it was made.
  if(fn!=='audition'||value>=64){
    for(const g of [...gates.values()])if(g.oneShot&&(g.used||g.chord?.turned))finishOneShot(g.i,g);
  }
  const old=gates.get(key);
  if(fn==='audition'){
    gateButton(i,fn,value>=64,'midi');
    if(old?.oneShot&&old.used)finishOneShot(i,old);
    return;
  }
  if(value!==0)return;
  if(old?.oneShot&&(old.used||old.pressed.has(fn)))finishOneShot(i,old);
  gateButton(i,fn,true,'midi');
  const g=gates.get(key);
  g.oneShot=true;
  if(g.used&&!g.chord)finishOneShot(i,g);
  else armOneShot(i,g);
}
function input(e){
  const [type,cc,v]=e.data;
  if(type>=248){player.receive(type);return}
  // Profile is the player's choice. Live MIDI may diagnose a mismatch,
  // but must never remap controls or stop the transport.
  if(e.data.length===3)lamps.detect(type,cc,v);
  if(e.data.length!==3)return;
  const profile=$('profile').value;
  if(lamps.mismatch())return;
  const kind=type&240;
  if(surface.midi(profile,type,cc,v))return;
  if(profile==='extended'&&kind===176){
    if(cc>=17&&cc<=48){userButton(cc,v);return}

  }
  if(kind===144||kind===128){
    const row=Math.floor(cc/8);
    const fn=profile==='stock'&&!(type&15)?['repeat','hold','mute','audition'][row]:
      profile==='better'?['audition','repeat','hold','mute'][row-6]:null;
    if(fn){
      gateButton(cc%8,fn,kind===144&&v>0,'midi');
      return;
    }
  }
  const cmd=Haspe.input(profile,type,cc,v);
  if(!cmd)return;
  if(cmd[1]==='note'&&surface.kind()){
    surface.touchFader(cmd[0]);
    const k=surface.kind(),low=k==='velocity'?1:0;
    const position=kind===224?(cc+128*v)/16383:v/127;
    cmd[1]=k;cmd[2]=low+Math.round(position*(surface.max(k)-low));

  }
  if(cmd[1]==='relative'||cmd[1]==='pulses'){
    const relative=cmd[1]==='relative',i=cmd[0];
    const k=cmd[1]=modifier()||'pulses';
    surface.consumeTap();turnDial(i);
    const lo=k==='pulses'||k==='gate'||k==='chance'||k==='layer'?0:1,hi=surface.max(k);
    const number=relative?clamp(readDial(i,k)+cmd[2],lo,hi):k==='pulses'?cmd[2]:lo+Math.round(v*(hi-lo)/127);
    cmd[2]=dialValue(k,number);
    if(k!=='layer'&&number===readDial(i,k)){feedback(i,k,cmd[2]);return}
  }
  const num=cmd[0]+'-'+cmd[1],now=performance.now();
  const record=cmd[2]===undefined||lastCC!==num||now-stamp>360;
  if(cmd[2]!==undefined&&state.steps[cmd[0]][cmd[1]]===cmd[2]){feedback(...cmd);return}
  action(...cmd.slice(0,2),cmd[2],record);stamp=now;lastCC=num;
}
function mapping(){
  $('mapinfo').textContent=$('profile').value==='stock'?
    'Stock DAW · The mixer controls the LEDs under the encoders for fader pickup. Use the optional square lights for the playhead.':
    $('profile').value==='extended'?'User CC · C–C · Press M, S or R together within 240 ms. Turn the encoder within 1.5 seconds. The square follows your finger. Use Stock DAW for exact holds.':
    $('profile').value==='vald'?
    'User CC · C–B · CC 1–8 pulses, 9–16 pitch, 17–48 strip buttons, 49 play, 50 stop, 58 random and 59 clear. Use absolute CC mode.':
    'Better SMC · Factory page 1. Faders CC 20–27, encoders CC 102–109 and buttons on notes 48–90.';
}
function route(){

  for(const g of gates.values())clearTimeout(g.timer);
  loop.cancel();gates.clear();modifiers.clear();for(const strip of strips)for(const b of strip.buttons)b.classList.remove('finger');surface.reset();lamps.release();player.stop();
  if(inPort)inPort.onmidimessage=null;
  inPort=access?.inputs.get($('input').value)||null;
  if(inPort)$('midistatus').textContent='Choose your ports. Changing a route stops playback.';
  haspeInput.route();
  if(inPort)inPort.onmidimessage=isHaspe(inPort)?haspeInput.receive:input;
  reserveMaster();
  player.output=access?.outputs.get($('output').value)||null;
  player.channel=+$('channel').value;
  const clock=$('clock');
  if((clock.value==='follow'&&(!inPort||isHaspe(inPort)))||(clock.value==='send'&&!player.output))clock.value='local';
  player.sendClock=clock.value==='send';player.follow=clock.value==='follow';
  $('bpm').disabled=player.follow;
  $('midi').classList.toggle('active',!!(inPort||player.output));mapping();lamps.connect();
}
function reserveMaster(){
  // Keep music and control feedback on separate destinations.
  for(const o of $('output').options){
    o.disabled=o.hasAttribute('data-standalone')||
      (lamps.isMaster(inPort)&&access?.outputs.get(o.value)?.name===inPort.name);
    if(o.disabled&&o.selected)$('output').value='';
  }
}
function ports(){
  for(const id of ['input','output']){
    const value=$(id).value;$(id).options.length=1;
    for(const port of access[id+'s'].values()){
      if(port.state!=='connected'||isHaspeConfig(port))continue;
      if(isHaspe(port)){
        const info=new Option(port.name+(id==='input'?' · notes':' · standalone'),port.id);
        info.dataset.standalone='';info.disabled=id==='output';$(id).add(info);
      }else add(id,port.name,port.id);
    }
    $(id).value=value;if($(id).selectedIndex<0)$(id).selectedIndex=0;
  }
  reserveMaster();
  if((player.output&&access.outputs.get($('output').value)!==player.output)||
     (inPort&&(access.inputs.get($('input').value)!==inPort||
       isHaspe(inPort)!==(inPort.onmidimessage===haspeInput.receive))))route();
  else lamps.connect();
}
const mappingKey='vald.trinn.midi.mapping';
try{
  const saved=localStorage.getItem(mappingKey);
  if([...$('profile').options].some(o=>o.value===saved))$('profile').value=saved;
}catch{}
for(const id of ['input','output','channel','clock'])$(id).onchange=route;
$('profile').onchange=()=>{
  try{localStorage.setItem(mappingKey,$('profile').value)}catch{}
  route();
};
$('connect').onclick=async()=>{
  try{
    if(!navigator.requestMIDIAccess)throw Error();
    await player.enable();access=await navigator.requestMIDIAccess({sysex:false});
    access.onstatechange=ports;ports();$('connect').hidden=true;
    $('midistatus').textContent='Choose your ports. Changing a route stops playback.';
  }catch(e){$('midistatus').textContent='MIDI unavailable. Allow MIDI in Chrome or Edge. The internal sounds still work.'}
};
presets.boot(hasSession);mapping();refresh(false);changed();frame();
if(historyStack.length)status('Undo · previous session');

function drawPattern(state){
  state.steps.forEach((s,i)=>{
    const v=strips[i],txt=label(s,state.octave);
    const mute=Haspe.muted(state,i),skip=Haspe.skipped(state,i),outside=Haspe.outside(state,i);
    for(const el of [v.root,v.values]){
      el.classList.toggle('muted',mute);el.classList.toggle('skipped',skip);
    }
    v.values.classList.toggle('inside',!!state.loop&&!outside);
    v.dots.classList.toggle('outside',outside);
    v.rat.value=s.ratchet;v.rat.title='Ratchet ×'+s.ratchet;
    v.rat.classList.toggle('burst',s.ratchet>1);
    v.dots.setAttribute('aria-label','Stage '+(i+1)+', '+s.pulses+' pulses');
    for(let j=0;j<8;j++)v.dots.children[j].classList.toggle('lit',j<s.pulses);
    v.div.value=s.division??'';v.oct.value=s.octave??'';
    v.divLabel.textContent=s.division??state.division;
    v.values.classList.toggle('local-division',s.division!==undefined);
    v.values.classList.toggle('local-octave',s.octave!==undefined);
    v.note.textContent=txt;
    v.track.style.setProperty('--v',(s.note-1)/12*100+'%');
    v.track.setAttribute('aria-valuenow',s.note);
    v.track.setAttribute('aria-valuetext',txt);
    // Accessible toggles describe the saved modes, independent of lamp flashes.
    v.buttons[0].classList.toggle('on',mute&&!skip);
    v.buttons[0].classList.toggle('live-skip',Haspe.liveSkipped(state,i));
    v.buttons[0].setAttribute('aria-label','Stage '+(i+1)+(Haspe.liveSkipped(state,i)?
      ' skipped · SHIFT + M to restore':' '+controls[0][2]));
    [mute,s.mode==='hold',s.mode==='repeat'].forEach((on,j)=>{
      v.buttons[j].setAttribute('aria-pressed',String(on));
    });
  });
  $('direction').value=state.direction;
  $('undo').disabled=!historyStack.length;
  $('bpm').value=state.bpm;$('division').value=state.division;$('octave').value=state.octave;
}
