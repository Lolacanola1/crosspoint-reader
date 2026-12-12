#pragma once
// The page the iPhone opens from the X4's own Wi-Fi (XtezPhotoDrop.cpp).
// Everything runs in Safari: the photo is cropped to 480x800, turned to gray,
// auto-levelled, dithered to the X4's four gray levels and packed as a 4-bit
// BMP, so the X4 only has to save it. Nothing is sent anywhere else.

namespace xtez {

inline constexpr const char kPhotoPage[] = R"XTEZ(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>XT-EZ Photo</title>
<style>
body{font-family:-apple-system,system-ui,sans-serif;margin:0;padding:16px;background:#f2f2f2;color:#111;text-align:center}
h1{font-size:22px;margin:4px 0 2px}p{margin:6px 0;color:#444;font-size:15px}
.pick{display:block;background:#111;color:#fff;border-radius:14px;padding:18px;font-size:19px;font-weight:600;margin:14px 0}
.pick input{display:none}
canvas{width:240px;height:400px;border:1px solid #999;border-radius:8px;background:#fff;margin:8px auto;display:block;touch-action:none}
.row{display:flex;gap:8px;justify-content:center;margin:8px 0}
button{font-size:16px;padding:12px 14px;border-radius:10px;border:1px solid #888;background:#fff;color:#111;flex:1}
button.go{background:#111;color:#fff;border:0;font-weight:600;font-size:19px;padding:16px}
button:disabled{opacity:.4}
input[type=range]{width:100%}
#msg{font-weight:600;min-height:22px;margin-top:10px}
#edit{display:none}
</style></head><body>
<h1>Photo to sleep screen</h1>
<p>Pick a photo. It is converted for the X4 right here on your phone.</p>
<label class="pick">Choose a photo<input id="file" type="file" accept="image/*"></label>
<div id="edit">
<canvas id="view" width="480" height="800"></canvas>
<div class="row"><button id="fit">Fit whole photo</button><button id="rot">Rotate</button></div>
<p>Brightness</p><input id="bri" type="range" min="-60" max="60" value="0">
<p>Contrast</p><input id="con" type="range" min="-40" max="60" value="10">
<div class="row"><button id="send" class="go">Send to X4</button></div>
</div>
<div id="msg"></div>
<script>
const W=480,H=800,LV=[0,85,170,255];
let src=null,fit=false,rot=0,idx=null;
const $=id=>document.getElementById(id),view=$('view'),vctx=view.getContext('2d');
async function load(f){
  try{src=await createImageBitmap(f)}catch(e){
    src=await new Promise((ok,no)=>{const i=new Image();i.onload=()=>ok(i);i.onerror=no;i.src=URL.createObjectURL(f)})}
  fit=false;rot=0;$('fit').textContent='Fit whole photo';$('edit').style.display='block';$('msg').textContent='';draw();
}
function draw(){
  if(!src)return;
  const c=document.createElement('canvas');c.width=W;c.height=H;const x=c.getContext('2d');
  x.fillStyle='#fff';x.fillRect(0,0,W,H);
  const sw=src.width,sh=src.height,turned=rot%180!==0,iw=turned?sh:sw,ih=turned?sw:sh;
  const s=fit?Math.min(W/iw,H/ih):Math.max(W/iw,H/ih);
  x.translate(W/2,H/2);x.rotate(rot*Math.PI/180);x.drawImage(src,-sw*s/2,-sh*s/2,sw*s,sh*s);
  const d=x.getImageData(0,0,W,H).data,n=W*H,g=new Float32Array(n),hist=new Uint32Array(256);
  for(let i=0;i<n;i++){const v=0.299*d[i*4]+0.587*d[i*4+1]+0.114*d[i*4+2];g[i]=v;hist[v|0]++}
  let lo=0,hi=255,acc=0;for(;lo<255&&(acc+=hist[lo])<n*0.01;lo++);acc=0;for(;hi>0&&(acc+=hist[hi])<n*0.01;hi--);
  if(hi-lo<32){lo=0;hi=255}
  const b=+$('bri').value,k=1+(+$('con').value)/100;
  for(let i=0;i<n;i++){let v=(g[i]-lo)*255/(hi-lo);v=(v-128)*k+128+b;g[i]=v<0?0:v>255?255:v}
  idx=new Uint8Array(n);
  for(let y=0;y<H;y++){const l2r=(y&1)===0;
    for(let j=0;j<W;j++){const xx=l2r?j:W-1-j,i=y*W+xx,v=g[i];
      let q=Math.round(v/85);q=q<0?0:q>3?3:q;idx[i]=q;const e=v-LV[q],dx=l2r?1:-1;
      if(xx+dx>=0&&xx+dx<W)g[i+dx]+=e*7/16;
      if(y+1<H){if(xx-dx>=0&&xx-dx<W)g[i+W-dx]+=e*3/16;g[i+W]+=e*5/16;if(xx+dx>=0&&xx+dx<W)g[i+W+dx]+=e/16}}}
  const out=vctx.createImageData(W,H);
  for(let i=0;i<n;i++){const v=LV[idx[i]];out.data[i*4]=out.data[i*4+1]=out.data[i*4+2]=v;out.data[i*4+3]=255}
  vctx.putImageData(out,0,0);
}
function bmp(){
  const row=W/2,size=70+row*H,buf=new ArrayBuffer(size),v=new DataView(buf);
  v.setUint8(0,66);v.setUint8(1,77);v.setUint32(2,size,true);v.setUint32(10,70,true);
  v.setUint32(14,40,true);v.setInt32(18,W,true);v.setInt32(22,H,true);v.setUint16(26,1,true);v.setUint16(28,4,true);
  v.setUint32(30,0,true);v.setUint32(34,row*H,true);v.setUint32(38,2835,true);v.setUint32(42,2835,true);
  v.setUint32(46,4,true);v.setUint32(50,4,true);
  for(let p=0;p<4;p++){const o=54+p*4;v.setUint8(o,LV[p]);v.setUint8(o+1,LV[p]);v.setUint8(o+2,LV[p]);v.setUint8(o+3,0)}
  const px=new Uint8Array(buf,70);
  for(let y=0;y<H;y++){const r=(H-1-y)*row;for(let xx=0;xx<W;xx+=2)px[r+xx/2]=(idx[y*W+xx]<<4)|idx[y*W+xx+1]}
  return new Blob([buf],{type:'image/bmp'});
}
$('file').onchange=e=>{const f=e.target.files[0];if(f)load(f).catch(()=>{$('msg').textContent='Could not open that photo.'})};
$('fit').onclick=()=>{fit=!fit;$('fit').textContent=fit?'Fill the screen':'Fit whole photo';draw()};
$('rot').onclick=()=>{rot=(rot+90)%360;draw()};
$('bri').oninput=$('con').oninput=()=>draw();
$('send').onclick=async()=>{
  if(!idx)return;const s=$('send');s.disabled=true;$('msg').textContent='Sending to your X4...';
  try{const fd=new FormData();fd.append('photo',bmp(),'photo.bmp');
    const r=await fetch('/upload',{method:'POST',body:fd});const t=await r.text();
    $('msg').textContent=r.ok?'Done! It is now your sleep screen. Check your X4.':('X4 said: '+t)}
  catch(e){$('msg').textContent='Could not reach the X4. Is the phone still on XT-EZ Wi-Fi?'}
  s.disabled=false};
</script></body></html>
)XTEZ";

}  // namespace xtez
