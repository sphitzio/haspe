// Keep the original storage keys and file codec so existing libraries open in place.
const presets=(()=>{
  const count=8, lastKey='vald.haspe.launch.1';
  const number=i=>String(i+1).padStart(2,'0');
  const label=i=>'U'+number(i);
  const key=i=>'vald.trinn.slot.1.'+i;
  const raw=i=>localStorage.getItem(key(i));
  let current=-1, feedbackTimer;
  function write(i,bytes){
    if(!Number.isInteger(i)||i<0||i>=16)throw Error('Unknown slot');
    const previous=raw(i);
    if(previous!==null)HaspeFiles.decode(previous); // never overwrite an unknown format
    if(previous!==bytes)localStorage.setItem(key(i),bytes);
    if(raw(i)!==bytes)throw Error('Could not verify slot');
    current=i;
  }
  function boot(hasSession){
    // Only the choice varies. Never roll a new seed or write into a slot on launch.
    const pool=[];
    for(let i=0;i<count;i++){
      try{
        const bytes=raw(i);
        if(bytes!==null)pool.push({id:label(i),i,pattern:HaspeFiles.decode(bytes)});
      }catch{} // Ignore damaged or newer patterns, keep their original bytes.
    }
    if(!pool.length && typeof HASPE_FEATURE !== 'undefined'){
      const {index,pattern}=HASPE_FEATURE;
      pool.push({id:'F'+index,i:-1,pattern});
    }
    if(!pool.length)Haspe.examples.forEach((_,i)=>{
      pool.push({id:'F'+i,i:-1,pattern:{...Haspe.defaults(),...Haspe.pattern(i)}});
    });
    let last;
    try{last=localStorage.getItem(lastKey)}catch{}
    const choices=pool.length===1?pool:pool.filter(item=>item.id!==last);
    const chosen=choices[Math.floor(Math.random()*choices.length)];
    if(hasSession&&JSON.stringify(state)!==JSON.stringify(chosen.pattern))edit();
    current=chosen.i;state=chosen.pattern;
    try{localStorage.setItem(lastKey,chosen.id)}catch{}
  }
  function open(i,pattern){
    loop.cancel();clearArrows();edit();
    current=i;state=pattern;
    if(player.running){player.queued=null;player.pos=Haspe.cursor()}
    refresh();
  }
  function flash(i,kind){
    const pads=strips.map(v=>v.buttons[3]);
    const clear=()=>{
      for(const b of [...pads,$('restart')])delete b.dataset.flash;
    };
    clearTimeout(feedbackTimer);clear();
    // Start the animation again even when saving to the same square twice.
    void pads[i].offsetWidth;
    if(kind==='error')for(const b of pads)b.dataset.flash=kind;
    else pads[i].dataset.flash=kind;
    if(kind==='save')$('restart').dataset.flash=kind;
    feedbackTimer=setTimeout(clear,610);
  }
  function tap(i,saving){
    if(!Number.isInteger(i)||i<0||i>=count)return;
    let kind='error',msg;
    try{
      const data=raw(i);
      if(!saving&&data===null)msg=label(i)+' empty';
      else if(saving){
        write(i,HaspeFiles.encode(state));
        updateMenu();refresh();
        kind='save';msg='Saved '+label(i);
      }else{
        open(i,HaspeFiles.decode(data));
        kind='load';msg='Loaded '+label(i)+' · '+state.name;
      }
    }catch{msg=label(i)+(saving?' · Save failed':' · Cannot load')}
    status(msg);flash(i,kind);
  }
  function updateMenu(){
    const group=$('userPatterns');
    for(let i=0;i<count;i++){
      let name='Empty',available=false;
      try{
        const data=raw(i);
        if(data!==null){name=HaspeFiles.decode(data).name;available=true}
      }catch{name='Unavailable'}
      const option=group.children[i]||group.appendChild(new Option('',label(i)));
      option.textContent=label(i)+'  '+name;option.disabled=!available;
    }
  }
  function drawPads(enabled,saving,recall){
    for(const [i,v] of strips.entries()){
      const b=v.buttons[3];
      if(!enabled){
        if(b.dataset.slot){
          delete b.dataset.slot;delete b.dataset.occupied;delete b.dataset.current;
          b.title=controls[3][2];b.setAttribute('aria-label','Stage '+(i+1)+' '+b.title);
        }
        continue;
      }
      const option=$('userPatterns').children[i];
      b.dataset.slot=i+1;
      b.dataset.occupied=String(!option.disabled);
      b.dataset.current=String(current===i&&!option.disabled);
      b.title=recall==='reset'?'Clear stage '+(i+1):(saving?'Save to ':recall?'Load ':'Play to arm recall · ')+option.textContent;
      b.setAttribute('aria-label',b.title);
    }
  }
  function identity(index){
    const menu=$('pattern');
    menu.selectedIndex=index+1;
    let prefix='';
    if(current>=0&&current<count){
      try{
        const bytes=raw(current);
        if(bytes!==null){
          const same=bytes===HaspeFiles.encode(state);
          if(same)menu.value=label(current);
          prefix=label(current)+(same?'':'*')+' · ';
        }else current=-1;
      }catch{}
    }
    $('phrase').textContent=prefix+state.name.toUpperCase();
  }
  window.addEventListener('storage',e=>{
    if(e.key===null||e.key.startsWith(key(''))){
      updateMenu();surface.showSlots();identity(patternIndexForState());
    }
  });
  return {count,number,raw,write,boot,open,tap,updateMenu,drawPads,identity,
    selected:()=>current,select:i=>{current=i}};
})();
