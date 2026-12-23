(()=>{
  const bank=$('bank'),title=$('saveName'),write=$('write'),notice=$('notice');
  const {number,raw:read,count}=presets;
  let offset=0;
  const tell=msg=>notice.textContent=msg;
  const name=()=>title.value.trim()||state.name;
  let selected=-1, prior=null, confirmed=null, enabled=true;
  function select(i){
    selected=i;confirmed=null;prior=null;
    for(const [j,btn] of Array.from($('slots').children).entries())btn.setAttribute('aria-pressed',String(i===offset+j));
    try{prior=read(i)}catch{enabled=false}
    write.disabled=!enabled||i<0;
    write.textContent=i<0?'Save':(prior?'Replace ':'Save to ')+number(i);
    if(!enabled)tell('Local storage unavailable. You can still open and save files.');
    else if(i<0)tell('Choose a slot. Open a pattern using its arrow.');
    else tell(prior?'Saving here will replace slot '+number(i)+'.':'Save the current pattern to slot '+number(i)+'.');
  }
  function redraw(){
    const slots=$('slots');slots.replaceChildren();enabled=true;
    $('slotPage').textContent=offset?'More slots 09–16':'Presets 01–08';
    $('moreSlots').textContent=offset?'Presets 01–08':'More slots 09–16';
    let first=-1;
    for(let i=offset;i<offset+count;i++){
      let raw=null,s=null;
      try{raw=read(i)}catch{enabled=false}
      const occupied=raw!==null;
      if(occupied){try{s=HaspeFiles.decode(raw)}catch{/* preserve incompatible slots */}}
      if(!occupied&&first<0)first=i;
      const row=document.createElement('div'),btn=document.createElement('button');
      btn.innerHTML='<b></b><span></span><small></small>';
      btn.firstChild.textContent=number(i);
      btn.children[1].textContent=s?s.name:occupied?'Unreadable':'Empty';
      btn.classList.toggle('empty',!occupied);
      btn.disabled=!enabled||(occupied&&!s);
      btn.onclick=()=>select(i);
      row.append(btn);
      if(s){
        btn.lastChild.textContent=Haspe.total(s)+' P';
        const open=document.createElement('button');
        open.className='load';open.textContent='↗';open.title='Load '+s.name;
        open.setAttribute('aria-label','Load slot '+number(i)+' '+s.name);
        open.onclick=()=>{try{load(HaspeFiles.decode(read(i)),i)}catch{tell('Could not read this pattern.')}};
        row.append(open);
      }
      slots.append(row);
    }
    select(first);
  }
  function load(s,i=-1){
    player.stop();presets.open(i,s);bank.close();status('Loaded '+s.name);
  }
  $('moreSlots').onclick=()=>{offset=offset?0:count;redraw()};
  $('library').onclick=()=>{
    offset=0;title.value=state.name;
    redraw();bank.showModal();title.focus();title.select();
  };
  title.oninput=()=>{if(confirmed){confirmed=null;select(selected)}};
  write.onclick=()=>{
    if(selected<0||!enabled)return;
    try{
      if(read(selected)!==prior){redraw();tell('Slot changed in another window. Select a slot again.');return}
      const pattern={...state,name:name()}, bytes=HaspeFiles.encode(pattern);
      if(prior&&confirmed!==bytes){
        confirmed=bytes;write.textContent='Confirm '+number(selected);
        tell('Click Confirm to replace '+HaspeFiles.decode(prior).name+'.');return;
      }
      presets.write(selected,bytes);
      if(state.name!==pattern.name){edit();state.name=pattern.name}
      presets.updateMenu();refresh();
      const index=selected;redraw();tell('Saved '+pattern.name+' to '+number(index)+'.');
    }catch{tell('Unable to save this slot. Save a .haspe file instead.')}
  };
  $('openFile').onclick=()=>$('importer').click();
  $('importer').onchange=async e=>{
    const file=e.target.files[0];e.target.value='';if(!file)return;
    try{if(file.size>16384)throw Error();load(HaspeFiles.decode(await file.text()))}
    catch{tell('Invalid or unsupported pattern file. Your pattern is unchanged.')}
  };
  function download(ext,bytes){
    const file=name().replace(/[^\p{L}\p{N} _-]/gu,'_')+ext;
    const link=document.createElement('a');
    link.download=file;link.href=URL.createObjectURL(new Blob([bytes],{type:ext==='.mid'?'audio/midi':'application/octet-stream'}));
    link.click();setTimeout(()=>URL.revokeObjectURL(link.href),5000);
  }
  $('saveFile').onclick=()=>download('.haspe',new TextEncoder().encode(HaspeFiles.encode({...state,name:name()})));
  $('midiFile').onclick=()=>download('.mid',HaspeFiles.midi(state,player.channel));
})();
