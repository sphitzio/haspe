// A pending endpoint belongs to the panel, never to a saved pattern.
// The same clock drives the on-screen and stock DAW button lights.
function setupLoop(){
  const info=$('loopInfo');
  let anchor=null,timer=null,lit=false,previousSkip='';
  const keyFor=mode=>mode==='mute'?'M':'S';
  const accepts=fn=>fn==='mute'||fn==='hold';
  function light(i,fn,normal){
    return anchor&&(fn==='rec'||(anchor.start===i&&anchor.fn===fn))?lit:normal;
  }
  function blink(){
    if(!anchor)return;
    lit=!lit;
    for(const b of [$('restart'),anchor.button]){
      b.classList.toggle('beat-on',lit);
      b.classList.toggle('beat-off',!lit);
    }
    lamps.sync();
  }
  function render(){
    const l=anchor||state.loop;
    info.hidden=!l;$('length').hidden=!!l;
    if(l){
      info.textContent=keyFor(l.mode)+' '+(l.start+1)+' → '+(anchor?'…':l.end+1)+'  ×';
      info.title=anchor?'Cancel loop selection':'Clear '+(l.mode==='mute'?'mute':'skip')+' loop';
      info.setAttribute('aria-label',info.title);
    }
    const skip=state.loop?.mode==='skip'?state.loop.start+'-'+state.loop.end:'';
    if(previousSkip!==skip){
      // Apply a new path at the next pulse. Do not cut a held note, reset
      // the clock, or change the phase of an M (mute-only) range.
      if(player.running){player.pos=Haspe.cursor();player.queued=null}
      previousSkip=skip;
    }
  }
  function cancel(){
    if(!anchor)return;
    clearInterval(timer);timer=null;
    for(const b of [$('restart'),anchor.button])b.classList.remove('beat-on','beat-off');
    anchor=null;render();lamps.sync();
  }
  function commit(l){
    cancel();
    if(l||state.loop){
      edit();
      if(l)state.loop=l;else delete state.loop;
      state.name='Custom';refresh();
    }
    status(l?(l.mode==='mute'?'Mute outside ':'Skip outside ')+(l.start+1)+' → '+(l.end+1):'Loop cleared');

  }
  function hit(i,fn,shift){
    if(!accepts(fn))return false;
    if(anchor?.fn===fn){
      const {mode,start}=anchor;
      commit(i===start||(start===0&&i===7)?null:{mode,start,end:i});
    }else if(shift){
      cancel();clearArrows();
      const mode=fn==='mute'?'mute':'skip';
      anchor={start:i,mode,fn,button:strips[i].buttons[fn==='mute'?0:1]};
      render();lit=false;blink();timer=setInterval(blink,250);
      status(keyFor(mode)+' '+(i+1)+' · choose last '+keyFor(mode));
    }else return false;
    return true;
  }
  info.onclick=()=>{if(anchor)cancel();else commit(null)};
  return {hit,render,light,cancel,waiting:()=>!!anchor};
}
