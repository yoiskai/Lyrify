#include "app/tiktok_ui.h"

#include <shobjidl.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>

#include "app/games_browser.h"
#include "app/tray.h"
#include "core/format.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "platform/win.h"

namespace ly::app {

namespace {

const char* G(char32_t cp) {
    static std::map<char32_t, std::string> cache;
    auto& s = cache[cp];
    if (s.empty()) append_utf8(s, cp);
    return s.c_str();
}

const std::vector<PageDef>& tt_pages() {
    static const std::vector<PageDef> p = {
        {"tt_streak", G(0xE945), "Streaks"},
        {"tt_stories", G(0xE714), "Stories"},
        {"tt_download", G(0xE896), "Download"},
        {"tt_likes", G(0xEB51), "Likes"},
        {"tt_reposts", G(0xE8EE), "Reposts"},
        {"tt_account", G(0xE77B), "Account"},
    };
    return p;
}

std::string today() { return local_time_str("%Y-%m-%d"); }
int hour_now() {
    try {
        return std::stoi(local_time_str("%H"));
    } catch (...) {
        return 0;
    }
}
std::string stamp(double ts) { return local_time_str("%Y-%m-%d_%H-%M", ts > 0 ? ts : -1); }

std::string js_str(const std::string& s) {
    std::string out;
    json_quote(out, s);
    return out;
}

const char* BASE_JS = R"JS(
const rd=()=>{try{const s=document.getElementById('__UNIVERSAL_DATA_FOR_REHYDRATION__');return s?(JSON.parse(s.textContent).__DEFAULT_SCOPE__||{}):{};}catch(e){return {};}};
const first=x=>(x&&((x.urlList&&x.urlList[0])||(x.UrlList&&x.UrlList[0])||(x.url_list&&x.url_list[0])))||'';
const pick=it=>{const v=it.video||{},ip=it.imagePost||{};
  let play=v.playAddr||v.downloadAddr||'';
  if(play&&typeof play==='object')play=first(play);
  if(!play&&Array.isArray(v.bitrateInfo)&&v.bitrateInfo[0])play=first(v.bitrateInfo[0].PlayAddr);
  const imgs=(ip.images||[]).map(im=>first(im.imageURL||im.displayImage||im)).filter(Boolean);
  let cover=v.originCover||v.cover||v.dynamicCover||'';if(cover&&typeof cover==='object')cover=first(cover);
  return {id:String(it.id||''),user:(it.author&&(it.author.uniqueId||it.author.unique_id))||'',desc:(it.desc||'').slice(0,300),
    created:Number(it.createTime||0),video:imgs.length?'':play,cover,images:imgs};};
const cap=()=>{const c=document.querySelector('#captcha-verify-container,#captcha_container,.captcha_verify_container,.captcha-verify-container,[class*="captcha_verify" i]');return !!(c&&c.getClientRects().length);};
let asked=false;
const ask=()=>{if(!asked&&cap()){asked=true;send({state:'need_you'});}};
let chatHow='';
const chatItems=()=>{
  chatHow='e2e';let it=[...document.querySelectorAll('[data-e2e="dm-new-conversation-item"],[data-e2e="chat-list-item"]')];
  if(!it.length){chatHow='e2e2';it=[...document.querySelectorAll('[data-e2e$="conversation-item" i],[data-e2e*="chat-list-item" i]')];}
  if(!it.length){chatHow='class';it=[...document.querySelectorAll('[class*="ConversationListItem"],[class*="ChatListItem"],[class*="DivItemWrapper"],[class*="ConversationItem"]')];}
  if(!it.length){chatHow='rows';
    const rows=[...document.querySelectorAll('div,li')].filter(e=>e.querySelector('img,[class*="Avatar"]')&&e.children.length>=2&&e.getClientRects().length);
    const byParent=new Map();
    for(const e of rows){const r=e.getBoundingClientRect();if(r.left>window.innerWidth*0.5||r.height<40||r.height>110)continue;
      const p=e.parentElement;byParent.set(p,(byParent.get(p)||[]).concat(e));}
    let best=[];for(const v of byParent.values())if(v.length>best.length)best=v;
    if(best.length>=2)it=best;
  }
  return it.filter(e=>e.getClientRects().length);
};
const chatName=e=>{
  const n=e.querySelector('[data-e2e="dm-new-conversation-nickname"],[data-e2e$="nickname" i],[class*="Nickname"],[class*="InfoNickname"],[class*="UserName"],[data-e2e*="name" i]');
  const ls=(e.innerText||'').split('\n').map(x=>x.trim()).filter(x=>x&&!/^\d+$/.test(x));
  return ((n&&n.innerText)||ls[0]||'').trim();
};
const tags=()=>chatHow+' | '+[...new Set([...document.querySelectorAll('[data-e2e]')].map(e=>e.getAttribute('data-e2e')))].filter(x=>/chat|conv|message|dm/i.test(x)).slice(0,30).join(' ');
)JS";

const char* ME_JS = R"JS(
for(let i=0;i<24;i++){
  const u=((rd()['webapp.app-context']||{}).user)||{};
  if(u.uniqueId){send({state:'done',name:u.uniqueId,nick:u.nickName||'',ua:navigator.userAgent});return;}
  ask();await sleep(500);
}
send({state:'done',name:'',ua:navigator.userAgent});
)JS";

const char* PROFILE_JS = R"JS(
const OTH=(typeof OTHERS!=='undefined'&&OTHERS)||[];
const mk=(u,st)=>({id:String(u.id),sec:u.secUid||'',user:u.uniqueId||'',nick:u.nickname||'',
  avatar:u.avatarLarger||u.avatarMedium||u.avatarThumb||'',followers:(st||{}).followerCount||0});
const take=(j,found)=>{const walk=(o,d)=>{if(!o||typeof o!=='object'||d>5)return;
  if(Array.isArray(o)){for(const it of o){if(it&&it.id&&(it.video||it.imagePost))found.set(String(it.id),pick(it));else walk(it,d+1);}return;}
  for(const k in o)walk(o[k],d+1);};try{walk(j,0);}catch(e){}};
const base={aid:'1988',app_language:'en',app_name:'tiktok_web',device_platform:'web_pc'};
const storyList=async info=>{
  const found=new Map();let how='';
  try{
    const q=new URLSearchParams(Object.assign({},base,{authorId:info.id,secUid:info.sec,cursor:'0',count:'20',loadBackward:'false'}));
    const r=await window.fetch('/api/story/item_list/?'+q.toString(),{credentials:'include'});
    const t=await r.text();how='list '+r.status+' '+t.length;
    if(t){try{take(JSON.parse(t),found);}catch(e){how+=' (not json)';}}
  }catch(e){how='list failed '+e;}
  return {found,how};
};
let ui=null,code=0;
for(let i=0;i<40&&!ui;i++){
  const x=rd()['webapp.user-detail']||{};
  if(x.userInfo&&x.userInfo.user&&x.userInfo.user.id){ui=x.userInfo;break;}
  if(x.statusCode)code=x.statusCode;
  if(code&&i>6&&!asked)break;
  ask();await sleep(250);
}
if(!STORIES){
  if(!ui){send({state:'done',found:false,code:code||-1,ua:navigator.userAgent});return;}
  send({state:'done',found:true,info:mk(ui.user,ui.stats||ui.statsV2),ua:navigator.userAgent});return;
}
if(!ui){send({state:'person',user:FIRST,found:false,code:code||-1,ua:navigator.userAgent});}
else{
  const u=ui.user,info=mk(u,ui.stats||ui.statsV2);
  let {found,how}=await storyList(info);
  const status=u.UserStoryStatus;
  if(!found.size&&VIEWER&&status!==0){
    const of=window.fetch;
    window.fetch=async function(...a){const r=await of.apply(this,a);try{const url=String((a[0]&&a[0].url)||a[0]);if(/story/i.test(url))r.clone().json().then(j=>take(j,found)).catch(()=>{});}catch(e){}return r;};
    const xo=XMLHttpRequest.prototype.open;
    XMLHttpRequest.prototype.open=function(m,url){try{if(/story/i.test(String(url)))this.addEventListener('load',()=>{try{take(JSON.parse(this.responseText),found);}catch(e){}});}catch(e){}return xo.apply(this,arguments);};
    const av=document.querySelector('[data-e2e="user-avatar"]')||document.querySelector('[class*="AvatarContainer"] img,[class*="ImgAvatar"]');
    if(av){
      (av.closest('a,button,[role="button"]')||av).click();how+=' / viewer';
      for(let i=0;i<16&&!found.size;i++)await sleep(500);
      if(!found.size)[...document.querySelectorAll('video')].forEach(v=>{const s=v.currentSrc||v.src||((v.querySelector('source')||{}).src)||'';
        if(s&&!s.startsWith('blob:'))found.set('dom'+s.split('?')[0],{id:'',user:info.user,video:s,cover:v.poster||'',images:[],created:0,src:s.split('?')[0]});});
      document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',code:'Escape',keyCode:27,bubbles:true}));
    }
  }
  send({state:'person',user:FIRST,found:true,info,stories:[...found.values()],how:how+' status '+status,ua:navigator.userAgent});
}
for(const o of OTH){
  const name=o.user;
  try{
    if(o.id&&o.sec){
      const info={id:o.id,sec:o.sec,user:name,nick:o.nick||'',avatar:o.avatar||'',followers:0};
      const {found,how}=await storyList(info);
      if(/^list 200/.test(how)){send({state:'person',user:name,found:true,info,stories:[...found.values()],how:how+' (known)',ua:navigator.userAgent});continue;}
    }
    const q=new URLSearchParams(Object.assign({},base,{uniqueId:name,secUid:''}));
    const r=await window.fetch('/api/user/detail/?'+q.toString(),{credentials:'include'});
    const t=await r.text();let j={};try{j=JSON.parse(t);}catch(e){}
    const x=j.userInfo;
    if(!x||!x.user||!x.user.id){send({state:'person',user:name,redo:true,why:'detail '+r.status+' '+t.length+' '+(j.statusCode||'')});continue;}
    const info=mk(x.user,x.stats||x.statsV2);
    const {found,how}=await storyList(info);
    const status=x.user.UserStoryStatus;
    if(!found.size&&VIEWER&&status!==0&&status!==undefined){send({state:'person',user:name,redo:true,why:'viewer'});continue;}
    send({state:'person',user:name,found:true,info,stories:[...found.values()],how:how+' status '+status+' (api)',ua:navigator.userAgent});
  }catch(e){send({state:'person',user:name,redo:true,why:String(e)});}
}
send({state:'done'});
)JS";

const char* VIDEO_JS = R"JS(
let code=0;
for(let i=0;i<40;i++){
  const vd=rd()['webapp.video-detail']||{};
  const it=vd.itemInfo&&vd.itemInfo.itemStruct;
  if(it&&it.id){send({state:'done',found:true,item:pick(it),ua:navigator.userAgent});return;}
  if(vd.statusCode)code=vd.statusCode;
  if(code&&i>6&&!asked){send({state:'done',found:false,code,ua:navigator.userAgent});return;}
  ask();await sleep(500);
}
send({state:'done',found:false,code:code||-1,url:location.href.slice(0,160),ua:navigator.userAgent});
)JS";

const char* CHATS_JS = R"JS(
const lines=e=>(e.innerText||'').split('\n').map(s=>s.trim()).filter(Boolean);
for(let i=0;i<50;i++){
  if(/\/login/.test(location.pathname)){send({state:'done',r:'signed_out'});return;}
  if(chatItems().length){
    await sleep(1500);
    const names=[...new Set(chatItems().map(chatName).filter(Boolean))];
    if(names.length){send({state:'done',r:'ok',names,url:location.pathname,tags:tags()+' | name lengths '+names.map(n=>n.length).join(',')});return;}
  }
  ask();await sleep(500);
}
send({state:'done',r:'no_list',url:location.href.slice(0,120),tags:tags()});
)JS";

const char* STREAK_JS = R"JS(
const norm=s=>(s||'').toLowerCase().replace(/^@/,'').replace(/\s+/g,' ').trim();
const lines=e=>(e.innerText||'').split('\n').map(s=>s.trim()).filter(Boolean);
const want=norm(CHAT),msg=TEXT.trim();
let item=null,names=[];
for(let i=0;i<50&&!item;i++){
  if(/\/login/.test(location.pathname)){send({state:'done',r:'signed_out'});return;}
  const items=chatItems();
  names=items.map(chatName);
  const handle=e=>[...e.querySelectorAll('a[href*="/@"]')].map(a=>norm((a.getAttribute('href')||'').split('/@')[1]||'').split(/[/?]/)[0]);
  item=items.find(e=>norm(chatName(e))===want)||items.find(e=>handle(e).includes(want))||items.find(e=>norm(chatName(e)).startsWith(want));
  if(!item){if(items.length&&i>8)break;ask();await sleep(500);}
}
if(!item){send({state:'done',r:names.length?'no_chat':'no_list',names});return;}
item.click();
send({state:'step',step:'chat open'});
const box=()=>document.querySelector('[data-e2e="message-input-area"] [contenteditable="true"]')||document.querySelector('.public-DraftEditor-content[contenteditable="true"]')||document.querySelector('[contenteditable="true"]');
let ed=null;
for(let i=0;i<30&&!ed;i++){ed=box();if(!ed)await sleep(500);}
if(!ed){send({state:'done',r:'no_box'});return;}
await sleep(2000);
const msgs=()=>[...document.querySelectorAll('[data-e2e="chat-item"],[data-e2e*="chat-item" i],[data-e2e*="message-item" i]')];
const mine=m=>{
  if(ME&&m.querySelector('a[href*="/@'+ME+'"]'))return true;
  const leaf=[...m.querySelectorAll('*')].filter(x=>!x.children.length&&(x.innerText||'').trim()).pop();
  const p=m.parentElement;if(!leaf||!p)return false;
  const a=leaf.getBoundingClientRect(),b=p.getBoundingClientRect();
  return (a.left+a.right)/2>(b.left+b.right)/2;
};
const when=m=>{
  let el=m;
  for(let up=0;up<4&&el&&el!==document.body;up++,el=el.parentElement){
    for(let p=el.previousElementSibling;p;p=p.previousElementSibling){
      if(p.matches('[data-e2e="chat-item"]')||p.querySelector('[data-e2e="chat-item"]'))continue;
      const t=(p.innerText||'').trim();if(t&&t.length<40)return t;
    }
  }
  return '';
};
const all=msgs(),last=all[all.length-1];
if(last&&mine(last)&&lines(last).includes(msg)){
  const t=when(last);
  if(/^\d{1,2}:\d{2}(\s?[ap]\.?m\.?)?$/i.test(t)||/today|dzisiaj|heute/i.test(t)){send({state:'done',r:'already',when:t});return;}
}
const before=all.length;
const sent=async()=>{for(let i=0;i<16;i++){await sleep(500);const a=msgs();if(a.length>before&&lines(a[a.length-1]).includes(msg))return true;}return false;};
ed.focus();await sleep(300);
send({state:'type',text:TEXT});
if(await sent()){send({state:'done',r:'sent'});return;}
send({state:'step',step:'typing again'});
ed=box()||ed;ed.focus();document.execCommand('selectAll',false);document.execCommand('delete',false);
document.execCommand('insertText',false,TEXT);await sleep(500);
const sb=document.querySelector('[data-e2e="message-send"]');
if(sb)sb.click();else ed.dispatchEvent(new KeyboardEvent('keydown',{key:'Enter',code:'Enter',keyCode:13,which:13,bubbles:true}));
if(await sent()){send({state:'done',r:'sent'});return;}
send({state:'done',r:'failed',text:lines(document.body).slice(-6).join(' | ').slice(0,200)});
)JS";

const char* WIPE_JS = R"JS(
if(window!==window.top)return;
const LIKES=KIND==='likes';
const vis=e=>!!e&&e.getClientRects().length>0;
if(MODE==='ui'){
  const put=()=>{if(document.getElementById('__lyBar')||!document.body)return;const d=document.createElement('div');d.id='__lyBar';
    d.textContent='Yoizentra is removing your '+(LIKES?'likes':'reposts')+' one by one. Please don\'t click in this window. Close it to stop.';
    d.style.cssText='position:fixed;z-index:2147483647;left:0;right:0;top:0;padding:10px 16px;background:#fe2c55;color:#fff;font:600 14px/1.3 "Segoe UI",system-ui,sans-serif;text-align:center;pointer-events:none;box-shadow:0 2px 12px rgba(0,0,0,.35)';
    document.body.appendChild(d);};
  put();setInterval(put,1000);
  send({state:'shown'});
}
let me=null,stats={};
for(let i=0;i<80&&!me;i++){
  if(/\/login/.test(location.pathname)){send({state:'done',r:'signed_out'});return;}
  const x=rd()['webapp.user-detail']||{};
  if(x.userInfo&&x.userInfo.user&&x.userInfo.user.secUid){me=x.userInfo.user;stats=x.userInfo.stats||x.userInfo.statsV2||{};}
  else{ask();await sleep(250);}
}
if(!me){send({state:'done',r:'no_profile',url:location.href.slice(0,120)});return;}
if(LIKES&&stats.diggCount!==undefined)send({state:'count',total:Number(stats.diggCount)||0});

if(MODE==='api'){
  const base={aid:'1988',app_language:'en',app_name:'tiktok_web',device_platform:'web_pc'};
  const qs=o=>new URLSearchParams(Object.assign({},base,o)).toString();
  const list=async()=>{
    const u=(LIKES?'/api/favorite/item_list/?':'/api/repost/item_list/?')+qs({secUid:me.secUid,count:'30',cursor:'0',coverFormat:'2'});
    try{const r=await window.fetch(u,{credentials:'include'});const t=await r.text();let j=null;try{j=JSON.parse(t);}catch(e){}
      const arr=(j&&(j.itemList||j.item_list))||[];
      return {ok:r.status===200&&!!j,items:arr.filter(it=>it&&it.id).map(it=>({id:String(it.id),user:(it.author&&(it.author.uniqueId||it.author.unique_id))||''})),
        how:'list '+r.status+' '+t.length+' '+(j?(j.statusCode??j.status_code??''):'not json')};}
    catch(e){return {ok:false,items:[],how:'list failed '+e};}
  };
  const rm=async id=>{
    const u=LIKES?'/api/commit/item/digg/?'+qs({aweme_id:id,type:'0'}):'/tiktok/v1/upvote/delete/?'+qs({item_id:id});
    try{const r=await window.fetch(u,{method:'POST',credentials:'include',headers:{'content-type':'application/x-www-form-urlencoded'},body:''});
      const t=await r.text();let j={};try{j=JSON.parse(t);}catch(e){}
      const code=j.status_code??j.statusCode;
      return {ok:r.status===200&&code===0,how:'remove '+r.status+' '+t.length+' code '+code+' '+(j.status_msg||'')};}
    catch(e){return {ok:false,how:'remove failed '+e};}
  };
  const tried=new Set();let n=0,bad=0,again=0;
  for(let round=0;round<5000;round++){
    ask();
    const p=await list();
    if(!p.ok){send({state:'done',r:'need_ui',why:p.how,n});return;}
    if(!p.items.length){send({state:'done',r:'empty',n,why:p.how});return;}
    const todo=p.items.filter(x=>!tried.has(x.id));
    if(!todo.length){
      if(again++<1){await sleep(6000);continue;}
      send({state:'done',r:'need_ui',why:'still listed after removing',n:Math.max(0,n-p.items.length)});return;
    }
    again=0;
    for(const it of todo){
      tried.add(it.id);
      const r=await rm(it.id);
      if(r.ok){n++;send({state:'removed',n,user:it.user});}
      else{bad++;send({state:'step',step:r.how});
        if((n===0&&bad>=3)||(bad>=12&&bad>n)){send({state:'done',r:'need_ui',why:r.how,n});return;}}
      await sleep(600+Math.random()*600);
    }
  }
  send({state:'done',r:'empty',n});return;
}

const key=LIKES?'liked':'repost';
const tabTxt=LIKES?/^liked$/i:/^reposts?$/i;
const findTab=()=>document.querySelector(LIKES?'[data-e2e="liked-tab"]':'[data-e2e="repost-tab"],[data-e2e="reposts-tab"]')||
  [...document.querySelectorAll('[role="tab"],p,span')].find(e=>vis(e)&&e.children.length<=1&&tabTxt.test((e.innerText||'').trim()));
let tab=null;
for(let i=0;i<40&&!tab;i++){tab=findTab();if(!tab){ask();await sleep(500);}}
if(!tab){send({state:'done',r:'no_tab'});return;}
(tab.closest('[role="tab"],button,a')||tab).click();
send({state:'step',step:'tab open'});
const cells=()=>{
  let a=[...document.querySelectorAll('[data-e2e*="'+key+'" i] a[href*="/video/"],[data-e2e*="'+key+'" i] a[href*="/photo/"]')].filter(vis);
  if(!a.length)a=[...document.querySelectorAll('a[href*="/video/"],a[href*="/photo/"]')].filter(e=>vis(e)&&!e.closest('[data-e2e="user-post-item"],[data-e2e="user-post-item-list"]'));
  return a;
};
let c=[];
for(let i=0;i<40&&!c.length;i++){await sleep(500);ask();c=cells();}
if(!c.length){send({state:'done',r:'empty',n:0,why:'nothing on the tab'});return;}
c[0].click();
const idNow=()=>(location.pathname.match(/\/(video|photo)\/(\d+)/)||[])[2]||'';
for(let i=0;i<40&&!idNow();i++)await sleep(300);
const btnOf=e=>e?(e.closest('button,[role="button"]')||e):null;
const RED=/254,\s*44,\s*85|255,\s*59,\s*92|255,\s*44,\s*85|fe2c55|ff3b5c/i;
const likeBtn=()=>btnOf([...document.querySelectorAll('[data-e2e="browse-like-icon"],[data-e2e="like-icon"]')].filter(vis)[0]);
const liked=b=>{if(!b)return false;const ap=b.getAttribute('aria-pressed');if(ap==='true')return true;if(ap==='false')return false;
  return RED.test([b,...b.querySelectorAll('svg,path,use')].map(x=>{const s=getComputedStyle(x);return s.fill+' '+s.color;}).join(' '));};
const label=e=>((e.innerText||'').trim()||e.getAttribute('aria-label')||'').trim();
const undoBtn=()=>{
  const m=[...document.querySelectorAll('button,[role="button"],[role="menuitem"],div,span,p')].filter(e=>vis(e)&&/^(remove repost|undo repost|delete repost|cancel repost)$/i.test(label(e)));
  const inner=m.find(e=>!m.some(o=>o!==e&&e.contains(o)));
  return btnOf(inner);
};
const unrepost=async()=>{
  let u=undoBtn();
  if(!u){const rb=[...document.querySelectorAll('[data-e2e*="repost" i]')].filter(vis).map(btnOf).find(b=>b&&b.getAttribute('aria-pressed')==='true');
    if(rb){rb.click();await sleep(1200);return !rb.isConnected||rb.getAttribute('aria-pressed')!=='true';}}
  if(!u){const sh=btnOf([...document.querySelectorAll('[data-e2e="browse-share-icon"],[data-e2e="share-icon"],[data-e2e="video-share"]')].filter(vis)[0]);
    if(sh){sh.click();for(let i=0;i<8&&!u;i++){await sleep(300);u=undoBtn();}}}
  if(!u){document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',code:'Escape',keyCode:27,bubbles:true}));return false;}
  u.click();await sleep(1000);
  const yes=[...document.querySelectorAll('[role="dialog"] button,[class*="Modal" i] button')].filter(vis).find(b=>/^(remove|confirm|yes|ok)$/i.test(label(b)));
  if(yes){yes.click();await sleep(1000);}
  return !undoBtn();
};
const next=async()=>{
  const before=idNow();
  const nb=btnOf([...document.querySelectorAll('[data-e2e="arrow-right"],button[aria-label*="next video" i],[data-e2e*="next" i]')].filter(vis)[0]);
  if(nb)nb.click();else document.body.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',code:'ArrowDown',keyCode:40,which:40,bubbles:true}));
  for(let i=0;i<20;i++){await sleep(300);if(idNow()&&idNow()!==before)return true;}
  document.body.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',code:'ArrowDown',keyCode:40,which:40,bubbles:true}));
  for(let i=0;i<14;i++){await sleep(300);if(idNow()&&idNow()!==before)return true;}
  return false;
};
let n=0,skipped=0,miss=0;const seen=new Set();
for(let step=0;step<20000;step++){
  ask();
  const id=idNow();
  if(!id){if(++miss>20){send({state:'done',r:'lost',n,skipped});return;}await sleep(500);continue;}
  miss=0;
  if(seen.has(id)){send({state:'done',r:'end',n,skipped});return;}
  seen.add(id);
  await sleep(900);
  let ok=false;
  if(LIKES){
    let b=null;for(let i=0;i<12&&!b;i++){b=likeBtn();if(!b)await sleep(300);}
    if(b&&liked(b)){b.click();for(let i=0;i<10&&liked(likeBtn());i++)await sleep(300);ok=!liked(likeBtn());}
  }else ok=await unrepost();
  if(ok){n++;send({state:'removed',n});}
  else{skipped++;send({state:'step',step:'skipped '+id});}
  await sleep(500+Math.random()*500);
  if(!await next()){send({state:'done',r:'end',n,skipped});return;}
}
send({state:'done',r:'end',n,skipped});
)JS";

HICON badge_icon(int n) {
    int s = std::max(16, GetSystemMetrics(SM_CXSMICON));
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = s;
    bi.bmiHeader.biHeight = -s;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = CreateCompatibleDC(nullptr);
    void* bits = nullptr;
    HBITMAP txt = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!txt || !bits) {
        DeleteDC(dc);
        return nullptr;
    }
    std::memset(bits, 0, static_cast<size_t>(s) * s * 4);
    HGDIOBJ old = SelectObject(dc, txt);
    std::wstring t = n > 9 ? L"9+" : std::to_wstring(n);
    HFONT f = CreateFontW(-static_cast<int>(s * (t.size() > 1 ? 0.6 : 0.78)), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                          ANTIALIASED_QUALITY, 0, L"Segoe UI");
    HGDIOBJ oldf = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT rc{0, 0, s, s};
    DrawTextW(dc, t.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    std::vector<uint32_t> cover(static_cast<uint32_t*>(bits), static_cast<uint32_t*>(bits) + s * s);
    SelectObject(dc, oldf);
    SelectObject(dc, old);
    DeleteObject(f);
    DeleteObject(txt);
    HBITMAP col = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto* px = static_cast<uint32_t*>(bits);
    float c = s / 2.0f, rad = s / 2.0f;
    for (int y = 0; y < s; ++y)
        for (int x = 0; x < s; ++x) {
            int i = y * s + x;
            float d = std::hypot(x + 0.5f - c, y + 0.5f - c);
            float a = std::clamp(rad - d, 0.0f, 1.0f);
            uint32_t v = cover[i];
            float k = std::max({(v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff}) / 255.0f;
            auto ch = [&](int base) { return static_cast<uint32_t>(base + (255 - base) * k + 0.5f); };
            px[i] = (static_cast<uint32_t>(a * 255 + 0.5f) << 24) | (ch(0xfe) << 16) | (ch(0x2c) << 8) | ch(0x55);
        }
    std::vector<BYTE> mb(static_cast<size_t>((s + 15) / 16) * 2 * s, 0);
    HBITMAP mask = CreateBitmap(s, s, 1, 1, mb.data());
    ICONINFO ii{TRUE, 0, 0, mask, col};
    HICON h = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(col);
    DeleteDC(dc);
    return h;
}

}

void TikTokUi::paint_mark(Canvas& c, RectF r, Color col) {
    static const char* note =
        "M12.525.02c1.31-.02 2.61-.01 3.91-.02.08 1.53.63 3.09 1.75 4.17 1.12 1.11 2.7 1.62 4.24 1.79v4.03c-1.44-.05-2.89-.35"
        "-4.2-.97-.57-.26-1.1-.59-1.62-.93-.01 2.92.01 5.84-.02 8.75-.08 1.4-.54 2.79-1.35 3.94-1.31 1.92-3.58 3.17-5.91 3.21"
        "-1.43.08-2.86-.31-4.08-1.03-2.02-1.19-3.44-3.37-3.65-5.71-.02-.5-.03-1-.01-1.49.18-1.9 1.12-3.72 2.58-4.96 1.66-1.44 "
        "3.98-2.13 6.15-1.72.02 1.48-.04 2.96-.04 4.44-.99-.32-2.15-.23-3.02.37-.63.41-1.11 1.04-1.36 1.75-.21.51-.15 1.07-.14 "
        "1.61.24 1.64 1.82 3.02 3.5 2.87 1.12-.01 2.19-.66 2.77-1.61.19-.33.4-.67.41-1.06.1-1.79.06-3.57.07-5.36.01-4.03-.01"
        "-8.05.02-12.07z";
    c.fill_svg(note, 24, 24, r, col);
}

TikTokUi::TikTokUi(App& a) : app(a) {
    std::string text;
    if (!(read_file(tiktok::state_path(), text) && Json::try_parse(text, st_) && st_.is_object())) st_ = Json::object();
    load_settings();
    for (auto& p : tt_pages()) dirty_.insert(p.key);
}

TikTokUi::~TikTokUi() {
    if (taskbar_) taskbar_->Release();
    if (overlay_) DestroyIcon(overlay_);
}

void TikTokUi::load_settings() {
    const Json& s = st_["settings"];
    auto flag = [&](const char* k, bool def) { const Json* v = s.find(k); return v ? v->truthy() : def; };
    v_streak.set_quiet(flag("streak", true));
    v_stories.set_quiet(flag("stories", true));
    v_viewer.set_quiet(flag("viewer", true));
    v_notify.set_quiet(flag("notify", true));
    v_hook_dl.set_quiet(flag("hook_downloads", false));
    std::string t = s["text"].str(".");
    v_text.set_quiet(t.empty() ? "." : t);
    std::string af = s["after"].str("0");
    v_after.set_quiet(af == "0" || af == "12" || af == "18" || af == "21" ? af : "0");
    std::string ev = s["every"].str("30");
    v_every.set_quiet(ev == "15" || ev == "30" || ev == "60" ? ev : "30");
    v_hook.set_quiet(s["hook"].str());
    for (BoolVar* b : {&v_streak, &v_stories, &v_viewer, &v_notify, &v_hook_dl}) b->watch_forever([this] { save(); });
    for (StrVar* v : {&v_text, &v_after, &v_every, &v_hook})
        v->watch_forever([this] {
            save();
            btn_key_.clear();
        });
}

void TikTokUi::save() {
    Json s = Json::object();
    s["streak"] = v_streak.get();
    s["stories"] = v_stories.get();
    s["viewer"] = v_viewer.get();
    s["notify"] = v_notify.get();
    s["hook_downloads"] = v_hook_dl.get();
    s["text"] = v_text.get().empty() ? std::string(".") : v_text.get();
    s["after"] = v_after.get();
    s["every"] = v_every.get();
    s["hook"] = trim(v_hook.get());
    s["folder"] = st_["settings"]["folder"].str();
    st_["settings"] = s;
    write_atomic(tiktok::state_path(), st_.dump(1));
}

GamesBrowser& TikTokUi::browser() {
    if (!br_) {
        br_ = std::make_unique<GamesBrowser>(app.hwnd(), app.scale(), app.dark_, L"TikTok", L"Yoizentra TikTok");
        br_->set_lite(true);
    }
    return *br_;
}

fs::path TikTokUi::folder() const {
    std::string f = st_["settings"]["folder"].str();
    return f.empty() ? tiktok::default_folder() : fs::path(widen(f));
}

fs::path TikTokUi::user_dir(const std::string& user) const {
    return folder() / widen(tiktok::safe_name(user.empty() ? "tiktok" : "@" + user));
}

Json& TikTokUi::chat(const std::string& name) {
    Json& list = st_["chats"];
    if (!list.is_array()) list = Json::array();
    for (auto& c : list.arr())
        if (lower(c["name"].str()) == lower(name)) return c;
    Json c = Json::object();
    c["name"] = name;
    list.push_back(c);
    return list.arr().back();
}

Json& TikTokUi::person(const std::string& user) {
    Json& list = st_["people"];
    if (!list.is_array()) list = Json::array();
    for (auto& p : list.arr())
        if (p["user"].str() == user) return p;
    Json p = Json::object();
    p["user"] = user;
    list.push_back(p);
    return list.arr().back();
}

int TikTokUi::badge() const {
    int n = 0;
    for (auto& s : st_["stories"].arr())
        if (s["new"].truthy()) ++n;
    return n;
}

std::vector<PageDef> TikTokUi::page_list() const {
    if (!signed_in()) return {{"tt_account", G(0xE77B), "Sign in"}};
    std::vector<PageDef> out;
    for (auto& p : tt_pages())
        if (std::string(p.key) != "tt_account") out.push_back(p);
    return out;
}

std::vector<PageDef> TikTokUi::menu_pages() const {
    std::vector<PageDef> out;
    for (auto& p : tt_pages())
        if (std::string(p.key) != "tt_account") out.push_back(p);
    return out;
}

void TikTokUi::shutdown() {
    app.cancel(loop_);
    app.cancel(confirm_timer_);
    if (br_) br_->stop_all();
    if (taskbar_) taskbar_->SetOverlayIcon(app.hwnd(), nullptr, nullptr);
}

void TikTokUi::start() {
    if (const char* lg = std::getenv("YOIZENTRA_LOGIN"))
        if (std::string(lg) == "tiktok") app.after(700, [this] { sign_in(); });
    if (const char* dl = std::getenv("YOIZENTRA_TT_DL")) app.after(1500, [this, d = std::string(dl)] { download(d); });
    if (std::getenv("YOIZENTRA_TT_STORIES")) app.after(1500, [this] { check_stories(true); });
    if (std::getenv("YOIZENTRA_TT_CHATS")) app.after(1500, [this] { load_chat_names(); });
    app.after(2500, [this] { set_taskbar(badge()); });
    if (std::getenv("YOIZENTRA_OFFLINE")) return;
    loop_ = app.after(30000, [this] { loop(); });
}

void TikTokUi::loop() {
    loop_ = 0;
    if (signed_in()) {
        streak_due();
        int every = 30;
        try {
            every = std::stoi(v_every.get());
        } catch (...) {
        }
        bool due = unix_now() - st_["stories_last"].as_num() >= every * 60.0 - 30;
        if (v_stories.get() && due && stories_pending_ == 0 && !st_["people"].empty()) check_stories(false);
    }
    loop_ = app.after(60 * 1000, [this] { loop(); });
}

void TikTokUi::toggle() {
    if (stories_pending_ > 0) {
        app.toast("Already checking\xE2\x80\xA6", glyph::INFO);
        return;
    }
    check_stories(true);
}

void TikTokUi::sign_in() {
    browser().sign_in(GamesBrowser::Store::TikTok, [this](const std::string& err) {
        if (err == "closed") return;
        if (!err.empty()) {
            app.toast(err, glyph::WARN, 5000);
            return;
        }
        on_signed_in();
    });
}

void TikTokUi::on_signed_in() {
    st_["account"] = "Signed in";
    save();
    app.toast("Signed in to TikTok.", glyph::CHECK);
    if (IsIconic(app.hwnd())) ShowWindow(app.hwnd(), SW_RESTORE);
    SetForegroundWindow(app.hwnd());
    who_am_i();
    refresh();
}

void TikTokUi::import_cookie(const std::string& value, std::function<void(bool)> done) {
    browser().import_session(GamesBrowser::Store::TikTok, value, [this, done](bool ok) {
        if (ok) on_signed_in();
        if (done) done(ok);
    });
}

void TikTokUi::sign_out() {
    browser().sign_out(GamesBrowser::Store::TikTok, [this] {
        st_["account"] = "";
        st_["me"] = "";
        save();
        app.toast("Signed out of TikTok.", glyph::CHECK);
        refresh();
    });
}

void TikTokUi::who_am_i(std::function<void()> then) {
    browser().job(
        L"https://www.tiktok.com/explore?lang=en", std::string(BASE_JS) + ME_JS, 60000,
        [this](const Json& m) {
            if (m["state"].str() == "need_you") {
                browser().reveal(L"TikTok wants you to confirm it's you", false);
                browser().extend(5 * 60 * 1000);
                return false;
            }
            if (m["state"].str() != "done") return m["state"].str() == "error";
            if (!m["ua"].str().empty()) ua_ = m["ua"].str();
            std::string name = m["name"].str();
            if (!name.empty()) {
                st_["account"] = "@" + name;
                st_["me"] = name;
                save();
                refresh();
            }
            return true;
        },
        [then](const std::string&) {
            if (then) then();
        },
        30000);
}

void TikTokUi::streak_due() {
    if (!v_streak.get() || streak_busy_) return;
    int after = 0;
    try {
        after = std::stoi(v_after.get());
    } catch (...) {
    }
    if (hour_now() < after) return;
    std::string day = today();
    for (auto& c : st_["chats"].arr()) {
        if (c["sent"].str() == day) continue;
        if (unix_now() - c["try"].as_num() < 30 * 60) continue;
        send_streak(c["name"].str(), false);
        return;
    }
}

void TikTokUi::send_streak(const std::string& name, bool manual) {
    if (!signed_in()) {
        if (manual) sign_in();
        return;
    }
    if (streak_busy_) {
        if (manual) app.toast("Already sending\xE2\x80\xA6", glyph::INFO);
        return;
    }
    Json& c = chat(name);
    if (!manual && c["sent"].str() == today()) return;
    c["try"] = unix_now();
    c["r"] = "sending";
    streak_busy_ = true;
    save();
    refresh();
    std::string text = v_text.get().empty() ? "." : v_text.get();
    std::string script = "const CHAT=" + js_str(name) + ",TEXT=" + js_str(text) + ",ME=" + js_str(st_["me"].str()) + ";\n" +
                         BASE_JS + STREAK_JS;
    log_line("tiktok: streak " + name);
    auto asked = std::make_shared<bool>(false);
    browser().job(
        L"https://www.tiktok.com/messages?lang=en", script, 3 * 60 * 1000,
        [this, name, text, asked](const Json& m) {
            std::string state = m["state"].str();
            if (state == "step") {
                log_line("tiktok: streak " + name + ": " + m["step"].str());
                return false;
            }
            if (state == "type") {
                browser().type_text(text, true);
                return false;
            }
            if (state == "need_you") {
                if (!*asked) {
                    *asked = true;
                    browser().extend(8 * 60 * 1000);
                    browser().reveal(L"TikTok wants you to confirm it's you", false);
                    app.toast("TikTok wants a check. Finish it in the window that opened.", glyph::INFO, 8000);
                }
                return false;
            }
            Json& c = chat(name);
            if (state == "error") {
                c["r"] = "failed";
                log_line("tiktok: streak error " + m["error"].str());
                return true;
            }
            if (state != "done") return false;
            std::string r = m["r"].str();
            log_line("tiktok: streak " + name + " -> " + r + (m["text"].str().empty() ? "" : " | " + m["text"].str()));
            if (r == "sent" || r == "already") {
                c["sent"] = today();
                c["at"] = unix_now();
                c["r"] = r;
                if (r == "sent") app.toast("Streak message sent to " + name + ".", glyph::CHECK);
            } else if (r == "signed_out") {
                c["r"] = "";
                if (signed_in()) app.toast("Your TikTok sign-in ended. Sign in again.", glyph::WARN, 6000);
                st_["account"] = "";
            } else {
                c["r"] = r;
                if (r == "no_chat") {
                    Json names = Json::array();
                    for (auto& n : m["names"].arr()) names.push_back(n.str());
                    c["names"] = names;
                }
            }
            return true;
        },
        [this, name, manual](const std::string& err) {
            streak_busy_ = false;
            Json& c = chat(name);
            if (!err.empty()) {
                c["r"] = "failed";
                log_line("tiktok: streak " + name + " -> " + err);
            }
            std::string r = c["r"].str();
            if (manual && r != "sent" && r != "already" && r != "")
                app.toast(r == "no_chat" ? "Couldn't find the chat \"" + name + "\"." : "Couldn't send to " + name + ".",
                          glyph::WARN, 6000);
            save();
            refresh();
            app.after(3000, [this] { if (signed_in()) streak_due(); });
        },
        60000);
}

void TikTokUi::load_chat_names() {
    if (!signed_in()) {
        sign_in();
        return;
    }
    if (loading_chats_) return;
    loading_chats_ = true;
    refresh();
    browser().job(
        L"https://www.tiktok.com/messages?lang=en", std::string(BASE_JS) + CHATS_JS, 90000,
        [this](const Json& m) {
            std::string state = m["state"].str();
            if (state == "need_you") {
                browser().reveal(L"TikTok wants you to confirm it's you", false);
                browser().extend(5 * 60 * 1000);
                return false;
            }
            if (state != "done") return state == "error";
            chat_names_.clear();
            log_line("tiktok: chats " + m["r"].str() + " " + std::to_string(m["names"].size()) + " names | " + m["url"].str() +
                     " | e2e: " + m["tags"].str());
            for (auto& n : m["names"].arr())
                if (!n.str().empty()) chat_names_.push_back(n.str());
            if (m["r"].str() == "signed_out") st_["account"] = "";
            else if (chat_names_.empty()) app.toast("Couldn't read your chats. Type the name instead.", glyph::INFO, 6000);
            return true;
        },
        [this](const std::string& err) {
            loading_chats_ = false;
            if (!err.empty()) app.toast("Couldn't read your chats.", glyph::WARN);
            refresh();
        },
        45000);
}

void TikTokUi::check_stories(bool manual) {
    if (!signed_in()) {
        if (manual) sign_in();
        return;
    }
    if (st_["people"].empty()) {
        if (manual) app.toast("Add someone to watch first.", glyph::INFO);
        return;
    }
    st_["stories_last"] = unix_now();
    std::vector<std::string> users;
    for (auto& p : st_["people"].arr())
        if (!p["user"].str().empty()) users.push_back(p["user"].str());
    if (users.empty()) return;
    auto known = [this](const std::string& u) { Json& p = person(u); return !p["id"].str().empty() && !p["sec"].str().empty(); };
    std::stable_partition(users.begin(), users.end(), [&](const std::string& u) { return !known(u); });
    check_person(users.front(), manual, {users.begin() + 1, users.end()});
    story_note_ = "Checking stories\xE2\x80\xA6";
    app.schedule_tick(50);
    refresh();
}

void TikTokUi::check_person(const std::string& user, bool manual, std::vector<std::string> others) {
    if (user.empty()) return;
    ++stories_pending_;
    Json oth = Json::array();
    for (auto& o : others) {
        Json& p = person(o);
        Json x = Json::object();
        x["user"] = o;
        x["id"] = p["id"].str();
        x["sec"] = p["sec"].str();
        x["nick"] = p["nick"].str();
        x["avatar"] = p["avatar"].str();
        oth.push_back(x);
    }
    std::string script = std::string("const STORIES=true,VIEWER=") + (v_viewer.get() ? "true" : "false") +
                         ",FIRST=" + Json(user).dump() + ",OTHERS=" + oth.dump() + ";\n" + BASE_JS + PROFILE_JS;
    auto asked = std::make_shared<bool>(false);
    auto t0 = mono();
    browser().job(
        widen("https://www.tiktok.com/@" + user + "?lang=en"), script, (60 + 20 * static_cast<int>(others.size())) * 1000,
        [this, manual, asked, t0](const Json& m) {
            std::string state = m["state"].str();
            if (state == "step") {
                log_line("tiktok: stories: " + m["step"].str());
                return false;
            }
            if (state == "need_you") {
                if (!*asked && manual) {
                    *asked = true;
                    browser().extend(6 * 60 * 1000);
                    browser().reveal(L"TikTok wants you to confirm it's you", false);
                    app.toast("TikTok wants a check. Finish it in the window that opened.", glyph::INFO, 8000);
                }
                return false;
            }
            if (state == "error") {
                log_line("tiktok: stories error " + m["error"].str());
                return true;
            }
            if (state == "person") {
                std::string who = m["user"].str();
                if (!m["ua"].str().empty()) ua_ = m["ua"].str();
                if (m["redo"].truthy()) {
                    log_line("tiktok: stories @" + who + " -> own page (" + m["why"].str() + ")");
                    check_person(who, manual, {});
                    return false;
                }
                char secs[32];
                snprintf(secs, sizeof secs, "%.1f s", mono() - t0);
                log_line("tiktok: stories @" + who + " -> " +
                         (m["found"].truthy() ? std::to_string(m["stories"].size()) + " up (" + m["how"].str() + ")"
                                              : "not found " + m["code"].dump()) +
                         " after " + secs);
                person(who)["err"] = "";
                got_stories(who, m["found"].truthy() ? m["info"] : Json(), m["stories"], manual);
                return false;
            }
            return state == "done";
        },
        [this, user](const std::string& err) {
            if (!err.empty()) {
                person(user)["err"] = err == "timeout" || err == "stuck" ? "TikTok didn't answer" : err;
                log_line("tiktok: stories @" + user + " -> " + err);
            }
            if (stories_pending_ > 0) --stories_pending_;
            if (stories_pending_ == 0) story_note_.clear();
            save();
            refresh();
        },
        50000);
}

void TikTokUi::got_stories(const std::string& user, const Json& info, const Json& items, bool manual) {
    Json& p = person(user);
    p["last"] = unix_now();
    if (info.is_null()) {
        p["err"] = "Not found";
        return;
    }
    p["err"] = "";
    p["nick"] = info["nick"].str();
    p["id"] = info["id"].str();
    if (!info["sec"].str().empty()) p["sec"] = info["sec"].str();
    p["avatar"] = info["avatar"].str();
    p["up"] = static_cast<int64_t>(items.size());
    if (p["pic"].str().empty() && !info["avatar"].str().empty()) {
        std::string url = info["avatar"].str();
        fs::path path = user_dir(user) / L"avatar";
        with_cookies([this, url, path, user](std::string cookie, std::string ua) {
            app.bg([this, url, path, cookie, ua, user]() mutable {
                std::string err;
                if (tiktok::download(url, cookie, ua, path, err))
                    app.post([this, path, user] {
                        person(user)["pic"] = narrow(path.wstring());
                        save();
                        refresh();
                    });
            });
        });
    }
    Json& seen = st_["seen"][user];
    if (!seen.is_array()) seen = Json::array();
    std::set<std::string> known;
    for (auto& s : seen.arr()) known.insert(s.str());
    int fresh = 0;
    for (auto& it : items.arr()) {
        std::string id = it["id"].str();
        if (id.empty()) id = "u" + std::to_string(std::hash<std::string>{}(it["src"].str()) % 1000000000000ULL);
        if (known.count(id)) continue;
        known.insert(id);
        seen.push_back(id);
        ++fresh;
        Json item = it;
        item["id"] = id;
        if (item["user"].str().empty()) item["user"] = user;
        double created = it["created"].as_num();
        fs::path dir = user_dir(user) / L"stories";
        std::string base = stamp(created) + "_" + id;
        with_cookies([this, item, dir, base, user, created](std::string cookie, std::string ua) {
            app.bg([this, item, dir, base, user, created, cookie, ua] {
                std::vector<fs::path> files;
                std::string err;
                if (!item["video"].str().empty()) {
                    fs::path v = dir / widen(base + ".mp4");
                    if (tiktok::download(item["video"].str(), cookie, ua, v, err)) files.push_back(v);
                }
                int n = 0;
                for (auto& im : item["images"].arr()) {
                    fs::path f = dir / widen(base + "_" + std::to_string(++n));
                    if (tiktok::download(im.str(), cookie, ua, f, err)) files.push_back(f);
                }
                if (!item["cover"].str().empty() && item["images"].empty()) {
                    fs::path f = dir / widen(base + "_picture");
                    if (tiktok::download(item["cover"].str(), cookie, ua, f, err)) files.push_back(f);
                }
                if (files.empty()) log_line("tiktok: story @" + user + " " + item["id"].str() + " not saved: " + err);
                std::string id = item["id"].str();
                app.post([this, user, id, created, files] { story_saved(user, id, created, files); });
            });
        });
    }
    if (seen.size() > 300) {
        Json keep = Json::array();
        for (size_t i = seen.size() - 300; i < seen.size(); ++i) keep.push_back(seen[i]);
        seen = keep;
    }
    if (manual && fresh == 0 && stories_pending_ <= 1)
        app.toast(items.empty() ? "@" + user + " has no story up right now." : "Nothing new from @" + user + ".", glyph::INFO);
}

void TikTokUi::story_saved(const std::string& user, const std::string& id, double created,
                           const std::vector<fs::path>& files) {
    if (files.empty()) {
        Json& seen = st_["seen"][user];
        Json keep = Json::array();
        for (auto& s : seen.arr())
            if (s.str() != id) keep.push_back(s);
        seen = keep;
        save();
        return;
    }
    Json s = Json::object();
    s["user"] = user;
    s["id"] = id;
    s["when"] = unix_now();
    s["created"] = created;
    Json fl = Json::array();
    std::string thumb;
    for (auto& f : files) {
        fl.push_back(narrow(f.wstring()));
        if (thumb.empty() && f.extension() != L".mp4") thumb = narrow(f.wstring());
    }
    s["files"] = fl;
    s["thumb"] = thumb;
    bool looking = app.category == "tiktok" && app.page() == "tt_stories" && IsWindowVisible(app.hwnd()) &&
                   !IsIconic(app.hwnd()) && GetForegroundWindow() == app.hwnd();
    s["new"] = !looking;
    Json list = Json::array();
    list.push_back(s);
    for (auto& x : st_["stories"].arr())
        if (list.size() < 300) list.push_back(x);
    st_["stories"] = list;
    save();
    std::string text = "New story from @" + user;
    if (v_notify.get()) {
        set_taskbar(badge());
        bool hidden = !IsWindowVisible(app.hwnd()) || IsIconic(app.hwnd());
        if (hidden && app.tray_) app.tray_->notify(text + ". Saved to your TikTok folder.", "TikTok");
        else app.toast(text + ".", glyph::CHECK, 5000);
        if (hidden) {
            FLASHWINFO fi{sizeof fi, app.hwnd(), FLASHW_TRAY | FLASHW_TIMERNOFG, 3, 0};
            FlashWindowEx(&fi);
        }
    }
    if (!trim(v_hook.get()).empty()) webhook(text, files, false);
    app.rebuild_sidebar();
    refresh();
}

void TikTokUi::mark_seen() {
    bool any = false;
    for (auto& s : st_["stories"].arr())
        if (s["new"].truthy()) {
            s["new"] = false;
            any = true;
        }
    if (!any) return;
    save();
    set_taskbar(0);
    app.rebuild_sidebar();
}

void TikTokUi::set_taskbar(int n) {
    if (n == overlay_n_) return;
    if (!taskbar_) {
        if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&taskbar_))) || !taskbar_)
            return;
        if (FAILED(taskbar_->HrInit())) {
            taskbar_->Release();
            taskbar_ = nullptr;
            return;
        }
    }
    HICON old = overlay_;
    overlay_ = n > 0 ? badge_icon(n) : nullptr;
    std::wstring desc = n > 0 ? std::to_wstring(n) + L" new TikTok " + (n == 1 ? L"story" : L"stories") : L"";
    if (SUCCEEDED(taskbar_->SetOverlayIcon(app.hwnd(), overlay_, n > 0 ? desc.c_str() : nullptr))) overlay_n_ = n;
    if (old) DestroyIcon(old);
}

void TikTokUi::with_cookies(std::function<void(std::string, std::string)> fn) {
    std::string ua = ua_;
    browser().cookie_header(L"https://www.tiktok.com", [fn, ua](const std::string& c) { fn(c, ua); });
}

void TikTokUi::download(const std::string& text_in) {
    std::string text = trim(text_in);
    auto t = tiktok::parse(text);
    if (t.kind == tiktok::Target::None) {
        app.toast("Paste a TikTok link, or a name like @someone.", glyph::INFO);
        return;
    }
    if (dl_busy_) {
        app.toast("Still downloading the last one\xE2\x80\xA6", glyph::INFO);
        return;
    }
    dl_busy_ = true;
    error_.clear();
    bool user = t.kind == tiktok::Target::User;
    dl_note_ = user ? "Looking up @" + t.user + "\xE2\x80\xA6" : "Opening the TikTok\xE2\x80\xA6";
    app.schedule_tick(50);
    refresh();
    std::string script = user ? std::string("const STORIES=false,VIEWER=false;\n") + BASE_JS + PROFILE_JS
                              : std::string(BASE_JS) + VIDEO_JS;
    auto got = std::make_shared<bool>(false);
    std::string label = user ? "@" + t.user : "that TikTok";
    browser().job(
        widen(t.url.find('?') == std::string::npos ? t.url + "?lang=en" : t.url), script, 2 * 60 * 1000,
        [this, user, got, label](const Json& m) {
            std::string state = m["state"].str();
            if (state == "need_you") {
                browser().extend(6 * 60 * 1000);
                browser().reveal(L"TikTok wants you to confirm it's you", true);
                return false;
            }
            if (state == "error") {
                error_ = m["error"].str();
                return true;
            }
            if (state != "done") return false;
            if (!m["ua"].str().empty()) ua_ = m["ua"].str();
            if (!m["found"].truthy()) {
                log_line("tiktok: download " + label + " not found " + m["code"].dump() + " " + m["text"].str());
                error_ = "Couldn't find " + label + ".";
                return true;
            }
            *got = true;
            if (user) save_avatar(m["info"]);
            else save_item(m["item"], "video");
            return true;
        },
        [this, got](const std::string& err) {
            if (!*got) {
                dl_busy_ = false;
                dl_note_.clear();
                if (error_.empty() && !err.empty()) error_ = err == "closed" ? "" : "TikTok didn't answer.";
                if (!error_.empty()) app.toast(error_, glyph::WARN, 5000);
                refresh();
            }
        },
        45000);
}

void TikTokUi::save_item(const Json& item, const std::string& kind) {
    std::string user = item["user"].str(), id = item["id"].str();
    fs::path dir = user_dir(user) / L"videos";
    std::string base = stamp(item["created"].as_num()) + "_" + id;
    dl_note_ = "Downloading\xE2\x80\xA6";
    refresh();
    with_cookies([this, item, dir, base, user, id, kind](std::string cookie, std::string ua) {
        app.bg([this, item, dir, base, user, id, kind, cookie, ua] {
            std::vector<fs::path> files;
            std::string err;
            if (!item["video"].str().empty()) {
                fs::path v = dir / widen(base + ".mp4");
                if (tiktok::download(item["video"].str(), cookie, ua, v, err)) files.push_back(v);
            }
            int n = 0;
            for (auto& im : item["images"].arr()) {
                fs::path f = dir / widen(base + "_" + std::to_string(++n));
                if (tiktok::download(im.str(), cookie, ua, f, err)) files.push_back(f);
            }
            if (!item["cover"].str().empty()) {
                fs::path f = dir / widen(base + "_cover");
                if (tiktok::download(item["cover"].str(), cookie, ua, f, err)) files.push_back(f);
            }
            app.post([this, item, files, err, user, id, kind] {
                dl_busy_ = false;
                dl_note_.clear();
                bool main = false;
                for (auto& f : files)
                    if (f.extension() == L".mp4" || !contains(narrow(f.filename().wstring()), "_cover")) main = true;
                if (!main) {
                    log_line("tiktok: download " + id + " failed: " + err);
                    app.toast("Couldn't download it: " + err, glyph::WARN, 6000);
                    refresh();
                    return;
                }
                Json d = Json::object();
                d["kind"] = kind;
                d["user"] = user;
                d["id"] = id;
                d["title"] = item["desc"].str();
                d["when"] = unix_now();
                Json fl = Json::array();
                std::string thumb;
                for (auto& f : files) {
                    fl.push_back(narrow(f.wstring()));
                    if (f.extension() != L".mp4" && (thumb.empty() || contains(narrow(f.filename().wstring()), "_cover")))
                        thumb = narrow(f.wstring());
                }
                d["files"] = fl;
                d["thumb"] = thumb;
                Json list = Json::array();
                list.push_back(d);
                for (auto& x : st_["downloads"].arr())
                    if (list.size() < 100) list.push_back(x);
                st_["downloads"] = list;
                save();
                v_input.set("");
                app.toast("Saved the TikTok from @" + user + ".", glyph::CHECK);
                if (v_hook_dl.get() && !trim(v_hook.get()).empty()) webhook("TikTok from @" + user, files, false);
                refresh();
            });
        });
    });
}

void TikTokUi::save_avatar(const Json& info) {
    std::string user = info["user"].str(), url = info["avatar"].str();
    if (url.empty()) {
        dl_busy_ = false;
        dl_note_.clear();
        app.toast("@" + user + " has no profile picture.", glyph::INFO);
        refresh();
        return;
    }
    fs::path path = user_dir(user) / widen("profile picture " + local_time_str("%Y-%m-%d"));
    dl_note_ = "Downloading\xE2\x80\xA6";
    refresh();
    std::string nick = info["nick"].str();
    with_cookies([this, url, path, user, nick](std::string cookie, std::string ua) {
        app.bg([this, url, path, user, nick, cookie, ua]() mutable {
            std::string err;
            size_t n = tiktok::download(url, cookie, ua, path, err);
            app.post([this, n, err, path, user, nick] {
                dl_busy_ = false;
                dl_note_.clear();
                if (!n) {
                    app.toast("Couldn't download it: " + err, glyph::WARN, 6000);
                    refresh();
                    return;
                }
                Json d = Json::object();
                d["kind"] = "avatar";
                d["user"] = user;
                d["title"] = nick.empty() ? "Profile picture" : nick + " \xC2\xB7 profile picture";
                d["when"] = unix_now();
                Json fl = Json::array();
                fl.push_back(narrow(path.wstring()));
                d["files"] = fl;
                d["thumb"] = narrow(path.wstring());
                Json list = Json::array();
                list.push_back(d);
                for (auto& x : st_["downloads"].arr())
                    if (list.size() < 100) list.push_back(x);
                st_["downloads"] = list;
                save();
                v_input.set("");
                app.toast("Saved @" + user + "'s profile picture.", glyph::CHECK);
                if (v_hook_dl.get() && !trim(v_hook.get()).empty())
                    webhook("Profile picture of @" + user, {path}, false);
                refresh();
            });
        });
    });
}

void TikTokUi::webhook(const std::string& text, const std::vector<fs::path>& files, bool report) {
    std::string url = trim(v_hook.get());
    if (url.empty()) {
        if (report) app.toast("Paste a webhook URL first.", glyph::WARN);
        return;
    }
    app.bg([this, url, text, files, report] {
        std::string err;
        bool ok = tiktok::send_webhook(url, text, files, err);
        if (!ok) log_line("tiktok: webhook failed: " + err);
        app.post([this, ok, err, report] {
            if (report) app.toast(ok ? "Webhook works." : err, ok ? glyph::CHECK : glyph::WARN, 5000);
            else if (!ok) app.toast("Webhook: " + err, glyph::WARN, 5000);
        });
    });
}

void TikTokUi::choose_folder() {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))) || !d) return;
    DWORD opt = 0;
    d->GetOptions(&opt);
    d->SetOptions(opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    d->SetTitle(L"Where TikTok downloads go");
    if (SUCCEEDED(d->Show(app.hwnd()))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it)) && it) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                st_["settings"]["folder"] = narrow(p);
                CoTaskMemFree(p);
                save();
                refresh();
            }
            it->Release();
        }
    }
    d->Release();
}

void TikTokUi::wipe(const std::string& kind) {
    if (!signed_in()) return sign_in();
    if (!wipe_kind_.empty()) {
        app.toast("Already removing your " + wipe_kind_ + "\xE2\x80\xA6", glyph::INFO);
        return;
    }
    if (confirm_kind_ != kind) {
        confirm_kind_ = kind;
        app.cancel(confirm_timer_);
        confirm_timer_ = app.after(6000, [this] {
            confirm_timer_ = 0;
            confirm_kind_.clear();
            refresh();
        });
        refresh();
        return;
    }
    app.cancel(confirm_timer_);
    confirm_kind_.clear();
    wipe_kind_ = kind;
    wipe_n_ = 0;
    wipe_total_ = kind == "likes" ? static_cast<int>(st_["wipe"][kind]["total"].as_num(-1)) : -1;
    wipe_stop_ = false;
    wipe_run(kind, "api");
}

void TikTokUi::wipe_run(const std::string& kind, const std::string& mode) {
    std::string me = st_["me"].str();
    if (me.empty()) {
        wipe_note_ = "Looking up your account\xE2\x80\xA6";
        refresh();
        who_am_i([this, kind, mode] {
            if (wipe_stop_) return wipe_end("Stopped.", glyph::INFO);
            if (st_["me"].str().empty()) return wipe_end("Couldn't tell which TikTok account you're signed in with.", glyph::WARN);
            wipe_run(kind, mode);
        });
        return;
    }
    wipe_mode_ = mode;
    int base = wipe_n_;
    wipe_t0_ = mono();
    wipe_n0_ = wipe_n_;
    if (mode == "api") wipe_note_ = "Removing your " + kind + "\xE2\x80\xA6";
    else {
        wipe_note_ = "Opening a browser window to remove them one by one\xE2\x80\xA6";
        app.toast("TikTok didn't let Yoizentra do it in the background, so a browser window opens now and removes your " + kind +
                      " one by one. Close it to stop.",
                  glyph::INFO, 9000);
    }
    app.schedule_tick(50);
    refresh();
    log_line("tiktok: wipe " + kind + " " + mode);
    std::string script = "const KIND=" + js_str(kind) + ",MODE=" + js_str(mode) + ";\n" + BASE_JS + WIPE_JS;
    auto next = std::make_shared<std::string>();
    auto shown = std::make_shared<bool>(false);
    auto r = std::make_shared<std::string>();
    std::wstring title = L"Yoizentra is removing your " + widen(kind) + L" \x00B7 close this window to stop";
    browser().job(
        widen("https://www.tiktok.com/@" + me + "?lang=en"), script, 8 * 60 * 60 * 1000,
        [this, kind, mode, base, next, shown, r, title](const Json& m) {
            if (wipe_stop_) {
                browser().cancel();
                return false;
            }
            std::string state = m["state"].str();
            if (state == "shown") {
                if (!*shown) {
                    *shown = true;
                    browser().reveal(title, false);
                }
                wipe_note_ = "A browser window is removing them one by one";
                refresh();
                return false;
            }
            if (state == "need_you") {
                browser().reveal(L"TikTok wants you to confirm it's you", true);
                browser().extend(8 * 60 * 60 * 1000);
                app.toast("TikTok wants a check. Finish it in the window that opened.", glyph::INFO, 8000);
                return false;
            }
            if (state == "count") {
                wipe_total_ = static_cast<int>(m["total"].as_int());
                st_["wipe"][kind]["total"] = wipe_total_;
                refresh();
                return false;
            }
            if (state == "removed") {
                wipe_n_ = base + static_cast<int>(m["n"].as_int());
                refresh();
                return false;
            }
            if (state == "step") {
                log_line("tiktok: wipe " + kind + ": " + m["step"].str());
                return false;
            }
            if (state == "error") {
                log_line("tiktok: wipe " + kind + " error " + m["error"].str());
                *r = "error";
                return true;
            }
            if (state != "done") return false;
            *r = m["r"].str();
            if (m.find("n")) wipe_n_ = base + static_cast<int>(m["n"].as_int());
            log_line("tiktok: wipe " + kind + " " + mode + " -> " + *r + " | " + m["why"].str() + m["url"].str() + " | " +
                     std::to_string(wipe_n_) + " removed, " + std::to_string(m["skipped"].as_int()) + " skipped");
            if (*r == "need_ui") *next = "ui";
            return true;
        },
        [this, kind, mode, next, r](const std::string& err) {
            if (wipe_stop_ || err == "stopped" || err == "closed")
                return wipe_end("Stopped. " + commas(wipe_n_) + " " + kind + " removed.", glyph::INFO);
            if (!err.empty()) {
                log_line("tiktok: wipe " + kind + " " + mode + " -> " + err);
                if (mode == "api") return wipe_run(kind, "ui");
                return wipe_end("TikTok stopped answering. " + commas(wipe_n_) + " removed, press it again to go on.",
                                glyph::WARN);
            }
            if (*next == "ui") return wipe_run(kind, "ui");
            if (*r == "signed_out") {
                st_["account"] = "";
                return wipe_end("Your TikTok sign-in ended. Sign in again.", glyph::WARN);
            }
            if (*r == "empty" || *r == "end")
                return wipe_end(wipe_n_ ? "Done. Removed " + commas(wipe_n_) + " " + kind + "."
                                        : "Nothing to remove, no " + kind + " left.",
                                glyph::CHECK);
            if (mode == "api") return wipe_run(kind, "ui");
            return wipe_end("Couldn't finish (" + *r + "). " + commas(wipe_n_) + " removed.", glyph::WARN);
        },
        90000);
}

void TikTokUi::wipe_end(const std::string& msg, const char* icon) {
    if (!wipe_kind_.empty()) {
        Json& w = st_["wipe"][wipe_kind_];
        w["n"] = wipe_n_;
        w["when"] = unix_now();
        w["msg"] = msg;
        if (wipe_kind_ == "likes" && wipe_total_ >= 0) w["total"] = std::max(0, wipe_total_ - wipe_n_);
    }
    wipe_kind_.clear();
    wipe_mode_.clear();
    wipe_note_.clear();
    wipe_stop_ = false;
    save();
    app.toast(msg, icon, 6000);
    refresh();
}

void TikTokUi::stop_wipe() {
    if (wipe_kind_.empty()) return;
    wipe_stop_ = true;
    wipe_note_ = "Stopping\xE2\x80\xA6";
    if (wipe_mode_ == "ui" || wipe_n_ > 0) browser().cancel();
    refresh();
}

void TikTokUi::fill_wipe(Box* b, const std::string& kind) {
    need_sign_in(b);
    bool likes = kind == "likes";
    bool running = wipe_kind_ == kind;
    Card* c = b->add<Card>(20);
    Box* r = ui::row(c, 14);
    r->cross = Align::Center;
    r->add<Painter>(44, 44, [likes](Canvas& cv, RectF rr) {
        cv.fill_rrect(rr, 12, T().card2);
        gfx::Font f{gfx::icon_family(), 18, 400};
        cv.text(likes ? "\xEE\xAD\x91" : "\xEE\xA3\xAE", f, rr, T().text, HAlign::Center, VAlign::Middle);
    });
    Box* t = col(r);
    t->flex = 1;
    app.label(t, likes ? "Your liked videos" : "Your reposts", F().bodyb);
    std::string sub;
    const Json& w = st_["wipe"][kind];
    auto about = [](double secs) {
        if (secs < 60) return std::string("under a minute");
        int m = static_cast<int>(std::round(secs / 60));
        if (m < 60) return "about " + std::to_string(m) + " min";
        int h = m / 60, rest = (m % 60) / 10 * 10;
        return "about " + std::to_string(h) + " h" + (rest ? " " + std::to_string(rest) + " min" : "");
    };
    if (running) {
        sub = commas(wipe_n_) + " removed";
        if (likes && wipe_total_ > 0) sub += " of " + commas(wipe_total_);
        int done = wipe_n_ - wipe_n0_;
        double spent = mono() - wipe_t0_;
        double each = done >= 3 && spent > 0 ? spent / done : wipe_mode_ == "ui" ? 4.0 : 1.3;
        if (likes && wipe_total_ > 0) {
            int left = std::max(0, wipe_total_ - wipe_n_);
            sub += "  \xC2\xB7  " + (left ? about(left * each) + " left" : std::string("almost done"));
        } else if (done >= 3) {
            char b[32];
            std::snprintf(b, sizeof b, "%.1f s each", each);
            sub += "  \xC2\xB7  " + std::string(b) + "  \xC2\xB7  running " + fmt_duration(spent);
        }
    } else if (likes && w["total"].as_num(-1) >= 0) {
        int64_t total = static_cast<int64_t>(w["total"].as_num());
        sub = commas(total) + " liked";
        if (total > 0) sub += "  \xC2\xB7  takes " + about(total * 1.3) + (total * 1.3 < 60 ? "" : ", longer if a window has to do it");
    } else {
        sub = signed_in() ? "On your profile" : "Sign in first";
    }
    app.label(t, sub, F().small, running ? Ink(GREEN) : Ink(&Theme::muted))->margin.t = 2;
    if (running) {
        r->add<Button>(wipe_stop_ ? "Stopping\xE2\x80\xA6" : "Stop", [this] { app.post([this] { stop_wipe(); }); },
                       Button::Secondary, nullptr, 36);
    } else {
        bool ask = confirm_kind_ == kind;
        std::string label = ask ? "Click again to remove all" : likes ? "Remove all likes" : "Remove all reposts";
        r->add<Button>(label, [this, kind] { app.post([this, kind] { wipe(kind); }); },
                       ask ? Button::Danger : Button::Primary, "\xEE\x9D\x8D", 36);
    }
    if (running) {
        if (likes && wipe_total_ > 0) {
            float k = std::clamp(static_cast<float>(wipe_n_) / wipe_total_, 0.0f, 1.0f);
            auto* bar = c->add<Painter>(0.0f, 6, [k](Canvas& cv, RectF rr) {
                cv.fill_rrect(rr, 3, T().card2);
                if (k > 0) cv.fill_rrect({rr.x, rr.y, std::max(6.0f, rr.w * k), rr.h}, 3, T().text);
            });
            bar->fixed_w = -1;
            bar->margin.t = 16;
        }
        auto* n = app.label(c, wipe_mode_ == "ui" ? "A browser window is open and removing them one by one. Close it or press Stop to end."
                                                  : wipe_note_,
                            F().small, Ink(&Theme::muted), true);
        n->margin.t = 12;
    } else if (w["when"].as_num() > 0) {
        app.label(c, "Last time: " + w["msg"].str() + "  \xC2\xB7  " + ago(w["when"].as_num()), F().small, Ink(&Theme::muted), true)
            ->margin.t = 12;
    }
}

bool TikTokUi::update_view(bool hidden) {
    if (hidden) return false;
    if (app.page() == "tt_stories" && badge() > 0 && GetForegroundWindow() == app.hwnd()) {
        if (overlay_n_ != 0) set_taskbar(0);
        if (!seen_timer_)
            seen_timer_ = app.after(5000, [this] {
                seen_timer_ = 0;
                if (app.category == "tiktok" && app.page() == "tt_stories") {
                    mark_seen();
                    refresh();
                }
            });
    }
    bool checking = stories_pending_ > 0;
    std::string key = std::string("tt") + (checking ? "1" : "0");
    if (key != app.btn_key_) {
        app.btn_key_ = key;
        if (checking) app.btn_->update_look("Checking\xE2\x80\xA6", Button::Secondary, "", false);
        else app.btn_->update_look("Check stories", Button::Primary, "", true);
    }
    std::string log;
    bool running = busy();
    if (checking) log = story_note_;
    else if (!wipe_kind_.empty())
        log = wipe_note_ + (wipe_n_ > 0 ? "  \xC2\xB7  " + commas(wipe_n_) + " removed" : "");
    else if (dl_busy_) log = dl_note_;
    else if (streak_busy_) log = "Sending a streak\xE2\x80\xA6";
    else if (!signed_in()) log = "Not signed in";
    else if (st_["stories_last"].as_num() > 0) log = "Stories checked " + ago(st_["stories_last"].as_num());
    else log = st_["people"].empty() ? "No one to watch yet" : "Stories not checked yet";
    std::string st = running ? "running" : "idle";
    app.status_lbl_->set_text(running ? "Working\xE2\x80\xA6" : signed_in() ? "Ready" : "Signed out");
    app.log_lbl_->set_text(log);
    if (app.dot_status_ != st || running) {
        app.dot_status_ = st;
        app.dot_->invalidate();
    }
    return running && anim().enabled;
}

void TikTokUi::refresh() {
    app.gate("tiktok");
    for (auto& p : tt_pages()) dirty_.insert(p.key);
    if (app.category == "tiktok" && dirty_.count(app.page())) render(app.page());
}

void TikTokUi::on_show(const std::string& key) {
    if (dirty_.count(key)) render(key);
}

void TikTokUi::on_theme() {
    for (auto& p : tt_pages()) dirty_.insert(p.key);
    if (app.shell_ && app.category == "tiktok" && dirty_.count(app.page())) render(app.page());
}

void TikTokUi::build_page(const std::string& key, Box* p) {
    if (key == "tt_streak") app.header(p, key, "Streaks", "One message a day in the chats you pick, so your streaks stay alive. Only works while Yoizentra is open.");
    else if (key == "tt_stories") app.header(p, key, "Stories", "New stories from the people you add are saved as they go up.");
    else if (key == "tt_download") app.header(p, key, "Download", "A TikTok from its link, without the watermark, or someone's profile picture from their name.");
    else if (key == "tt_account") app.header(p, key, "Account", "Your TikTok sign-in and where downloads go.");
    else if (key == "tt_likes") app.header(p, key, "Likes", "Unlike every video you ever liked, in one go.");
    else if (key == "tt_reposts") app.header(p, key, "Reposts", "Take back every repost on your profile, in one go.");
    boxes_[key] = col(p);
    dirty_.insert(key);
    render(key);
}

void TikTokUi::render(const std::string& key) {
    auto it = boxes_.find(key);
    if (it == boxes_.end() || !app.built(key)) return;
    dirty_.erase(key);
    Box* b = it->second;
    b->clear();
    if (key == "tt_streak") fill_streak(b);
    else if (key == "tt_stories") fill_stories(b);
    else if (key == "tt_download") fill_download(b);
    else if (key == "tt_account") fill_account(b);
    else if (key == "tt_likes") fill_wipe(b, "likes");
    else if (key == "tt_reposts") fill_wipe(b, "reposts");
    bump_layout_gen();
    app.relayout();
}

gfx::Image::Ptr TikTokUi::thumb(const fs::path& p) {
    if (p.empty()) return nullptr;
    auto it = thumbs_.find(p.wstring());
    if (it != thumbs_.end()) return it->second;
    gfx::Image::Ptr im;
    std::error_code ec;
    if (fs::exists(p, ec))
        if (auto full = gfx::Image::load_file(p.wstring()))
            if (full->w() > 0 && full->h() > 0) {
                float k = std::min(1.0f, 240.0f / std::max(full->w(), full->h()));
                im = k < 1 ? full->resized(std::max(1, static_cast<int>(full->w() * k)), std::max(1, static_cast<int>(full->h() * k)))
                           : full;
            }
    thumbs_[p.wstring()] = im;
    return im;
}

void TikTokUi::need_sign_in(Box* b) {
    if (signed_in()) return;
    Card* c = b->add<Card>(20);
    c->margin.b = 14;
    Box* r = ui::row(c, 14);
    r->cross = Align::Center;
    r->add<Painter>(40, 40, [](Canvas& cv, RectF rr) {
        cv.fill_rrect(rr, 11, T().card2);
        paint_mark(cv, rr.inset(10, 10, 10, 10), T().text);
    });
    Box* t = col(r);
    t->flex = 1;
    app.label(t, "Not signed in to TikTok", F().bodyb);
    app.label(t, "Sign in once in the window that opens. Yoizentra never sees your password.", F().small, Ink(&Theme::muted), true)
        ->margin.t = 2;
    r->add<Button>("Sign in", [this] { sign_in(); }, Button::Primary, nullptr, 34);
}

void TikTokUi::fill_streak(Box* b) {
    need_sign_in(b);
    Card* c = b->add<Card>();
    app.row(c, "Save streaks", "Sends the message once a day to every chat below, and never twice.",
            std::make_unique<Toggle>(&v_streak), false);
    auto f = std::make_unique<Field>(&v_text, false, 120, HAlign::Center);
    app.row(c, "Message", "", std::move(f));
    app.row(c, "Send from", "",
            std::make_unique<Segmented>(&v_after, std::vector<std::pair<std::string, std::string>>{
                                                      {"0", "Any time"}, {"12", "12:00"}, {"18", "18:00"}, {"21", "21:00"}}));

    Card* keep = b->add<Card>(14);
    keep->margin.t = 12;
    Box* kr = ui::row(keep, 12);
    kr->cross = Align::Center;
    app.label(kr, glyph::INFO, F().icon, Ink(&Theme::muted));
    app.label(kr, "The dots are only sent while Yoizentra runs in the background, so keep it in the tray or open it at least once a day. "
                  "This may change in the future.",
              F().small, Ink(&Theme::muted), true)
        ->flex = 1;

    app.section(b, "Chats");
    std::string day = today();
    for (auto& ch : st_["chats"].arr()) {
        std::string name = ch["name"].str(), r = ch["r"].str();
        Card* k = b->add<Card>(14);
        k->margin.b = 8;
        Box* row = ui::row(k, 12);
        row->cross = Align::Center;
        bool done = ch["sent"].str() == day;
        row->add<Painter>(36, 36, [done](Canvas& cv, RectF rr) {
            cv.fill_rrect(rr, 9, T().card2);
            gfx::Font f{gfx::icon_family(), 15, 400};
            cv.text(done ? "\xEE\xA5\x85" : "\xEE\xA5\x85", f, rr, done ? T().text : T().faint, HAlign::Center, VAlign::Middle);
        });
        Box* t = col(row);
        t->flex = 1;
        app.label(t, name, F().bodyb);
        std::string st;
        Ink ink = Ink(&Theme::muted);
        if (r == "sending") st = "Sending\xE2\x80\xA6";
        else if (done) {
            st = r == "already" ? "Already sent today" : "Sent today";
            if (ch["at"].as_num() > 0 && r != "already") st += " at " + local_time_str("%H:%M", ch["at"].as_num());
            ink = Ink(GREEN);
        } else if (r == "no_chat") {
            st = "Couldn't find this chat";
            std::vector<std::string> names;
            for (auto& n : ch["names"].arr())
                if (names.size() < 5) names.push_back(n.str());
            if (!names.empty()) st += "  \xC2\xB7  your chats: " + join(names, ", ");
            ink = Ink(DANGER);
        } else if (r == "failed" || r == "no_box" || r == "no_list") {
            st = "Didn't go through, trying again soon";
            ink = Ink(DANGER);
        } else {
            st = "Not sent today";
        }
        app.label(t, st, F().small, ink, true)->margin.t = 2;
        row->add<Button>("Send now", [this, name] { send_streak(name, true); }, Button::Secondary, nullptr, 32);
        row->add<IconButton>(glyph::CLOSE, [this, name] {
            Json keep = Json::array();
            for (auto& x : st_["chats"].arr())
                if (lower(x["name"].str()) != lower(name)) keep.push_back(x);
            st_["chats"] = keep;
            save();
            refresh();
        });
    }
    Card* add = b->add<Card>(14);
    Box* ar = ui::row(add, 10);
    ar->cross = Align::Center;
    auto* fld = ar->add<Field>(&v_add_chat, false, 240);
    fld->flex = 1;
    fld->fixed_w = -1;
    fld->placeholder = "The chat's name, as TikTok shows it";
    auto add_fn = [this] { app.post([this] {
        std::string n = trim(v_add_chat.get());
        if (n.empty()) return;
        chat(n);
        v_add_chat.set("");
        save();
        refresh();
        app.after(800, [this] { if (signed_in()) streak_due(); });
    }); };
    fld->on_enter_key = add_fn;
    ar->add<Button>("Add", add_fn, Button::Primary, glyph::ADD, 34);
    ar->add<Button>(loading_chats_ ? "Loading\xE2\x80\xA6" : "Pick from chats", [this] { load_chat_names(); },
                    Button::Secondary, nullptr, 34);
    if (loading_chats_ && chat_names_.empty()) {
        auto* sk = add->add<Skeleton>(2, 44, false);
        sk->margin.t = 12;
    }
    if (!chat_names_.empty()) {
        Box* picks = col(add, 6);
        picks->margin.t = 12;
        Box* line = nullptr;
        int in_line = 0;
        for (auto& n : chat_names_) {
            bool have = false;
            for (auto& x : st_["chats"].arr())
                if (lower(x["name"].str()) == lower(n)) have = true;
            if (have) continue;
            if (!line || in_line == 4) {
                line = ui::row(picks, 6);
                line->cross = Align::Center;
                in_line = 0;
            }
            ++in_line;
            line->add<Button>(ellipsize(n, 22), [this, n] {
                chat(n);
                save();
                refresh();
                app.after(800, [this] { if (signed_in()) streak_due(); });
            }, Button::Chip, glyph::ADD, 30);
        }
    }
}

void TikTokUi::file_row(Box* b, const Json& x, bool story) {
    Card* c = b->add<Card>(12);
    c->margin.b = 8;
    Box* r = ui::row(c, 14);
    r->cross = Align::Center;
    auto img = thumb(fs::path(widen(x["thumb"].str())));
    bool video = false;
    std::wstring first;
    for (auto& f : x["files"].arr()) {
        if (first.empty()) first = widen(f.str());
        if (contains(f.str(), ".mp4")) {
            video = true;
            first = widen(f.str());
        }
    }
    bool avatar = x["kind"].str() == "avatar";
    auto* cover = r->add<Painter>(avatar ? 52.0f : 44.0f, 58, [img, video, avatar](Canvas& cv, RectF rr) {
        if (avatar) rr = {rr.x, rr.cy() - 26, 52, 52};
        float rad = avatar ? rr.w / 2 : 8;
        if (img && img->w() > 0 && img->h() > 0) {
            float k = std::max(rr.w / img->w(), rr.h / img->h());
            float w = img->w() * k, h = img->h() * k;
            cv.push_layer(rr, rad);
            cv.image(*img, {rr.cx() - w / 2, rr.cy() - h / 2, w, h});
            cv.pop_layer();
        } else {
            cv.fill_rrect(rr, rad, T().card2);
        }
        if (video) {
            gfx::Font f{gfx::icon_family(), 13, 400};
            cv.text(glyph::PLAY, f, rr, Color::hex("#ffffff"), HAlign::Center, VAlign::Middle);
        }
    });
    if (!first.empty()) {
        cover->click = [first](const MouseEv&) { platform::open_folder(first); };
        cover->cur = Cursor::Hand;
    }
    Box* t = col(r);
    t->flex = 1;
    Box* top = ui::row(t, 8);
    top->cross = Align::Center;
    std::string user = x["user"].str();
    app.label(top, "@" + user, F().bodyb);
    if (story && x["new"].truthy()) {
        top->add<Painter>(38, 18, [](Canvas& cv, RectF rr) {
            cv.fill_rrect(rr, 9, T().text);
            cv.text("New", F().tiny, rr, T().bg, HAlign::Center, VAlign::Middle);
        });
    }
    std::vector<std::string> meta;
    std::string title = trim(x["title"].str());
    if (!title.empty()) meta.push_back(ellipsize(title, 60));
    if (story) meta.push_back(video ? "video story" : "photo story");
    else if (x["kind"].str() == "video") meta.push_back(video ? "video" : "photos");
    meta.push_back((story ? "saved " : "") + ago(x["when"].as_num()));
    app.label(t, join(meta, "  \xC2\xB7  "), F().small, Ink(&Theme::muted))->margin.t = 3;
    fs::path dir = first.empty() ? user_dir(user) : fs::path(first).parent_path();
    r->add<IconButton>(glyph::FOLDER, [dir] { platform::open_folder(dir.wstring()); });
}

void TikTokUi::fill_download(Box* b) {
    need_sign_in(b);
    Card* c = b->add<Card>(18);
    Box* r = ui::row(c, 10);
    r->cross = Align::Center;
    auto* f = r->add<Field>(&v_input, false, 300);
    f->flex = 1;
    f->fixed_w = -1;
    f->placeholder = "tiktok.com/@someone/video/\xE2\x80\xA6  or  @someone";
    f->on_enter_key = [this] { download(v_input.get()); };
    r->add<Button>(dl_busy_ ? "Downloading\xE2\x80\xA6" : "Download", [this] { download(v_input.get()); },
                   dl_busy_ ? Button::Secondary : Button::Primary, "\xEE\xA2\x96", 36);
    r->add<Button>("Folder", [this] {
        std::error_code ec;
        fs::create_directories(folder(), ec);
        platform::open_folder(folder().wstring());
    }, Button::Secondary, glyph::FOLDER, 36);
    Box* fr = ui::row(c, 10);
    fr->cross = Align::Center;
    fr->margin.t = 12;
    auto* fp = app.label(fr, narrow(folder().wstring()), F().small, Ink(&Theme::muted));
    fp->flex = 1;
    fr->add<Button>("Change", [this] { choose_folder(); }, Button::Ghost, nullptr, 28);
    app.label(c, "Videos are saved without the TikTok watermark.", F().small, Ink(&Theme::muted))->margin.t = 8;
    if (dl_busy_ && !dl_note_.empty()) app.label(c, dl_note_, F().small, Ink(&Theme::muted))->margin.t = 10;

    const Json& d = st_["downloads"];
    if (d.empty()) return;
    app.section(b, "Downloaded");
    for (auto& x : d.arr()) file_row(b, x, false);
}

void TikTokUi::fill_stories(Box* b) {
    need_sign_in(b);
    Card* c = b->add<Card>();
    app.row(c, "Watch stories", "Checks the people below and saves every new story: the video and its picture.",
            std::make_unique<Toggle>(&v_stories), false);
    app.row(c, "Check every", "",
            std::make_unique<Segmented>(&v_every, std::vector<std::pair<std::string, std::string>>{
                                                      {"15", "15 min"}, {"30", "30 min"}, {"60", "1 h"}}));
    app.row(c, "Open the story when needed", "If TikTok doesn't list it, Yoizentra opens it. They can see you as a viewer.",
            std::make_unique<Toggle>(&v_viewer));
    app.row(c, "Notify me", "A red number on the taskbar and a notification for each new story.",
            std::make_unique<Toggle>(&v_notify));

    app.section(b, "People");
    for (auto& p : st_["people"].arr()) {
        std::string user = p["user"].str();
        Card* k = b->add<Card>(14);
        k->margin.b = 8;
        Box* row = ui::row(k, 12);
        row->cross = Align::Center;
        auto img = thumb(fs::path(widen(p["pic"].str())));
        auto* pic = row->add<Picture>(38, 19);
        pic->img = img ? img->square() : nullptr;
        pic->placeholder = user.substr(0, 1);
        Box* t = col(row);
        t->flex = 1;
        Box* top = ui::row(t, 8);
        top->cross = Align::Center;
        app.label(top, "@" + user, F().bodyb);
        if (!p["nick"].str().empty()) app.label(top, p["nick"].str(), F().small, Ink(&Theme::muted));
        int saved = 0;
        for (auto& s : st_["stories"].arr())
            if (s["user"].str() == user) ++saved;
        std::vector<std::string> meta;
        if (!p["err"].str().empty()) meta.push_back(p["err"].str());
        else if (p["last"].as_num() > 0) {
            int up = static_cast<int>(p["up"].as_int());
            meta.push_back(up ? std::to_string(up) + (up == 1 ? " story up" : " stories up") : "No story up");
            meta.push_back("checked " + ago(p["last"].as_num()));
        } else meta.push_back("Not checked yet");
        meta.push_back(std::to_string(saved) + " saved");
        app.label(t, join(meta, "  \xC2\xB7  "), F().small, p["err"].str().empty() ? Ink(&Theme::muted) : Ink(DANGER))->margin.t = 2;
        row->add<Button>("Check", [this, user] { app.post([this, user] {
            if (!signed_in()) return sign_in();
            check_person(user, true);
            story_note_ = "Checking @" + user + "\xE2\x80\xA6";
            app.schedule_tick(50);
            refresh();
        }); }, Button::Secondary, nullptr, 32);
        fs::path dir = user_dir(user);
        row->add<IconButton>(glyph::FOLDER, [dir] {
            std::error_code ec;
            fs::create_directories(dir, ec);
            platform::open_folder(dir.wstring());
        });
        row->add<IconButton>(glyph::CLOSE, [this, user] { app.post([this, user] {
            Json keep = Json::array();
            for (auto& x : st_["people"].arr())
                if (x["user"].str() != user) keep.push_back(x);
            st_["people"] = keep;
            save();
            refresh();
        }); });
    }
    Card* add = b->add<Card>(14);
    Box* ar = ui::row(add, 10);
    ar->cross = Align::Center;
    auto* fld = ar->add<Field>(&v_add_person, false, 240);
    fld->flex = 1;
    fld->fixed_w = -1;
    fld->placeholder = "@name or a profile link, more than one with commas";
    auto add_fn = [this] { app.post([this] {
        std::string all = v_add_person.get();
        for (char& ch : all)
            if (ch == ';' || ch == '\n' || ch == ' ') ch = ',';
        std::vector<std::string> added, bad;
        size_t s = 0;
        while (s <= all.size()) {
            size_t e = all.find(',', s);
            std::string part = trim(all.substr(s, e == std::string::npos ? std::string::npos : e - s));
            s = e == std::string::npos ? all.size() + 1 : e + 1;
            if (part.empty()) continue;
            auto t = tiktok::parse(part);
            if (t.user.empty()) {
                bad.push_back(part);
                continue;
            }
            person(t.user);
            added.push_back(t.user);
        }
        if (!bad.empty()) app.toast("Not a TikTok name: " + join(bad, ", "), glyph::WARN);
        if (added.empty()) return;
        v_add_person.set("");
        save();
        refresh();
        if (signed_in() && v_stories.get())
            for (auto& u : added) check_person(u, false);
    }); };
    fld->on_enter_key = add_fn;
    ar->add<Button>("Add", add_fn, Button::Primary, glyph::ADD, 34);

    app.section(b, "Webhook");
    Card* w = b->add<Card>();
    app.label(w, "Webhook URL", F().bodyb);
    app.label(w, "Every new story goes there too, picture and video. Discord, or anything that takes JSON.", F().small,
              Ink(&Theme::muted), true)
        ->margin.t = 2;
    auto* hf = w->add<Field>(&v_hook, true);
    hf->fixed_w = -1;
    hf->margin.t = 10;
    hf->placeholder = "https://discord.com/api/webhooks/\xE2\x80\xA6";
    app.row(w, "Downloads too", "Also sends what you download by hand.", std::make_unique<Toggle>(&v_hook_dl));
    auto* tb = w->add<Button>("Send a test", [this] { webhook("Yoizentra TikTok webhook works.", {}, true); },
                              Button::Secondary, "\xEE\x9C\xA4", 34);
    tb->align = Align::Start;
    tb->margin.t = 16;

    const Json& s = st_["stories"];
    Box* head = ui::row(b, 10);
    head->cross = Align::Center;
    head->margin = Pad(0, 6, 0, 0);
    Box* hl = col(head);
    hl->flex = 1;
    app.section(hl, "Saved stories");
    head->add<Button>("Open folder", [this] {
        std::error_code ec;
        fs::create_directories(folder(), ec);
        platform::open_folder(folder().wstring());
    }, Button::Secondary, glyph::FOLDER, 30);
    if (s.empty()) {
        Card* e = b->add<Card>(20);
        app.label(e, "No stories saved yet.", F().bodyb);
        return;
    }
    for (auto& x : s.arr()) file_row(b, x, true);
}

void TikTokUi::fill_account(Box* b) {
    Card* c = b->add<Card>(20);
    c->margin.b = 12;
    Box* r = ui::row(c, 14);
    r->cross = Align::Center;
    r->add<Painter>(44, 44, [](Canvas& cv, RectF rr) {
        cv.fill_rrect(rr, 12, T().card2);
        RectF in = rr.inset(11, 11, 11, 11);
        paint_mark(cv, in, T().text);
    });
    Box* t = col(r);
    t->flex = 1;
    app.label(t, "TikTok", F().h2);
    std::string who = account_name();
    app.label(t, who.empty() ? "Not signed in" : who, F().small, who.empty() ? Ink(&Theme::muted) : Ink(GREEN))->margin.t = 2;
    if (who.empty()) r->add<Button>("Sign in", [this] { sign_in(); }, Button::Primary, "\xEE\xA3\x97", 36);
    else r->add<Button>("Sign out", [this] { sign_out(); }, Button::Secondary, nullptr, 36);

    app.section(b, "Downloads");
    Card* d = b->add<Card>(18);
    Box* fr = ui::row(d, 12);
    fr->cross = Align::Center;
    Box* ft = col(fr);
    ft->flex = 1;
    app.label(ft, "Folder", F().bodyb);
    app.label(ft, narrow(folder().wstring()), F().small, Ink(&Theme::muted), true)->margin.t = 2;
    fr->add<Button>("Change", [this] { choose_folder(); }, Button::Secondary, nullptr, 32);
    fr->add<Button>("Open", [this] {
        std::error_code ec;
        fs::create_directories(folder(), ec);
        platform::open_folder(folder().wstring());
    }, Button::Secondary, glyph::FOLDER, 32);
}

std::pair<std::string, std::string> TikTokUi::rpc_status() const {
    if (!wipe_kind_.empty()) {
        std::string head = "Removing TikTok " + wipe_kind_;
        if (wipe_total_ > 0) return {head, std::to_string(wipe_n_) + " of " + std::to_string(wipe_total_)};
        return {head, wipe_n_ ? std::to_string(wipe_n_) + " removed" : "Getting started"};
    }
    if (dl_busy_) return {"Downloading a TikTok", "Saving the video"};
    if (streak_busy_) return {"Keeping a TikTok streak", "Sending today's message"};
    if (stories_pending_ > 0) return {"Checking TikTok stories", "Looking for new ones"};
    return {};
}

}
