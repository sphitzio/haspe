// Web Audio is the clock. DOM repaints never advance the sequencer.
class Player {
  constructor(read,change){
    this.read=read; this.change=change; this.volume=.37; this.channel=0;
    this.output=null; this.sendClock=false; this.follow=false; this.tone='Reed';
    this.running=false; this.lights=[]; this.voices=new Set(); this.sent=new Set();
    this.inputs=new Map();this.session=0;this.queued=null;
  }
  async enable(){
    if(!this.ctx){
      const c=this.ctx=new AudioContext({latencyHint:'interactive'});
      this.master=c.createGain(); this.master.gain.value=this.volume;
      this.master.connect(c.destination);
    }
    if(this.ctx.state!=='running')await this.ctx.resume();
  }
  level(value){
    this.volume=value;
    if(this.master)this.master.gain.setTargetAtTime(value,this.ctx.currentTime,.008);
  }
  midi(bytes,time){
    if(!this.output)return;
    const at=performance.now()+Math.max(0,(time-this.ctx.currentTime)*1000);
    try{this.output.send(bytes,at)}
    catch(e){this.output=null; this.change('MIDI disconnected')}
  }
  // Three audition voices. A short release smooths each gate edge.
  trigger(note,t,gate,velocity=100){
    const c=this.ctx, amp=c.createGain(), filter=c.createBiquadFilter();
    const hz=440*Math.pow(2,(note-69)/12);
    const bass=this.tone==='Bass', glass=this.tone==='Glass';
    const oscillators=[];
    for(const [type,multiple,level] of (bass?[['sawtooth',.5,.46],['sine',.25,.67]]:
        glass?[['sine',1,.9],['sine',2.006,.21],['sine',3.98,.115]]:
        [['sawtooth',1,.32],['triangle',1.004,.43],['sine',.5,.38]])){
      const o=c.createOscillator(),g=c.createGain();
      o.type=type; o.frequency.value=hz*multiple;g.gain.value=level;
      o.connect(g).connect(filter);o.start(t);oscillators.push(o);
    }
    filter.type='lowpass';filter.Q.value=bass?3:1.1;
    filter.frequency.setValueAtTime(Math.min(13500,hz*(glass?8:7)+580),t);
    filter.frequency.exponentialRampToValueAtTime(Math.max(120,hz*(glass?2.5:bass?.75:1.3)),t+.21);
    filter.connect(amp).connect(this.master);
    amp.gain.setValueAtTime(0,t);
    amp.gain.linearRampToValueAtTime(.68*(velocity/100),t+Math.min(.004,gate?gate*.5:.004));
    amp.gain.setTargetAtTime(.38*(velocity/100),t+.009,.07);
    const v={amp,oscillators,t,gate,stopped:false};
    this.voices.add(v);
    oscillators[0].onended=()=>{this.voices.delete(v);amp.disconnect();filter.disconnect()};
    if(gate)this.release(v,t+gate);
    return v;
  }
  release(v,t,force=false){
    if(!v || (v.stopped&&!force))return;
    const tail=force?.005:Math.min(this.tone==='Glass'?.075:.022,v.gate&&v.gate<.025?v.gate*.8:Infinity);
    const when=Math.max(v.t,t);
    const gain=v.amp.gain;
    if(force&&v.t>=t){gain.cancelScheduledValues(v.t);gain.setValueAtTime(0,v.t)}
    else{
      if(gain.cancelAndHoldAtTime)gain.cancelAndHoldAtTime(when);
      else gain.cancelScheduledValues(when);
      gain.setTargetAtTime(0,when,tail);
    }
    for(const o of v.oscillators) o.stop(when+tail*6);
    v.stopped=true;
  }
  // A live Haspe note has its own lifetime. Keep it out of the sequencer's
  // sustain slot and MIDI output queue, including when both play together.
  startInput(note,velocity){
    if(!this.ctx)return;
    this.endInput(note);
    const voice=this.trigger(note,this.ctx.currentTime,0,velocity);
    this.inputs.set(note,voice);
    this.inputVoice={note,voice};
  }
  endInput(note){
    for(const [n,voice] of this.inputs)if(note===undefined||note===n){
      this.release(voice,this.ctx.currentTime);this.inputs.delete(n);
    }
    const last=[...this.inputs].at(-1);
    this.inputVoice=last?{note:last[0],voice:last[1]}:null;
  }
  endHeld(t){
    if(!this.held)return;
    for(const [note,voice] of this.held.voices){
      this.release(voice,t);
      this.midi([128+this.channel,note,0],t);
    }
    this.held=null;
  }
  hit(n,t,gate,velocity=100,chord=0,strum=0,delay=0,span=gate){
    const voices=[],events=[];
    for(const [pitch,offset,end] of Haspe.voicing(n,chord,strum,delay,span,gate||span)){
      voices.push([pitch,this.trigger(pitch,t+offset,gate?end-offset:0,velocity)]);
      if(this.output){
        this.sent.add(pitch);
        events.push([offset,144,pitch,velocity]);
        if(gate)events.push([end,128,pitch,0]);
      }
    }
    // Short gates can release the first key before the second one sounds.
    events.sort((a,b)=>a[0]-b[0]);
    for(const [offset,status,pitch,v] of events)this.midi([status+this.channel,pitch,v],t+offset);
    if(!gate)this.held={note:n,chord,voices};
  }
  async audition(n,velocity=100,chord=0,strum=0){
    if(this.running||n<0)return;
    const id=this.session;
    await this.enable();if(id!==this.session||this.running)return;
    this.silence();this.hit(n,this.ctx.currentTime+.004,.17,velocity,chord,strum);
  }
  silence(includeInput=false){
    if(!this.ctx)return;
    const now=this.ctx.currentTime;
    this.held=null;
    if(includeInput){this.inputVoice=null;this.inputs.clear()}
    const incoming=new Set(this.inputs.values());
    for(const v of this.voices)if(!incoming.has(v))this.release(v,now,true);
    if(this.output){
      try{this.output.clear()}catch(e){}
      for(const n of this.sent)this.midi([128+this.channel,n,0],now);
    }
    this.sent.clear();
  }
  jump(i){
    if(this.running&&Number.isInteger(i)&&i>=0&&i<8)this.queued=i;
  }
  async previewStage(i){
    if(this.running||this.solo===i)return;
    this.endPreview();
    this.solo=i;
    const id=++this.session;
    await this.enable();
    if(id!==this.session||this.running||this.solo!==i)return;
    this.silence();this.reset();this.next=this.ctx.currentTime+.006;
    this.pump();
    if(this.solo===i)this.interval=setInterval(()=>this.pump(),6);
  }
  endPreview(){
    if(this.solo==null)return;
    this.solo=null;this.session++;clearInterval(this.interval);
    this.silence();this.lights=[];this.burst=null;this.change();
  }
  pulse(t,clocked=false){
    const pattern=this.read(),i=this.solo;
    const s=i==null?pattern:{...pattern,direction:'forward',loop:{mode:'skip',start:i,end:i}};
    const a=Haspe.advance(s,this.pos,this.queued);
    this.queued=null;
    if(!a){
      this.endHeld(t);this.burst=null;
      this.lights.push({silent:true,t});
      if(this.lights.length>64)this.lights.shift();
      return Haspe.divisions[s.division];
    }
    const ticks=Haspe.stageTicks[Haspe.divisionAt(s,a.stage)],period=this.follow&&this.solo==null?this.extPeriod:60/(s.bpm*24);
    if(this.held&&(!a.hold||a.sub===0||a.note!==this.held.note||(a.chord||0)!==this.held.chord))this.endHeld(t);
    this.burst=null;
    if(a.attack||(a.hold&&!this.held)){
      const spacing=ticks*period/a.ratchet;
      const gate=a.hold?0:Haspe.gateTime(spacing,a.gate);
      this.hit(a.note,t,gate,a.velocity,a.chord,a.strum,a.delay,spacing);
      if(a.ratchet>1){
        if(clocked)this.burst={stage:a.stage,seed:a.hitSeed,note:a.note,units:Math.round(ticks*20),rate:a.ratchet,next:1,gate:a.gate,velocity:a.velocity,chord:a.chord,strum:a.strum,delay:a.delay};
        else for(let i=1;i<a.ratchet;i++)if(Haspe.ratchetPass(a.hitSeed,i,Haspe.layerValue(s.steps[a.stage],4)))this.hit(a.note,t+i*spacing,gate,a.velocity,a.chord,a.strum,a.delay,spacing);
      }
    }
    this.lights.push({...a,t,ticks});
    if(this.lights.length>64)this.lights.shift();
    return ticks;
  }
  tick(t){
    if(this.solo==null&&this.sendClock&&!this.follow)this.midi([248],t);
    // Integer twentieths of a MIDI tick represent every stage division,
    // including dotted 64ths and quintuplets, without drift.
    const half=this.follow&&this.solo==null?this.extPeriod/2:60/(this.read().bpm*48);
    for(let j=0;j<20;){
      const now=t+(j/10)*half;
      if(this.countdown===0)this.countdown=Math.round(20*this.pulse(now,true));
      // Preserve half-clock arithmetic for legacy timing, splitting
      // the interval only where a shorter or fractional pulse ends.
      const span=Math.min(10-j%10,this.countdown);
      const b=this.burst;
      if(b){
        const elapsed=(b.units-this.countdown)/10,halves=b.units/10;
        while(b.next<b.rate&&b.next*b.units<(elapsed*10+span)*b.rate){
          const hit=b.next++,offset=hit*halves/b.rate-elapsed;
          if(!Haspe.ratchetPass(b.seed,hit,Haspe.layerValue(this.read().steps[b.stage],4)))continue;
          const spacing=half*halves/b.rate;
          this.hit(b.note,t+(j/10+offset)*half,Haspe.gateTime(spacing,b.gate),b.velocity,b.chord,b.strum,b.delay,spacing);
        }
      }
      this.countdown-=span;j+=span;
    }
  }
  pump(){
    if(this.solo==null&&(!this.running||this.follow))return;
    const now=this.ctx.currentTime;
    // Never emit a burst of missed MIDI events after the laptop wakes.
    if(now-this.next>.075){this.stop();this.change('Clock interrupted · press play');return}
    while(this.next<now+(this.solo==null?.038:.016)){
      this.tick(this.next);
      this.next+=60/(this.read().bpm*24);
    }
  }
  reset(){
    this.queued=null;this.burst=null;this.pos=Haspe.cursor();this.countdown=0;this.lights=[];this.last=null;
    this.extPeriod=60/(24*this.read().bpm);
  }
  async play(){
    this.endPreview();
    if(this.running)return;
    const id=++this.session;await this.enable();
    if(id!==this.session)return;
    this.silence();this.reset();this.running=true;this.change();
    if(this.follow)return;
    this.next=this.ctx.currentTime+.015;
    if(this.sendClock)this.midi([250],this.next);
    this.pump();if(this.running)this.interval=setInterval(()=>this.pump(),9);
  }
  receive(status){
    if(!this.follow||!this.ctx)return;
    if(status===252){this.stop();return}
    if(status===250||status===251){
      this.stop();this.reset();this.running=true;this.change();return;
    }
    if(status!==248||!this.running)return;
    const now=this.ctx.currentTime;
    if(this.last!==null){
      const dt=now-this.last;
      if(dt>.005&&dt<.09)this.extPeriod=.85*this.extPeriod+.15*dt;
    }
    this.last=now;
    clearTimeout(this.watchdog);
    this.watchdog=setTimeout(()=>{this.stop();this.change('External clock lost')},500);
    this.tick(now+.003);
  }
  stop(){
    this.endPreview();
    this.queued=null;this.session++;clearTimeout(this.watchdog);clearInterval(this.interval);
    this.silence(true);
    if(this.ctx&&this.running&&this.sendClock&&!this.follow)this.midi([252],this.ctx.currentTime);
    this.running=false;this.lights=[];this.change();
  }
}
