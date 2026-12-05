const $ = (selector) => document.querySelector(selector);
let previewMode=null;
let state, sequence=Promise.resolve(), polling=false, lastEvent=-1, lastScreen=0, lastPhotos=0;
let remotePhotoCursor='', remoteHasMore=false, remotePhotoCount=0;
let remoteViewSource=localStorage.getItem('cameraViewSourceV2')||'composite';
const labels=[['菜单','相册','设置','拍照'],['返回','上移','下移','确认'],['返回','上一张','下一张','取景'],['返回','上移','下移','切换'],['返回','—','—','取景']];
function toast(message){const el=$('#toast');el.textContent=message;el.style.display='block';clearTimeout(toast.timer);toast.timer=setTimeout(()=>el.style.display='none',2800);}
function screenSize(width,height){
  const small=previewMode==='st7735',w=width||(small?160:320),h=height||(small?128:240);
  const image=$('#screen'),available=$('.screen-bezel').clientWidth-24,scale=Math.max(1,Math.floor(available/w));
  image.style.width=(w*scale)+'px';image.style.height=(h*scale)+'px';image.style.aspectRatio=w+'/'+h;
  image.alt='相机屏幕，'+w+'乘'+h+'原生像素';$('#panel-label').textContent=small?'ST7735 · 160×128':'LCD 实际像素 · '+w+'×'+h;
  $('#pixel-label').textContent=(document.body.classList.contains('remote-mode')?'MCU 写屏镜像':'实际像素绘制')+' · '+w+'×'+h;
}
function setRemoteFrameLabel(source){
  const camera=source==='camera';
  const composite=source==='composite';
  $('#stage-kind').textContent=composite?'01 / VIRTUAL LCD':camera?'01 / LIVE CAMERA':'01 / LCD PIXEL MIRROR';
  $('#render-source').textContent=composite?'相机 JPEG + 固件共用 UI':'OV'+(state?.sensor||'3660')+' JPEG 直传';
  $('#pixel-label').textContent=composite?'无实体屏幕 · 模拟 ST7735 显示 · 160×128':camera?'摄像头实时画面 · Wi-Fi JPEG':'读取物理 LCD 像素';
}
function setMode(mode){
  const host=mode==='host';$('#operation-mode').value=host?'host':'simulator';
  document.body.classList.toggle('remote-mode',host);
  $('#host-help').textContent=host?'电脑需先连接相机热点 S3-CAMERA（密码 camera-s3）。点击“连接相机”后可查看真实 LCD 和远程按键。':'本地虚拟相机和虚拟 SD 卡，不会访问实体设备。';
  if(!host){previewMode=null;$('#screen').src='/frame.png';screenSize();}
}
function render(next){
  state=next;
  const remote=!!next.remote;
  document.body.classList.toggle('remote-mode',remote);
  document.body.classList.remove('offline');
  $('#connection').textContent=remote?'Wi‑Fi 已连接 · '+next.remoteBase:'本地 C 核心已连接';
  $('#stage-kind').textContent=remote?'01 / LCD PIXEL MIRROR':'01 / DEVICE PREVIEW';
  $('#render-source').textContent=remote?'MCU RGB565 写屏数据':'共享固件 UI 核心';
  $('#mode-label').textContent=next.pageName||'取景';
  if(!remote){
    if(previewMode===null){previewMode=next.screenSmall?'st7735':'st7789';$('#screen-mode').value=previewMode;screenSize();}
    $('#screen-mode').querySelector('[value=st7735]').disabled=!next.supportsSmallDisplay;
    $('#profile').value=next.profile?'r2':'r8';$('#sensor').value=String(next.sensor);
    $('#device-profile').textContent=next.profile?'N16R2 + 2 MB':'N16R8 / DRAM';
    $('#resolution').textContent=next.width+' × '+next.height;
    $('#quality').textContent='Q'+next.quality;
    $('#session').textContent=String(next.session).padStart(3,'0')+' / '+String(next.number).padStart(4,'0');
    $('#status').textContent=next.busy?(next.page===2?'正在删除':'正在保存'):next.error?['','未插卡','卡已满','相机断开','写入失败','读取失败','删除失败','预览失败重试'][next.error]:'就绪';
    $('#led1').classList.toggle('on',!!next.led1);$('#led2').classList.toggle('on',!!next.led2);
    for(const i of [1,2])document.getElementById('led'+i).style.opacity=next['led'+i]?next['led'+i+'Percent']/100:.15;
    $('#press-count').textContent=next.presses[3];$('#card-location').textContent=next.virtualCard;
    const localLabels=next.rotationFixed&&next.page===2?(next.selected===1?['取消','取消','取消','确认删除']:['返回','上一张','下一张',next.photoCount?'删除':'取景']):labels[next.page];
    for(let i=0;i<4;i++)document.getElementById('key-label-'+(i+1)).textContent=localLabels[i];
    document.querySelector('[data-fault="no_card"]').checked=!next.card;
    document.querySelector('[data-fault="camera"]').checked=!next.camera;
    document.querySelector('[data-fault="full"]').checked=next.full;
    document.querySelector('[data-fault="write"]').checked=next.writeFail;
    const saved=next.events.filter(e=>e.event==='照片已保存').length;
    $('#photo-summary').textContent=next.photos.length?'本次相册扫描：'+next.photos.length+' 张 JPEG。K2 / K3 切换。':saved?'本次已保存 '+saved+' 张，按 K2 进入相册。':'按 K4 拍摄第一张，按 K2 浏览照片。';
    const signature=JSON.stringify(next.events);
    if(signature!==lastEvent){lastEvent=signature;$('#events').replaceChildren();for(const item of [...next.events].reverse()){
      const li=document.createElement('li'),time=document.createElement('time'),name=document.createElement('span'),detail=document.createElement('span');
      time.textContent=(item.at/1000).toFixed(2)+' s';name.textContent=item.event;detail.className='event-detail';
      detail.textContent=Object.entries(item).filter(([k])=>!['at','event'].includes(k)).map(([k,v])=>k+'='+v).join('  ');
      li.append(time,name,detail);$('#events').append(li);
    }$('#event-count').textContent=next.events.length+' EVENTS';}
    return;
  }
  $('#host-view-source').value=remoteViewSource;
  $('#device-profile').textContent='N16R8 · OV'+(next.sensor||'----');
  $('#resolution').textContent=next.width+' × '+next.height;
  $('#quality').textContent='Q'+next.quality;
  $('#session').textContent=String(next.session).padStart(3,'0')+' / '+String(next.number).padStart(4,'0');
  $('#status').textContent=next.busy?(next.page===2?'正在删除':'正在拍摄 / 写卡'):next.error?['','未插入 SD 卡','SD 卡已满','摄像头错误','写卡失败','读取失败','删除失败','预览失败重试'][next.error]:(next.card?'已就绪':'未检测到 SD 卡');
  $('#led1').classList.toggle('on',!!next.led1);$('#led2').classList.toggle('on',!!next.led2);
  const remoteLabels=next.rotationFixed&&next.page===2?(next.selected===1?['取消','取消','取消','确认删除']:['返回','上一张','下一张',next.photoCount?'删除':'取景']):(labels[next.page]||labels[0]);
  for(let i=0;i<4;i++)document.getElementById('key-label-'+(i+1)).textContent=remoteLabels[i];
  $('#remote-status').textContent=(next.camera?'摄像头在线':'摄像头离线')+' · '+(next.card?'SD 卡已挂载':'未检测到 SD 卡')+' · Wi‑Fi '+(next.wifiActive?'开启':'关闭')+' · FPS '+Number(next.fps||0).toFixed(1);
  $('#photo-summary').textContent='设备页面：'+next.pageName+'。电脑按键将作为 K1–K4 请求送入设备按键队列。';
  $('#press-count').textContent='—';$('#card-location').textContent='相机 SD 卡';
  $('#event-count').textContent='DEVICE STATUS';$('#events').replaceChildren();
  const li=document.createElement('li');li.textContent=remoteViewSource==='camera'?'直接显示相机 JPEG 预览，不依赖 LCD 是否连接。':'读取 MCU 实际发往 LCD 的 RGB565 像素。';$('#events').append(li);
  setRemoteFrameLabel(remoteViewSource);
}
async function request(command){
  const response=await fetch('/api/command',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(command)});
  if(!response.ok)throw new Error(await response.text());render(await response.json());await updateFrame();
}
function command(data){sequence=sequence.then(()=>request(data)).catch(error=>toast('模拟操作失败：'+error.message));return sequence;}
async function updateFrame(){
  if(document.body.classList.contains('remote-mode'))return;
  const response=await fetch(frameUrl(),{cache:'no-store'});if(!response.ok)throw new Error('无法获取屏幕');
  const url=URL.createObjectURL(await response.blob()),old=$('#screen').src;
  await new Promise((resolve,reject)=>{const img=new Image();img.onload=resolve;img.onerror=reject;img.src=url;});
  $('#screen').src=url;if(old.startsWith('blob:'))URL.revokeObjectURL(old);
}
async function updateRemoteScreen(){
  const response=await fetch('/api/remote/screen.png?ts='+Date.now(),{cache:'no-store'});
  if(!response.ok)throw new Error(await response.text());
  const url=URL.createObjectURL(await response.blob()),old=$('#screen').src;
  await new Promise((resolve,reject)=>{const image=new Image();image.onload=()=>{screenSize(image.naturalWidth,image.naturalHeight);resolve();};image.onerror=reject;image.src=url;});
  $('#screen').src=url;if(old.startsWith('blob:'))URL.revokeObjectURL(old);
}
async function updateRemoteCamera(){
  const response=await fetch('/api/remote/preview.jpg?ts='+Date.now(),{cache:'no-store'});
  if(!response.ok)throw new Error(await response.text()||('摄像头预览不可用（HTTP '+response.status+'）'));
  const url=URL.createObjectURL(await response.blob()),old=$('#screen').src;
  await new Promise((resolve,reject)=>{const image=new Image();image.onload=()=>{screenSize(image.naturalWidth,image.naturalHeight);resolve();};image.onerror=()=>reject(new Error('相机返回的 JPEG 无法解码'));image.src=url;});
  $('#screen').src=url;if(old.startsWith('blob:'))URL.revokeObjectURL(old);
}
async function updateRemoteComposite(){
  const response=await fetch('/api/remote/composite.png?ts='+Date.now(),{cache:'no-store'});
  if(!response.ok)throw new Error(await response.text()||('虚拟屏幕帧不可用（HTTP '+response.status+'）'));
  const url=URL.createObjectURL(await response.blob()),old=$('#screen').src;
  await new Promise((resolve,reject)=>{const image=new Image();image.onload=()=>{screenSize(image.naturalWidth,image.naturalHeight);resolve();};image.onerror=()=>reject(new Error('虚拟屏幕图像无法解码'));image.src=url;});
  $('#screen').src=url;if(old.startsWith('blob:'))URL.revokeObjectURL(old);
}
async function poll(){
  if(polling)return;polling=true;
  try{
    const remote=$('#operation-mode').value==='host';
    const response=await fetch(remote?'/api/remote/state':'/api/state',{cache:'no-store'});
    if(!response.ok)throw new Error(await response.text()||('HTTP '+response.status));
    const next=await response.json();render(next);
    if(remote&&Date.now()-lastScreen>0){
      try{
        if(remoteViewSource==='camera')await updateRemoteCamera();
        else if(remoteViewSource==='composite')await updateRemoteComposite();
        else await updateRemoteScreen();
        lastScreen=Date.now();setRemoteFrameLabel(remoteViewSource);
      }catch(error){
        $('#screen').src='data:image/svg+xml,'+encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" width="640" height="480"><rect width="100%" height="100%" fill="#080e0d"/><text x="50%" y="46%" fill="#e9eee2" text-anchor="middle" font-size="20">摄像头画面暂不可用</text><text x="50%" y="54%" fill="#9fa994" text-anchor="middle" font-size="14">'+String(error.message).replace(/[<&>]/g,' ')+'</text></svg>');
        $('#pixel-label').textContent='没有使用模拟背景 · '+String(error.message).slice(0,120);
      }
    }
    else if(!remote)await updateFrame();
  }catch(error){
    document.body.classList.add('offline');
    $('#connection').textContent=$('#operation-mode').value==='host'?'未连接相机 · 检查热点与地址':'未连接，请启动本地服务';
  }finally{polling=false;}
}
let remoteConnected=false;
async function postJson(path,data){
  const response=await fetch(path,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(data)});
  const content=await response.text();if(!response.ok)throw new Error(content||('HTTP '+response.status));
  return content?JSON.parse(content):{};
}
async function connectCamera(){
  const url=$('#camera-address').value.trim();
  try{
    const next=await postJson('/api/remote/connect',{url});remoteConnected=true;lastScreen=0;lastPhotos=0;
    localStorage.setItem('cameraHostUrl',url);render(next);$('#connect-camera').textContent='已连接';
    try{await refreshPhotos(true);}catch(error){toast('相机已连接，但相册暂不可用：'+error.message);}
    try{await updateRemoteScreen();}catch(error){toast('相机已连接，但屏幕镜像暂不可用：'+error.message);}
    toast('相机已连接，K1–K4 可远程操作');
  }catch(error){remoteConnected=false;toast('连接失败：'+error.message);}
}
async function disconnectCamera(){
  try{await postJson('/api/remote/disconnect',{});}catch{}
  remoteConnected=false;remotePhotoCursor='';remoteHasMore=false;$('#remote-photo-list').replaceChildren();
  $('#connect-camera').textContent='连接相机';$('#remote-status').textContent='未连接。请先连接相机热点。';
}
async function sendRemoteKey(key){
  if(!remoteConnected){toast('请先连接相机热点并点击“连接相机”');return;}
  try{
    await postJson('/api/remote/key',{key});
    if(key===4&&state&&state.page===0)setTimeout(()=>refreshPhotos(true).catch(()=>{}),2200);
  }catch(error){toast('K'+key+' 发送失败：'+error.message);}
}
async function refreshPhotos(reset=true){
  if(!remoteConnected)return;
  if(reset){remotePhotoCursor='';remoteHasMore=false;remotePhotoCount=0;$('#remote-photo-list').replaceChildren();}
  const url='/api/remote/photos'+(remotePhotoCursor?'?before='+encodeURIComponent(remotePhotoCursor):'');
  const response=await fetch(url,{cache:'no-store'});if(!response.ok)throw new Error(await response.text()||('HTTP '+response.status));
  const page=await response.json();remoteHasMore=!!page.more;remotePhotoCursor=page.next||'';
  for(const photo of page.photos||[]){
    const row=document.createElement('div');row.className='remote-photo';
    const preview=document.createElement('a');preview.href='/api/remote/photo?id='+encodeURIComponent(photo.id);preview.target='_blank';preview.rel='noopener';
    const image=document.createElement('img');image.loading='lazy';image.src=preview.href;image.alt=photo.id;preview.append(image);
    const details=document.createElement('div'),name=document.createElement('div'),meta=document.createElement('div');
    name.className='remote-photo-name';name.textContent=photo.id.split('/').pop();
    meta.className='remote-photo-meta';meta.textContent=Math.ceil(photo.bytes/1024)+' KiB · 批次 '+photo.session;details.append(name,meta);
    const download=document.createElement('a');download.href='/api/remote/photo?id='+encodeURIComponent(photo.id)+'&download=1';
    const button=document.createElement('button');button.type='button';button.textContent='下载';download.append(button);
    row.append(preview,details,download);$('#remote-photo-list').append(row);remotePhotoCount++;
  }
  $('#load-more-photos').classList.toggle('visible',remoteHasMore);
  if(!remotePhotoCount)$('#remote-photo-list').innerHTML='<span class="helper">SD 卡中没有可显示的照片。</span>';
  lastPhotos=Date.now();
}
function press(key,mode='tap'){
  const button=document.querySelector('[data-key="'+key+'"]');button.classList.add('pressed');setTimeout(()=>button.classList.remove('pressed'),150);
  if($('#operation-mode').value==='host')return sendRemoteKey(key);
  return command({command:'key',key,mode});
}
$('#operation-mode').value=localStorage.getItem('cameraHostMode')||'simulator';
$('#camera-address').value=localStorage.getItem('cameraHostUrl')||'http://192.168.4.1';
setMode($('#operation-mode').value);
$('#operation-mode').addEventListener('change',event=>{
  localStorage.setItem('cameraHostMode',event.target.value);setMode(event.target.value);
  if(event.target.value==='host'){poll();}else{disconnectCamera();poll();}
});
$('#connect-camera').addEventListener('click',connectCamera);
$('#host-view-source').value=remoteViewSource;
$('#host-view-source').addEventListener('change',event=>{remoteViewSource=event.target.value;localStorage.setItem('cameraViewSourceV2',remoteViewSource);lastScreen=0;setRemoteFrameLabel(remoteViewSource);});
$('#refresh-photos').addEventListener('click',()=>refreshPhotos(true).catch(error=>toast('相册读取失败：'+error.message)));
$('#load-more-photos').addEventListener('click',()=>refreshPhotos(false).catch(error=>toast('读取更多照片失败：'+error.message)));
document.querySelectorAll('[data-key]').forEach(button=>button.addEventListener('click',()=>press(Number(button.dataset.key))));
$('#profile').addEventListener('change',event=>command({command:'profile',value:event.target.value}));
$('#sensor').addEventListener('change',event=>command({command:'sensor',value:event.target.value}));
document.querySelectorAll('[data-fault]').forEach(input=>input.addEventListener('change',()=>command({command:'fault',kind:input.dataset.fault,enabled:input.checked})));
$('#bounce').addEventListener('click',()=>press(4,'bounce'));$('#hold').addEventListener('click',()=>press(4,'hold'));
$('#reboot').addEventListener('click',()=>command({command:'reboot'}));
$('#download').addEventListener('click',async()=>{
  const remote=$('#operation-mode').value==='host',url=remote?(remoteViewSource==='camera'?'/api/remote/preview.jpg':remoteViewSource==='composite'?'/api/remote/composite.png':'/api/remote/screen.png'):frameUrl();
  try{const response=await fetch(url,{cache:'no-store'});if(!response.ok)throw new Error(await response.text());
    const object=URL.createObjectURL(await response.blob()),a=document.createElement('a');
    a.href=object;a.download='camera-screen-'+Date.now()+(remote&&remoteViewSource==='camera'?'.jpg':'.png');a.click();setTimeout(()=>URL.revokeObjectURL(object),1000);
  }catch(error){toast('导出失败：'+error.message);}
});
document.addEventListener('keydown',event=>{
  if(event.repeat||/^(INPUT|SELECT|TEXTAREA)$/.test(event.target.tagName))return;
  const map={Escape:1,'1':1,ArrowLeft:2,ArrowUp:2,'2':2,ArrowRight:3,ArrowDown:3,'3':3,' ':4,Enter:4,'4':4};
  const key=map[event.key];if(key){event.preventDefault();press(key);}
});
poll();setInterval(poll,80);
new ResizeObserver(()=>screenSize()).observe($('.screen-bezel'));
$('#screen-mode').addEventListener('change',async event=>{previewMode=event.target.value;screenSize();await updateFrame();});
