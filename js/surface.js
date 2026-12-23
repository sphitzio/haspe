// Bottom row after Play, Stop and REC. The companion and MIDI use the same actions.
function setupSurface(){
  const buttons=Array.from(arrowRow.children);
  const base=['DIR −','DIR +','ROT −','ROT +','OCT +','OCT −','DIV −','DIV +'];
  const shifted=[...base.slice(0,4),'BPM +','BPM −','PRE −','PRE +'];
  const layerLabels=['SCALE','CHORD','NOTE %','RPT %','RATCH %','HUMAN','GATE ±','VEL ±'];
  const first=[7,6,3,5,4,10,2,1],second=[8,9,0,5,4,10,12,11];
  const partner=['ROOT','STRUM','OCT ±','','','','G CURVE','V CURVE'];
  const layerName=(i,page)=>partner[i]&&second[i]===page?partner[i]:layerLabels[i];
  const valueName=(index,n)=>index===8?Haspe.rootNames[n]:
    Haspe.limits[index]===200?n===100?(index===9?'Off':'Lin'):(n>100?'+':'−')+Math.abs(n-100):index===7?Haspe.scaleNames[n]:index===6?Haspe.chordNames[n]:n+'%';
  let index=-1,recall=false,sourceKey=null,heldLayer=false,alternate=false;
  const all=()=>index>=0&&heldLayer&&held()?.target!=='layer';
  function openLayer(i,button){
    shiftOnly=false;
    alternate=sourceKey===button;
    if(!alternate)index=first[i];
    sourceKey=button;heldLayer=true;
    sticky=armed=false;
    layer(null);status(Haspe.layers[index]);
  }
  function releaseLayer(button){
    if(button!==sourceKey)return;
    heldLayer=false;
    if(alternate){
      const i=buttons.indexOf(button);
      index=first[i]===index?second[i]:first[i];
      alternate=false;layer(null);status(Haspe.layers[index]);
    }else labels();
  }
  const markTurn=()=>{alternate=false};
  function armRecall(){
    if(!bankMode()||rec||armed)return false;
    shiftOnly=false;recall=true;sticky=false;presets.updateMenu();labels();
    status('Select a blinking square');return true;
  }
  // A pending reset belongs to this gesture only. A short SHIFT tap still
  // offers the original square picker, and REC always wins over Pause.
  let resetTimer=null,resetTap=null,keyPause=false;
  function cancelReset(){
    resetTap=null;
    if(!resetTimer)return;
    clearTimeout(resetTimer);resetTimer=null;
    $('stop').classList.remove('reset-hold');
    labels();
  }
  function finishReset(){
    const tap=resetTap;
    if(resetTimer)status(recall==='reset'?'Select stage or press Pause again':'Reset cancelled');
    cancelReset();
    if(tap)tap();
  }
  function resetButton(){
    if(rec||armed)return false;
    if(recall==='reset'){
      recall=sticky=macShift=false;labels();clearPattern();return true;
    }
    if(recall)return false;
    const c=held(),page=index;
    if(bankMode()){
      recall='reset';sticky=false;
    }else if(c&&(page>=0?c.target==='layer':c.target!=='layer')){
      // Decide on Pause release so square + Pause + REC can still randomize.
      alternate=false;c.turned=true;c.pick=-1;
      const i=c.last;
      resetTap=()=>page>=0?resetLayer(page,i):resetControl(i,c.target);
      return true;
    }else if(page<0){
      if(!mode)return false;
      const {last,kind}=mode;
      if(last==null)status('Move a '+kind+' fader first');
      else resetTap=()=>resetControl(last,kind);
      return true;
    }
    alternate=false;
    $('stop').classList.add('reset-hold');
    status(page<0?'Hold 2s · Init · eight Cs':'Hold 2s · reset '+Haspe.layers[page]);
    resetTimer=setTimeout(()=>{
      cancelReset();
      if(!pause||index!==page||document.hidden||document.querySelector('dialog[open]'))return;
      if(page>=0)resetLayer(page);
      else if(recall==='reset'){
        recall=sticky=macShift=false;labels();clearPattern(undefined,true);
      }
    },2000);
    return true;
  }
  const stageLayer=()=>index;
  const stockNotes=[91,92,46,47,96,97,98,99];
  let shiftOnly=false,macShift=false,sticky=false,rec=false,used=false,mode=null;
  let pause=false,combo=false,selected=false,pauseUsed=false;
  const pressed=new Set();
  let clip=null,pending=null;
  // REC alone still shifts the arrow row. Only an explicit Shift selects presets.
  const bankMode=()=>index<0&&!recall&&(macShift||sticky);
  const shift=()=>bankMode()||rec;
  let armed=false, shiftRec=false;
  const showSlots=()=>{
    presets.drawPads(bankMode()||!!recall,armed||rec,recall);
    document.body.classList.toggle('clearing',recall==='reset');
    document.body.classList.toggle('recalling',recall);
  };
  function setBankMode(){
    consumeTap();
    if(!bankMode()){
      armed=false;
      if(rec&&shiftRec)used=true;
    }
    if(bankMode()&&rec)used=true;
    if(bankMode())presets.updateMenu();
    labels();
  }
  const kind=()=>mode?.kind;
  const consumeTap=()=>{if(mode)mode.tap=false};
  const touchFader=i=>{consumeTap();if(mode)mode.last=i};
  const max=k=>k==='layer'?Haspe.limits[index]:k==='gate'||k==='chance'?100:k==='velocity'?127:k==='division'?32:8;
  const read=(t,k)=>t[k]??(k==='velocity'?100:0);
  const labels=()=>{
    for(const [i,button] of buttons.entries()){
      const name=index>=0||bankMode()&&!rec?layerName(i,index):rec?shifted[i]:
        mode?.id===i?(i===6?'GATE':'VEL'):base[i];
      button.classList.toggle('editing',button===sourceKey);
      button.querySelector('small').textContent=name;
      button.title=(index>=0||bankMode())&&partner[i]?layerLabels[i]+' / '+partner[i]+' · tap again to switch':
        i>=6&&!shift()&&index<0?'Tap for '+(i===6?'slower':'faster')+' global division · hold for '+(i===6?'gate':'velocity'):name;
      button.setAttribute('aria-label',name);
      button.classList.toggle('held',pressed.has(i)||mode?.id===i);
    }
    for(const v of strips)for(const b of v.buttons)b.classList.toggle('editing',b===sourceKey);
    $('shiftInfo').classList.toggle('editing',index>=0||recall);
    $('shiftInfo').setAttribute('aria-pressed',String(shift()||index>=0));
    $('restart').classList.toggle('held',rec||armed);
    $('restart').setAttribute('aria-pressed',String(armed||rec));
    showSlots();
    $('stop').classList.toggle('held',pause);
    $('random').classList.toggle('held',combo);
    $('stripGuide').hidden=bankMode()||index>=0||recall;
    if(resetTimer){
      $('slotGuide').hidden=false;
      $('slotGuide').textContent=index<0?'HOLD PAUSE 2S · CLEAR PATTERN':
        Haspe.layers[index].toUpperCase()+' · HOLD PAUSE 2S TO RESET ALL';
      return;
    }
    if(recall){
      $('slotGuide').hidden=false;
      $('slotGuide').textContent=recall==='reset'?'RESET · SQUARE FOR ONE · PAUSE FOR ALL · SHIFT CANCELS':'LOAD · CHOOSE A BLINKING SQUARE · SHIFT CANCELS';return;
    }
    if(index>=0){
      $('slotGuide').hidden=false;
      $('slotGuide').textContent=Haspe.layers[index].toUpperCase()+(all()?' · ALL STAGES':' · PER STAGE')+
        (partner[buttons.indexOf(sourceKey)]?' · TAP AGAIN FOR '+(second[buttons.indexOf(sourceKey)]===index?layerLabels:partner)[buttons.indexOf(sourceKey)]:'')+' · SHIFT CONFIRMS';
      return;
    }
    $('slotGuide').hidden=!bankMode();
    if(bankMode())$('slotGuide').textContent=armed||rec?
      'SAVE · Choose 1–8 to replace a slot · Esc cancels':
      'M · SKIP  /  1–8 · EDIT  /  PLAY · LOAD  /  REC · SAVE  /  PAUSE · RESET';
  };
  function drawKnobs(k=modifier(),pattern=state,page=index,levels=null){
    if(k==='chance')page=3;
    const expression=pattern===state?kind():['gate','velocity'].includes(k)?k:null;
    if(k==='gate'||k==='velocity')k='pulses';
    for(const [i,v] of strips.entries()){
      const editing=page>=0;
      const n=editing?(levels?.[i]??Haspe.layerValue(pattern.steps[i],page)):readDial(i,k||'pulses',pattern);
      const highDial=editing?Haspe.limits[page]:max(k),ratio=n/highDial;
      const text=editing?valueName(page,n):k==='division'?Haspe.dialRates[n-1]:k==='octave'?'Octave '+(n-1):
        k==='ratchet'?'Ratchet ×'+n:n?n+' pulses':'Skip';
      v.knob.textContent=editing?(page===7?['Off','Maj','Min','Dor','Phr','Mix','HMi','MaP','MiP'][n]:text):k==='division'?text:k==='octave'?n-1:k==='ratchet'?'×'+n:n;
      v.root.classList.toggle('rate-dial',editing||k==='division');
      v.dial.setAttribute('aria-label','Stage '+(i+1)+' '+(editing?Haspe.layers[page]:k||'pulses'));
      v.dial.setAttribute('aria-valuemax',editing?highDial:k==='octave'?7:max(k));
      v.dial.setAttribute('aria-valuemin',!editing&&['ratchet','division','velocity'].includes(k)?1:0);
      v.dial.setAttribute('aria-valuenow',!editing&&k==='octave'?n-1:n);
      v.dial.title='Stage '+(i+1)+' · '+text+' · drag or scroll';
      v.dial.setAttribute('aria-valuetext',text);
      v.arcs[1].style.visibility=n?'visible':'hidden';
      v.arcs[1].setAttribute('stroke-dasharray',ratio*100+' 101');
      const step=pattern.steps[i],val=expression?read(step,expression):step.note;
      const low=expression==='gate'?0:1,high=expression?max(expression):13;
      const fraction=(val-low)/(high-low);
      const display=expression==='gate'?(val?val+'%':'Auto'):expression?String(val):label(step,pattern.octave);
      v.track.setAttribute('aria-label','Stage '+(i+1)+' '+(expression||'pitch'));
      v.track.setAttribute('aria-valuemin',low);
      v.track.setAttribute('aria-valuemax',high);
      v.track.setAttribute('aria-valuenow',val);
      v.track.setAttribute('aria-valuetext',display);
      v.track.title=expression?expression+' · '+display:'Pitch · C to high C · M mutes';
      v.track.style.setProperty('--v',fraction*100+'%');
      v.root.classList.toggle('expression',!!expression);
      v.note.textContent=display;

    }
  }
  function layer(id,origin){
    clearArrows();
    mode=id===null?null:{id,kind:id===6?'gate':'velocity',origin,start:performance.now(),
      tap:pressed.size===1&&!mode&&!pause&&!held()};
    labels();drawKnobs();
    if(mode)status(mode.kind==='gate'?'Faders · Gate · Auto or 1–100%':'Faders · Velocity · 1–127');
  }
  function releaseExpression(i,origin){
    if(mode?.id!==i||mode.origin!==origin)return;
    const long=performance.now()-mode.start>=350;
    // A mouse cannot drag a fader while the same pointer holds an arrow.
    if(long&&origin==='screen'&&mode.tap){consumeTap();return}
    const tap=mode.tap&&!long&&mode.last==null&&!shift()&&!pause&&!recall&&index<0;
    layer(null);
    if(!tap)return;
    const rates=Haspe.rates,pos=clamp(rates.indexOf(state.division)+(i===6?-1:1),0,rates.length-1);
    globalEdit('division',rates[pos]);
    showLevels(rates.map((_,j)=>j===pos?8:0));
    preview={kind:'division',value:state.division};
    const text='Global division · '+state.division;
    arrowRow.setAttribute('aria-label',text);
    arrowTimeout=setTimeout(clearArrows,1800);
    status(text);
  }
  function press(i,down,origin){
    if(down===pressed.has(i))return;
    if(!down){
      pressed.delete(i);releaseLayer(buttons[i]);
      releaseExpression(i,origin);
      labels();return;
    }
    cancelReset();
    // Press-only CC profiles synthesize release. A fresh arrow ends an
    // encoder edit so it cannot steal the first gate or velocity press.
    if(origin==='midi'&&held()?.turned)
      for(const g of held().keys)if(g.oneShot)finishOneShot(g.i,g);
    consumeTap();pressed.add(i);labels();
    if(rec)used=true;
    // Left/right pairs, then up/down and previous/next.
    const d=[-1,1,-1,1,1,-1,-1,1][i];
    if(!rec&&!recall&&!bankMode()&&directValue(i))return;
    if(recall)return;
    if(!rec&&(bankMode()||index>=0)){
      openLayer(i,buttons[i]);return;
    }
    if(index>=0)return;
    if(i>=2&&preview&&preview.stage==null)clearArrows();
    if(i>=4&&rec){
      if(mode)layer(null);
      if(i<=5){
        if(player.follow){status('Following external tempo');return}
        globalEdit('bpm',clamp(state.bpm+d,30,300));status(state.bpm+' BPM');

      }else{
        selectPreset(d);
      }
    }else if(i<2){
      const menu=$('direction');
      menu.selectedIndex=(menu.selectedIndex+d+menu.length)%menu.length;
      menu.onchange({target:menu});status('Direction · '+menu.selectedOptions[0].textContent);

    }else if(i<4){
      $(d>0?'right':'left').click();status('Rotate '+(d>0?'+1':'−1'));
    }else if(i<6){
      action(0,d>0?'octUp':'octDown');status('Octave '+state.octave);
    }else{
      layer(mode?.id===i&&origin==='screen'?null:i,origin);
    }
  }
  // Keep a value snapshot inside this window. Pasting never aliases the
  // source or advances the transport. A third key (Pause) wins over Copy.
  function clipboard(i,copy,step=state.steps[i]){
    clearArrows();
    if(copy){
      clip={i,step:{...step}};
      status('Copied stage '+(i+1));return;
    }
    if(!clip){status('Copy a stage first · square + REC');return}
    if(JSON.stringify(clip.step)!==JSON.stringify(state.steps[i])){
      edit();state.steps[i]={...clip.step};state.name='Custom';refresh();
    }
    status('Pasted '+(clip.i+1)+' → '+(i+1));
  }
  function currentSquare(){
    return [...gates.values()].reverse().find(g=>g.pressed.has('audition')&&(!g.used||g.command));
  }
  function command(g){
    forgetChord(g.chord);g.used=g.command=true;clearArrows();
  }
  function paste(){
    const g=currentSquare();
    if(!g)return false;
    if(!combo){command(g);clipboard(g.i,false)}
    return true;
  }
  function squareDown(g){
    if(recall){
      command(g);
      const clear=recall==='reset';
      recall=false;macShift=sticky=false;labels();
      if(clear)clearPattern(g.i);else presets.tap(g.i,false);
      return true;
    }
    if(bankMode()&&!combo){
      shiftOnly=false;
      command(g);
      if(armed||rec){
        used=true;armed=false;pending=null;
        g.presetSaved=true;
        presets.tap(g.i,true);labels();
      }else status('Play to arm preset recall');
      return true;
    }
    if(!rec)return false;
    command(g);used=true;
    if(combo){
      selected=true;randomStage(g.i);
    }else{
      pending={g,step:{...state.steps[g.i]}};
      status('Copy stage '+(g.i+1)+' · release to confirm');
    }
    return true;
  }
  function squareUp(g){
    if(pending?.g===g){clipboard(g.i,true,pending.step);pending=null}
  }
  function endpoint(g,fn){
    if(fn==='mute'&&bankMode()&&!rec&&!armed&&!combo){
      g.used=true;shiftOnly=sticky=false;
      const cut=Haspe.toggleSkip(state,g.i,player.pos);
      if(player.queued===g.i)player.queued=null;
      setBankMode();refresh(false);
      status('Stage '+(g.i+1)+(cut?' · live skip':' · live skip off'));
      return true;
    }
    if(combo||!loop.hit(g.i,fn,shift()))return false;
    if(rec)used=true;
    shiftOnly=false;
    g.used=true;forgetChord(g.chord);return true;
  }
  function transport(isRec,down,screen=false){
    if((isRec?rec:pause)===down)return;
    shiftOnly=false;
    if(down)consumeTap();
    if(isRec)rec=down;else pause=down;
    if(down){
      if(isRec){
        used=false;shiftRec=bankMode()&&screen;
      }else pauseUsed=resetButton();
      if(rec&&pause){
        cancelReset();
        used=pauseUsed=combo=true;selected=armed=false;pending=null;
        status('Random · square for one stage');
      }
      const g=currentSquare();
      if(g&&rec)squareDown(g);
      else if(isRec&&!combo&&!bankMode()){
        const first=[...gates.values()].reverse().find(b=>!b.used&&b.pressed.size===1);
        if(first)endpoint(first,[...first.pressed][0]);
      }
    }else if(!isRec&&!combo&&pauseUsed){
      finishReset();
    }else if(combo){
      combo=false;
      if(!selected){randomize();status('Random phrase')}
    }else if(isRec&&pending)squareUp(pending.g);
    else if(isRec&&bankMode()&&!used){
      if(shiftRec){
        armed=!armed;
        status(armed?'Save · choose a square':'Save cancelled');
      }
    }
    else if(isRec?!used:!pauseUsed)action(0,isRec?'restart':'stop');
    labels();
  }
  function reset(){
    cancelReset();keyPause=false;
    player.endPreview();
    index=-1;sourceKey=null;alternate=heldLayer=recall=false;loop.cancel();pending=null;armed=shiftRec=false;pressed.clear();pause=pauseUsed=selected=combo=false;
    macShift=sticky=rec=used=false;layer(null);
  }
  for(const [i,b] of buttons.entries()){
    b.setAttribute('role','button');b.tabIndex=0;
    b.append(document.createElement('small'));
    b.onpointerdown=e=>{
      if(e.button!==0)return;
      b.setPointerCapture(e.pointerId);
      press(i,true,e.pointerType==='touch'?'touch':'screen');
    };
    b.onpointerup=e=>press(i,false,e.pointerType==='touch'?'touch':'screen');
    b.onpointercancel=()=>reset();
    b.onclick=e=>{if(!e.detail){press(i,true,'screen');press(i,false,'screen')}};
    b.onkeydown=e=>{
      if(e.key==='Enter'||e.key===' '){e.preventDefault();e.stopPropagation();if(!e.repeat)b.click()}
    };
  }
  for(const id of ['library','midi','btInfo','help']){
    $(id).addEventListener('click',()=>{cancelPause();armed=sticky=macShift=false;setBankMode()});
  }
  function confirm(){
    cancelReset();
    if(recall){recall=macShift=sticky=false;labels();status('Cancelled');return true}
    if(index<0)return false;
    player.endPreview();
    sourceKey=null;alternate=heldLayer=false;index=-1;macShift=sticky=false;layer(null);status('Layer confirmed');return true;
  }
  $('shiftInfo').onclick=()=>{if(!confirm()){sticky=!sticky;setBankMode()}};
  $('shiftInfo').title='Shift · M toggles live skip · arrows edit layers · press again to confirm · Play then square loads · REC + square saves';
  document.addEventListener('keydown',e=>{

    if(e.code==='KeyP'&&!e.metaKey&&!e.ctrlKey&&!e.altKey&&!e.defaultPrevented&&
       !e.target.matches('input,select,textarea,[contenteditable]')&&!document.querySelector('dialog[open]')){
      e.preventDefault();
      if(!e.repeat&&!pause){keyPause=true;transport(false,true,true)}
      return;
    }
    if(e.key==='Shift'&&!e.repeat&&!document.querySelector('dialog[open]')){if(!confirm()){if(sticky){sticky=false;setBankMode()}else{shiftOnly=true;macShift=true;setBankMode()}}}
    if(e.key==='Escape'&&(resetTimer||resetTap)){e.preventDefault();cancelPause();return}
    if(e.key==='Escape'&&(sticky||mode||armed||recall||index>=0)&&!document.querySelector('dialog[open]')){
      e.preventDefault();reset();
    }
  });
  document.addEventListener('keyup',e=>{

    if(e.code==='KeyP'&&keyPause){keyPause=false;transport(false,false)}
    if(e.key==='Shift'){
      if(macShift&&recall==='reset'&&resetTimer)finishReset();
      if(shiftOnly&&macShift&&index<0&&!recall)sticky=true;
      shiftOnly=macShift=false;setBankMode();
    }
  });
  function cancelPause(){
    if(!pause)return;
    cancelReset();keyPause=pause=combo=false;
    if(recall==='reset')recall=false;
    labels();
  }
  document.addEventListener('visibilitychange',()=>{if(document.hidden)cancelPause()});
  window.addEventListener('pagehide',cancelPause);
  window.addEventListener('blur',()=>{

    cancelPause();consumeTap();
    macShift=sticky=armed=heldLayer=alternate=false;
    if(shiftRec){used=true;shiftRec=false}
    labels();
  });
  for(const id of ['restart','stop']){
    const key=$(id);
    key.onpointerdown=e=>{if(e.button===0){key.setPointerCapture(e.pointerId);transport(id==='restart',true,true)}};
    key.onpointerup=e=>{if(e.button===0)transport(id==='restart',false)};
    key.onpointercancel=id==='stop'?cancelPause:reset;
    key.onclick=e=>{if(!e.detail){transport(id==='restart',true,true);transport(id==='restart',false)}};
  }
  $('play').title='Play · hold a square to paste a stage';
  $('restart').title='Tap to restart · SHIFT then REC to save · square to copy · Pause for Random';
  $('stop').title='Pause (P) · hold a control + P to reset it · hold Pause 2s in a layer to reset it or with SHIFT for eight single Cs · REC + Pause for Random';
  labels();
  function midi(profile,type,cc,v){
    const high=type&240;
    if(profile==='extended'&&high===176&&cc>=50&&cc<=59){
      if(cc<=51)transport(cc===51,v>=64);else press(cc-52,v>=64,'midi');
      return true;
    }
    if(high!==144&&high!==128)return false;
    const down=high===144&&v>0;
    if(profile==='stock'&&!(type&15)){
      if(cc===95||cc===93){transport(cc===95,down);return true}
      const i=stockNotes.indexOf(cc);
      if(i>=0){press(i,down,'midi');return true}
    }
    if(profile==='better'&&cc>=81&&cc<=90){
      if(cc<=82)transport(cc===82,down);else press(cc-83,down,'midi');
      return true;
    }
    return false;
  }
  return {base,shifted,consumeTap,all,armRecall,recalling:()=>recall,markTurn,layerName,press,captureExpression:()=>layer(null),releaseLayer,layerLabels,stageLayer,valueName,kind,touchFader,read,max,drawKnobs,midi,reset,cancelReset,pressed,bankMode,showSlots,squareDown,squareUp,clipboard,paste,endpoint,recordHeld:()=>rec,pauseHeld:()=>pause};
}

// Stock DAW mode uses Note On with zero velocity for off. Only address a
// matching Master destination, never the synth output or the Private port.
function setupLamps(){
  let out=null;
  const last=new Map();
  function send(note,on){
    if(!out||last.get(note)===on)return;
    try{
      const data=[144,note,on?127:0];
      if(out.light)out.light(data);else out.send(data);
      last.set(note,on);
    }catch{out=null;last.clear();failed=true;stopSweep();show()}
  }
  function release(){
    stopSweep();
    for(const [n,on] of last)if(on)send(n,false);
    out=null;last.clear();
  }
  // The loop marker owns the S/R pair even in its dark half. Next come
  // held modifiers (S wins), then the stage mode. Ratchets pulse R alone.
  function modeLight(i,t){
    const marker=loop.light(i,'hold',null);
    if(marker!==null)return marker?'hold':null;
    const {buttons,root}=strips[i];
    if(buttons[1].classList.contains('finger'))return 'hold';
    if(buttons[2].classList.contains('finger'))return 'repeat';
    if(Haspe.skipped(state,i))return null;
    if(t.ratchet>1&&active?.stage===i&&(player.running||player.solo!=null)&&
       (!active.attack||root.classList.contains('between-hits')))return null;
    return t.mode;
  }
  function sync(){

    for(const [i,t] of state.steps.entries()){
      const mode=modeLight(i,t);
      strips[i].buttons[1].classList.toggle('on',mode==='hold');
      strips[i].buttons[2].classList.toggle('on',mode==='repeat');
      if(!out)continue;
      const pressed=gates.get('midi-'+i)?.pressed;
      // Extinguish the other LED first, even when switching from S to R.
      if(mode!=='repeat')send(i,false);
      send(8+i,mode==='hold');
      if(mode==='repeat')send(i,true);
      send(16+i,loop.light(i,'mute',Haspe.muted(state,i)||!!pressed?.has('mute')));
      const lit=sweep<8?sweep:15-sweep;
      send(24+i,sweep>=0?i===lit:(head.checked&&active?.stage===i)||!!pressed?.has('audition')||strips[i].root.matches('.queued,.preview')||strips[i].buttons[3].classList.contains('finger'));
    }
    send(91,surface.pressed.has(0));send(92,surface.pressed.has(1));
    send(93,!player.running||surface.pauseHeld());send(94,player.running);send(95,loop.light(-1,'rec',surface.recordHeld()));
  }
  const isMaster=port=>port?.state==='connected'&&/^(?:SINCO )?SMC-Mixer-Master$/i.test(port.name);
  let mixer=null,seen='',sweep=-1,timer=null,failed=false;
  const test=$('lightTest'),head=$('padHead');
  const mismatch=()=>!!seen&&['extended','stock'].includes($('profile').value)&&seen!==$('profile').value;
  function show(){
    const stock=$('profile').value==='stock';
    const text=!mixer?'NO MASTER INPUT':seen==='stock'?'INPUT · DAW':seen==='extended'?'INPUT · USER CC':'TAP A SQUARE';
    $('received').textContent=text;
    $('midi').classList.toggle('mismatch',mismatch());
    $('midi').title=mismatch()?'Mixer and mapping differ · '+text:'MIDI routing';
    test.disabled=!out||sweep>=0;
    head.disabled=!out;
    $('lampInfo').textContent=failed?'Light output failed. Reconnect Master and try again.':
      !mixer?'Select SMC-Mixer-Master as input. Music out is for a separate synth.':
      mismatch()?(stock?'Mixer is sending User CC. Hold SHIFT on the mixer, tap ◀ (second from right), release SHIFT, then tap a square.':'Mixer is sending DAW notes. Choose Stock DAW here, or use SHIFT + ▶ on the mixer for User mode.'):
      !stock?'For button lights, choose Stock DAW here and press SHIFT + ◀ on the mixer.':
      !out?'No matching Master output. Check the USB connection.':
      sweep>=0?'Watch the eight square buttons.':
      seen==='stock'?'DAW input detected. Button feedback uses Master, independently of Music out.':
      'Hold SHIFT and tap ◀ on the mixer. Tap a square to check the mode.';
  }
  function detect(type,id,value){
    if(!mixer||!['extended','stock'].includes($('profile').value))return;
    let next='';
    if((type&248)===224||((type===144||type===128)&&(id<32||[46,47,91,92,93,94,95,96,97,98,99].includes(id))))next='stock';
    // DAW encoders use CC 16–23. Do not infer User from overlapping CCs.
    else if(type===176&&((id>=1&&id<=15)||(id>=24&&id<=59)))next='extended';
    if(!next||next===seen)return;
    seen=next;

    if(mismatch())status(seen==='stock'?'DAW input · check MIDI':'User CC · Shift + ◀ on mixer');
    else status(seen==='stock'?'DAW input · Master':'User input · Master');
    // Initial light packets sent before the physical switch were ignored.
    // Replay them on the first confirmed DAW event, even when values match.
    if(seen==='stock'&&out){last.clear();sync()}
    show();
  }
  function stopSweep(){
    clearInterval(timer);timer=null;sweep=-1;
  }
  test.onclick=()=>{
    if(!out||sweep>=0)return;
    last.delete(24);sweep=0;show();sync();
    timer=setInterval(()=>{
      if(++sweep>=16){stopSweep();show()}
      sync();
    },240);
  };
  head.onchange=sync;
  $('routing').addEventListener('close',()=>{if(sweep>=0){stopSweep();sync();show()}});
  function connect(){
    const next=isMaster(inPort)?inPort:null;
    if(mixer!==next){seen='';mixer=next}
    const matches=mixer&&$('profile').value==='stock'?
      [...access.outputs.values()].filter(o=>o.state==='connected'&&o.name===mixer.name):[];
    const target=matches.length===1&&matches[0]!==player.output?matches[0]:null;
    if(out!==target){release();failed=false;out=target}
    sync();show();
  }
  return {connect,sync,release,detect,isMaster,mismatch};
}
