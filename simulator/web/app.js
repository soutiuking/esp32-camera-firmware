const $ = (selector) => document.querySelector(selector);
let previewMode=null;
const frameUrl=()=>'/frame.png'+(previewMode==='st7735'?'?screen=st7735':'');
function screenSize(){const small=previewMode==='st7735';const w=small?160:320,h=small?128:240;const image=$('#screen');const available=$('.screen-bezel').clientWidth-24;const scale=Math.max(1,Math.floor(available/w));image.style.width=`${w*scale}px`;image.style.height=`${h*scale}px`;image.style.aspectRatio=`${w}/${h}`;image.alt=`相机屏幕，${w}乘${h}原生像素`;$('#panel-label').textContent=small?'ST7735 · 160×128':'ST7789 · 320×240';$('#pixel-label').textContent=`实际像素绘制 · ${w}×${h}`;}
let state, sequence = Promise.resolve(), polling = false, lastEvent = -1;
const labels = [ ['菜单','相册','设置','拍照'], ['返回','上移','下移','确认'], ['返回','上一张','下一张','取景'], ['返回','上移','下移','切换'], ['返回','—','—','取景'] ];
function toast(message){const el=$('#toast');el.textContent=message;el.style.display='block';clearTimeout(toast.timer);toast.timer=setTimeout(()=>el.style.display='none',2500);}
function render(next){
  state=next;if(previewMode===null){previewMode=state.screenSmall?'st7735':'st7789';$('#screen-mode').value=previewMode;screenSize();}$('#screen-mode').querySelector('[value=st7735]').disabled=!state.supportsSmallDisplay;document.body.classList.remove('offline');$('#connection').textContent='本地 C 核心已连接';
  $('#mode-label').textContent=state.pageName;
  $('#profile').value=state.profile?'r2':'r8';$('#sensor').value=String(state.sensor);
  $('#device-profile').textContent=state.profile?'N16R2 + 2 MB':'N16R8 / DRAM';
  $('#resolution').textContent=`${state.width} × ${state.height}`;
  $('#quality').textContent=`Q${state.quality}`;
  $('#session').textContent=`${String(state.session).padStart(3,'0')} / ${String(state.number).padStart(4,'0')}`;
  $('#status').textContent=state.busy?'正在保存':state.error?['','未插卡','卡已满','相机断开','写入失败','读取失败'][state.error]:'就绪';
  $('#led1').classList.toggle('on',!!state.led1);$('#led2').classList.toggle('on',!!state.led2);
  for(const i of [1,2])$(`#led${i}`).style.opacity=state[`led${i}`]?state[`led${i}Percent`]/100:.15;
  $('#press-count').textContent=state.presses[3];$('#card-location').textContent=state.virtualCard;
  for(let i=0;i<4;i++)$(`#key-label-${i+1}`).textContent=labels[state.page][i];
  document.querySelector('[data-fault="no_card"]').checked=!state.card;
  document.querySelector('[data-fault="camera"]').checked=!state.camera;
  document.querySelector('[data-fault="full"]').checked=state.full;
  document.querySelector('[data-fault="write"]').checked=state.writeFail;
  const saved=state.events.filter(e=>e.event==='照片已保存').length;
  $('#photo-summary').textContent=state.photos.length?`本次相册扫描：${state.photos.length} 张 JPEG。K2 / K3 切换。`:saved?`本次已保存 ${saved} 张，按 K2 进入相册。`:'按 K4 拍摄第一张，按 K2 浏览照片。';
  const signature=JSON.stringify(state.events);
  if(signature!==lastEvent){lastEvent=signature;$('#events').replaceChildren();for(const item of [...state.events].reverse()){
    const li=document.createElement('li'),time=document.createElement('time'),name=document.createElement('span'),detail=document.createElement('span');
    time.textContent=`${(item.at/1000).toFixed(2)} s`;name.textContent=item.event;detail.className='event-detail';
    detail.textContent=Object.entries(item).filter(([k])=>!['at','event'].includes(k)).map(([k,v])=>`${k}=${v}`).join('  ');
    li.append(time,name,detail);$('#events').append(li);
  }$('#event-count').textContent=`${state.events.length} EVENTS`;}
}
async function request(command){
  const response=await fetch('/api/command',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(command)});
  if(!response.ok)throw new Error(await response.text());
  render(await response.json());await updateFrame();
}
function command(data){sequence=sequence.then(()=>request(data)).catch(error=>toast(`本地操作失败：${error.message}`));return sequence;}
async function updateFrame(){
  const response=await fetch(frameUrl(),{cache:'no-store'});if(!response.ok)throw new Error('无法获取屏幕');
  const url=URL.createObjectURL(await response.blob()),old=$('#screen').src;
  await new Promise((resolve,reject)=>{const img=new Image();img.onload=resolve;img.onerror=reject;img.src=url;});
  $('#screen').src=url;if(old.startsWith('blob:'))URL.revokeObjectURL(old);
}
async function poll(){
  if(polling)return;polling=true;
  try{const response=await fetch('/api/state',{cache:'no-store'});if(!response.ok)throw new Error('HTTP '+response.status);render(await response.json());await updateFrame();}
  catch(error){document.body.classList.add('offline');$('#connection').textContent='未连接，请启动本地服务';}
  finally{polling=false;}
}
function press(key,mode='tap'){
  const button=$(`[data-key="${key}"]`);button.classList.add('pressed');setTimeout(()=>button.classList.remove('pressed'),150);
  return command({command:'key',key,mode});
}
document.querySelectorAll('[data-key]').forEach(button=>button.addEventListener('click',()=>press(Number(button.dataset.key))));
$('#profile').addEventListener('change',event=>command({command:'profile',value:event.target.value}));
$('#sensor').addEventListener('change',event=>command({command:'sensor',value:event.target.value}));
document.querySelectorAll('[data-fault]').forEach(input=>input.addEventListener('change',()=>command({command:'fault',kind:input.dataset.fault,enabled:input.checked})));
$('#bounce').addEventListener('click',()=>press(4,'bounce'));$('#hold').addEventListener('click',()=>press(4,'hold'));
$('#reboot').addEventListener('click',()=>command({command:'reboot'}));
$('#download').addEventListener('click',async()=>{const response=await fetch(frameUrl());const url=URL.createObjectURL(await response.blob());const a=document.createElement('a');a.href=url;a.download=`camera-${state?.pageName||'screen'}-${Date.now()}.png`;a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);});
document.addEventListener('keydown',event=>{
  if(event.repeat||/^(INPUT|SELECT|TEXTAREA)$/.test(event.target.tagName))return;
  const map={Escape:1,'1':1,ArrowLeft:2,ArrowUp:2,'2':2,ArrowRight:3,ArrowDown:3,'3':3,' ':4,Enter:4,'4':4};
  const key=map[event.key];if(key){event.preventDefault();press(key);}
});
poll();setInterval(poll,220);

new ResizeObserver(()=>screenSize()).observe($('.screen-bezel'));
$('#screen-mode').addEventListener('change',async event=>{previewMode=event.target.value;screenSize();await updateFrame();});
