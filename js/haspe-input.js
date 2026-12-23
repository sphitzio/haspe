// The standalone firmware is a MIDI instrument with chord output. Its pitches include
// the note numbers used as transport and strip buttons by other SMC profiles.
const isHaspe=port=>/^(?:Haspe )?Haspe$/i.test(port?.name?.trim());
const isHaspeConfig=port=>/^(?:Haspe )?Haspe Config$/i.test(port?.name?.trim());

function setupHaspeInput(){
  let last='',count=0,ends=0;
  const show=()=>{
    const enabled=isHaspe(inPort);
    $('midi').classList.toggle('notes',enabled);
    $('midi').classList.toggle('gate',enabled&&!!player.inputVoice);
    $('noteInput').textContent=last?'HASPE · '+last+' · '+count+(count===1?' NOTE':' NOTES'):'HASPE · WAITING FOR NOTES';
    if(enabled&&!player.running)$('position').textContent='HASPE · '+(last||'READY');
  };
  function route(){
    const enabled=isHaspe(inPort);
    last='';count=ends=0;
    $('noteMonitor').hidden=!enabled;
    $('profile').parentElement.hidden=$('mapinfo').hidden=$('mixerLights').hidden=enabled;
    $('followClock').disabled=enabled;
    if(!enabled&&!player.running)$('position').textContent='READY';
    show();
  }
  function receive({data}){
    if(!isHaspe(inPort)||document.hidden||data.length!==3)return;
    const [status,n,v]=data,kind=status&240;
    if(kind===176&&(n===120||n===123)){
      player.endInput();show();return;
    }
    if(kind!==144&&kind!==128)return;
    if(kind===144&&v){
      player.startInput(n,v);
      count++;
      last=label({note:n%12+1},Math.floor(n/12)-1)+' · VEL '+v;
    }else if(player.inputs.has(n)){
      ends++;player.endInput(n);
    }
    show();
  }
  return {route,receive,show,last:()=>last,counts:()=>[count,ends]};
}
