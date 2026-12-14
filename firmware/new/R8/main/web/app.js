const $=s=>document.querySelector(s);
let status=null, photos=[], selected=new Map(), cursor='', more=false, listing=false, previousShot='', lastLive=0, streamActive=false, streamReady=false, streamTimeout=0, streamFallback=false;
const pages=['实时取景','功能菜单','照片回看','设备设置','设备信息'];
const errors=['','未检测到存储卡','存储卡已满','摄像头未连接','照片保存失败','照片读取失败','照片删除失败','预览失败，正在重试'];
const fileUrl=(id,download=false,thumb=false)=>`/api/photo?id=${encodeURI(id)}${download?'&download=1':''}${thumb?'&thumb=1':''}`;
function toast(value){$('#toast').textContent=value;$('#toast').style.display='block';clearTimeout(toast.timer);toast.timer=setTimeout(()=>$('#toast').style.display='none',3000);}
function stopStream(){clearTimeout(streamTimeout);$('#live').removeAttribute('src');streamActive=false;streamReady=false;}
function fallbackStream(reason){
 if(!streamActive)return;
 stopStream();streamFallback=true;lastLive=0;
 $('#view-caption').textContent='视频流'+reason+'，已切换为快照预览';
}
function bytes(n){return n<1024?`${n} B`:n<1048576?`${(n/1024).toFixed(1)} KB`:`${(n/1048576).toFixed(2)} MB`;}
function selectCount(){$('#selected-count').textContent=selected.size;$('#download-selected').disabled=!selected.size;$('#select-page').checked=photos.length>0&&photos.every(p=>selected.has(p.id));}
function updateState(s){
 status=s;$('#dot').classList.add('online');$('#connection').textContent=s.simulation?'本地模拟设备':'已连接相机';
 $('#module').textContent=s.profile===1?'N16R2 / 2 MB PSRAM':s.profile===2?'N16R8 / 8 MB PSRAM':'N16R8 / DRAM';$('#sensor').textContent=s.sensor?`OV${s.sensor}`:'未识别';
 const shouldStream=!s.simulation&&s.wifiActive&&s.camera&&s.page===0&&!s.busy;
 if(shouldStream&&!streamActive&&!streamFallback){
  streamActive=true;streamReady=false;
  const image=$('#live');
  image.onerror=()=>fallbackStream('连接失败');
  image.onload=()=>{streamReady=true;clearTimeout(streamTimeout);};
  image.src=location.protocol+'//'+location.hostname+':81/api/stream.mjpg?ts='+Date.now();
  streamTimeout=setTimeout(()=>fallbackStream('连接超时'),4000);
 }
 else if(!shouldStream){if(streamActive)stopStream();streamFallback=false;}
 $('#status').textContent=s.busy?'正在保存照片':s.loading?'正在读取相册':s.error?errors[s.error]:s.camera?'相机就绪':'等待摄像头';
 $('#page').textContent=pages[s.page]||'相机状态';$('#resolution').textContent=`${s.width} × ${s.height}`;
 $('#quality').textContent=`Q${s.quality}`;$('#fps').textContent=s.simulation?'实板待测':`${Number(s.fps).toFixed(1)} FPS`;
 $('#card').textContent=s.card?'已挂载':'未就绪';$('#wifi').textContent=s.wifiError?'启动失败':s.wifiActive?'已开启':s.wifi?'启动中':'已关闭';
 $('#persist').textContent=s.settingsError?'保存失败，请重试':'自动保存';
 for(const i of [1,2]){$(`#brightness${i}`).textContent=`${s[`led${i}Percent`]}%`;$(`#led${i}`).style.opacity=s[`led${i}`]?Math.max(.1,s[`led${i}Percent`]/100):.08;}
 $('#preview').textContent=`${s.previewWidth} × ${s.previewHeight} / Q${s.previewQuality}`;
 $('#view-caption').textContent=s.simulation?'本地示例画面 · 与相机共用 UI 核心':s.page===0?(streamFallback?'JPEG 快照预览 · MJPEG 视频流不可用':'相机实时 MJPEG 视频流'):'相机已暂停取景';
 if(s.simulation){$('#source-note').textContent='本地上位机预览 · 示例图像；设备操作请在单独的测试台完成。';$('#footer-note').textContent='UI 与设备逻辑共用 C 代码；Wi-Fi 及电气时序仍需实板验证。';}
 else if(s.page!==0||s.busy||!s.camera||!s.wifiActive){streamFallback=false;}
 const shot=`${s.session}/${s.number}/${s.card}/${s.wifiActive}`;if(!s.busy&&previousShot!==shot){previousShot=shot;loadPhotos(true);}
}
async function tick(){
 try{const response=await fetch('/api/state',{cache:'no-store'});if(!response.ok)throw Error();updateState(await response.json());
   if(status.wifiActive&&status.camera&&status.page===0&&!status.busy&&Date.now()-lastLive>(streamFallback?700:2500)){
    lastLive=Date.now();
    if(status.simulation||streamFallback){
     const image=await fetch('/api/preview.jpg?ts='+Date.now(),{cache:'no-store'});
     if(image.ok){const url=URL.createObjectURL(await image.blob());const old=$('#live').src;$('#live').src=url;if(old.startsWith('blob:'))URL.revokeObjectURL(old);if(streamFallback)$('#view-caption').textContent='JPEG 快照预览 · MJPEG 视频流不可用';}
     else if(streamFallback)$('#view-caption').textContent='快照暂不可用（HTTP '+image.status+'），正在重试';
    }
   }
 }catch{$('#dot').classList.remove('online');$('#connection').textContent='连接中断，请检查相机热点';}
 setTimeout(tick,streamFallback?700:1300);
}
function photoCard(photo){
 const article=document.createElement('article');article.className='photo';article.dataset.id=photo.id;
 const label=document.createElement('label'),check=document.createElement('input');check.type='checkbox';check.setAttribute('aria-label',`选择照片 ${photo.id}`);check.checked=selected.has(photo.id);article.classList.toggle('selected',check.checked);
 check.addEventListener('change',()=>{if(check.checked)selected.set(photo.id,photo);else selected.delete(photo.id);article.classList.toggle('selected',check.checked);selectCount();});label.append(check);
 const button=document.createElement('button');button.className='photo-open';button.setAttribute('aria-label',`预览照片 ${photo.id}`);
 const image=document.createElement('img');image.loading='lazy';image.src=fileUrl(photo.id,false,true);image.alt=`照片 ${photo.number}`;
 const info=document.createElement('div');info.className='photo-info';const name=document.createElement('strong');name.textContent=`IMG ${String(photo.number).padStart(6,'0')}`;
 const sub=document.createElement('span');sub.textContent=`批次 ${String(photo.session).padStart(6,'0')} · ${bytes(photo.bytes)}`;info.append(name,sub);button.append(image,info);button.addEventListener('click',()=>showPhoto(photo));
 const foot=document.createElement('div');foot.className='photo-foot';const description=document.createElement('span');description.textContent='JPEG 预览图';const download=document.createElement('a');download.href=fileUrl(photo.id,true);download.download=photo.id.split('/').pop();download.textContent='下载原图 ↓';foot.append(description,download);article.append(label,button,foot);return article;
}
async function loadPhotos(reset=false){
 if(listing)return;
 if(!status?.wifiActive||!status.card){$('#album-error').textContent=!status?.wifiActive?'请在相机设置中开启 Wi-Fi，再连接相机热点。':'请在相机中插入存储卡。';$('#empty').hidden=false;$('#empty').textContent='相册暂不可用。';return;}
 listing=true;$('#album-error').textContent='';
 try{const response=await fetch(`/api/photos${!reset&&cursor?'?before='+cursor:''}`,{cache:'no-store'});if(!response.ok)throw Error(response.status===503?'相机正在访问存储卡，请稍后刷新':'无法读取相册');const result=await response.json();
   if(reset){photos=[];$('#photos').replaceChildren();}
   for(const photo of result.photos){if(!photos.some(p=>p.id===photo.id)){photos.push(photo);$('#photos').append(photoCard(photo));}}
   cursor=result.next||'';more=!!result.more;$('#more').hidden=!more;$('#empty').hidden=photos.length>0;$('#empty').textContent=status&&!status.card?'请在相机中插入存储卡':'还没有照片。使用相机 K4 拍摄后，在这里预览与下载。';$('#photo-count').textContent=`已加载 ${photos.length} 张`;selectCount();
 }catch(error){$('#album-error').textContent=error.message;$('#empty').textContent='相册暂不可用。';}finally{listing=false;}
}
function showPhoto(photo){
 $('#viewer-title').textContent=photo.id;$('#photo-info').textContent=`${bytes(photo.bytes)} · 正在读取预览图`;
 $('#photo-full').src=fileUrl(photo.id,false,true);$('#photo-full').onload=()=>{$('#photo-info').textContent=`${$('#photo-full').naturalWidth} × ${$('#photo-full').naturalHeight} · 预览缩略图 · 原图 ${bytes(photo.bytes)}`;};$('#photo-full').onerror=()=>{$('#photo-info').textContent='照片无法读取，请检查存储卡';};
 $('#download-one').href=fileUrl(photo.id,true);$('#download-one').download=photo.id.split('/').pop();$('#viewer').showModal();
}
$('#close-viewer').addEventListener('click',()=>$('#viewer').close());$('#viewer').addEventListener('click',e=>{if(e.target===$('#viewer'))$('#viewer').close();});
$('#refresh').addEventListener('click',()=>loadPhotos(true));$('#more').addEventListener('click',()=>loadPhotos());
$('#select-page').addEventListener('change',event=>{for(const p of photos){if(event.target.checked)selected.set(p.id,p);else selected.delete(p.id);}document.querySelectorAll('.photo').forEach(card=>{const checked=selected.has(card.dataset.id);card.classList.toggle('selected',checked);card.querySelector('input').checked=checked;});selectCount();});
$('#download-selected').addEventListener('click',async()=>{
 const list=[...selected.values()];$('#download-selected').disabled=true;
 try{for(let i=0;i<list.length;i++){toast(`正在下载 ${i+1} / ${list.length}`);const p=list[i];const r=await fetch(fileUrl(p.id,true));if(!r.ok)throw Error('照片下载失败');const url=URL.createObjectURL(await r.blob());const a=document.createElement('a');a.href=url;a.download=p.id.replace('/','_');a.click();setTimeout(()=>URL.revokeObjectURL(url),10000);await new Promise(resolve=>setTimeout(resolve,400));}toast('下载请求已完成；若浏览器询问，请允许多文件下载。');}catch(error){toast(error.message);}finally{selectCount();}
});
document.querySelectorAll('[data-key]').forEach(button=>button.addEventListener('click',async()=>{
 button.disabled=true;
 try {
  const response=await fetch('/api/key',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({key:Number(button.dataset.key)})});
  if(!response.ok)throw Error(await response.text());
 } catch(error){toast('按键发送失败：'+error.message);} finally{button.disabled=false;}
}));
tick();
