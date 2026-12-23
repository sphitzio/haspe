// Keep the product link on the current host in preview and offline mode.
if(parent!==window)document.querySelector('.brand a').href='./';
// Keep SHIFT available on a small screen. Move the real control so its gestures stay identical.
const sized=matchMedia('(max-width:600px)');
function dockShift(){
  (sized.matches?document.querySelector('.ports'):document.querySelector('.utility')).append($('shiftInfo'));
}
sized.addEventListener('change',dockShift);
dockShift();
if(parent!==window){
  document.body.classList.add('embedded');
  const signal=msg=>parent.postMessage(msg,location.origin==='null'?'*':location.origin);
  const report=()=>signal('haspe:audio');
  const showDialog=new MutationObserver(()=>{
    if(document.querySelector('dialog[open]'))signal('haspe:dialog');
  });
  for(const dialog of document.querySelectorAll('dialog'))showDialog.observe(dialog,{attributes:true,attributeFilter:['open']});
  // Only signal an actual start. A scroll or a visit to the panel should not cut off the guide.
  new MutationObserver(()=>{if(player.running||player.solo!=null)report()})
    .observe($('play'),{attributes:true,attributeFilter:['aria-pressed']});
  const hit=player.hit.bind(player);
  player.hit=(...args)=>{if(!player.running&&player.solo==null)report();return hit(...args)};
  addEventListener('message',e=>{
    if(e.source!==parent||e.origin!==location.origin||e.data!=='haspe:stop')return;
    if(player.running||player.solo!=null||player.voices.size)player.stop();
  });
}
