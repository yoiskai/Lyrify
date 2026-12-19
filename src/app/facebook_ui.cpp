#include "app/facebook_ui.h"

#include <shlobj.h>
#include <shobjidl.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <functional>

#include "app/games_browser.h"
#include "app/wrapped_ui.h"
#include "core/base64.h"
#include "core/format.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "net/http.h"
#include "platform/win.h"
#include "tiktok/tiktok.h"

namespace ly::app {

namespace {

const char* G(char32_t cp) {
    static std::map<char32_t, std::string> cache;
    auto& s = cache[cp];
    if (s.empty()) append_utf8(s, cp);
    return s.c_str();
}

const std::vector<PageDef>& fb_pages() {
    static const std::vector<PageDef> p = {
        {"fb_photos", G(0xE722), "Chat photos"},
        {"fb_gallery", G(0xE8B9), "Gallery"},
        {"fb_config", G(0xE713), "Settings"},
        {"fb_account", G(0xE77B), "Account"},
    };
    return p;
}

fs::path state_path() { return data_dir() / L"facebook.json"; }

fs::path default_folder() { return downloads_folder(L" Facebook"); }

const wchar_t* KNOWN_FILE = L".saved.txt";

void adopt_known(const fs::path& dir) {
    std::error_code ec;
    if (!fs::exists(dir, ec) || fs::exists(dir / KNOWN_FILE, ec)) return;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        std::wstring n = e.path().filename().wstring();
        if (n.size() > 11 && n[0] == L'.' && n.compare(n.size() - 10, 10, L"_saved.txt") == 0) {
            fs::rename(e.path(), dir / KNOWN_FILE, ec);
            return;
        }
    }
}

std::set<std::string> read_known(const fs::path& dir) {
    std::set<std::string> out;
    adopt_known(dir);
    std::ifstream f(dir / KNOWN_FILE);
    std::string line;
    while (std::getline(f, line)) {
        line = trim(line);
        if (!line.empty()) out.insert(line);
    }
    std::error_code ec;
    if (fs::exists(dir, ec))
        for (auto& e : fs::directory_iterator(dir, ec))
            if (e.is_regular_file()) out.insert(narrow(e.path().filename().wstring()));
    return out;
}

std::string protect(const std::string& plain) {
    if (plain.empty()) return "";
    DATA_BLOB in{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()))}, out{};
    if (!CryptProtectData(&in, L"Yoizentra Messenger PIN", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return "";
    std::string r = base64_encode(std::string_view(reinterpret_cast<char*>(out.pbData), out.cbData));
    LocalFree(out.pbData);
    return r;
}
std::string unprotect(const std::string& b64) {
    if (b64.empty()) return "";
    std::string raw = base64_decode(b64);
    DATA_BLOB in{static_cast<DWORD>(raw.size()), reinterpret_cast<BYTE*>(raw.data())}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return "";
    std::string r(reinterpret_cast<char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return r;
}

std::string ext_of(const std::string& type) {
    if (type.find("png") != std::string::npos) return ".png";
    if (type.find("webp") != std::string::npos) return ".webp";
    if (type.find("gif") != std::string::npos) return ".gif";
    if (type.find("mp4") != std::string::npos || type.find("video") != std::string::npos) return ".mp4";
    return ".jpg";
}

const char* BASE_JS = R"JS(
const vis=e=>!!(e&&e.getClientRects().length);
const txt=()=>(document.body&&document.body.innerText)||'';
const outNow=()=>/^\/login/.test(location.pathname)||(!!document.querySelector('input[name="email"]')&&!!document.querySelector('input[name="pass"]'));
const ASK_RE=/enter your pin|your pin|restore (your )?(chat history|messages|chats)|create a pin|enter your code|confirm (it'?s|that it'?s) you|wpisz (sw[oó]j )?(kod )?pin|kod pin|przywr[oó][cć]|odzyskaj (wiadomo|czat|histori)|zweryfikuj/i;
const askNow=()=>{
  if(/^\/(checkpoint|two_step|auth_platform)/.test(location.pathname))return true;
  for(const d of document.querySelectorAll('[role="dialog"]'))if(vis(d)&&ASK_RE.test(d.innerText||''))return true;
  return [...document.querySelectorAll('input')].some(i=>vis(i)&&/pin/i.test((i.getAttribute('aria-label')||'')+' '+(i.getAttribute('name')||'')+' '+(i.getAttribute('autocomplete')||'')));
};
let asked=false;
let pinTries=0;
const pinBox=()=>{
  for(const d of document.querySelectorAll('[role="dialog"]')){
    if(!vis(d)||!ASK_RE.test(d.innerText||''))continue;
    const ins=[...d.querySelectorAll('input')].filter(i=>vis(i)&&!/checkbox|radio|hidden/.test(i.type));
    if(ins.length)return {d,ins};
  }
  const ins=[...document.querySelectorAll('input')].filter(i=>vis(i)&&/pin/i.test((i.getAttribute('aria-label')||'')+' '+(i.getAttribute('name')||'')+' '+(i.getAttribute('autocomplete')||'')));
  return ins.length?{d:ins[0].closest('form,[role="dialog"]')||document.body,ins}:null;
};
const ask=async()=>{
  if(!askNow()){if(asked){asked=false;send({state:'ok_now'});}return false;}
  const pb=HAVE_PIN&&pinTries<2?pinBox():null;
  if(pb){
    pinTries++;
    for(const i of pb.ins)if(i.value){i.select&&i.select();}
    const first=pb.ins[0];first.focus();first.click();await sleep(300);
    send({state:'pin'});
    await sleep(2500);
    const go=[...pb.d.querySelectorAll('[role="button"],button')].find(b=>vis(b)&&!b.disabled&&
      /^(continue|next|submit|ok|done|dalej|kontynuuj|potwierd\w*|gotowe)$/i.test(((b.innerText||'').trim()||b.getAttribute('aria-label')||'').trim()));
    if(go)go.click();
    await sleep(3000);
    if(!askNow()){send({state:'pin_ok'});return false;}
    if(/wrong|incorrect|try again|nieprawid\w*|b[łl][eę]dny|niepoprawn\w*|spr[oó]buj ponownie/i.test(pb.d.innerText||'')){send({state:'pin_wrong'});pinTries=9;}
    return true;
  }
  if(!asked){asked=true;send({state:'need_you'});}
  return true;
};
const scrollerOf=el=>{for(let e=el;e&&e!==document.body;e=e.parentElement){const s=getComputedStyle(e);
  if(/(auto|scroll)/.test(s.overflowY)&&e.scrollHeight>e.clientHeight+40)return e;}return null;};
const chatLinks=()=>[...document.querySelectorAll('a[href*="/messages/t/"],a[href*="/messages/e2ee/t/"]')];
)JS";

const char* ME_JS = R"JS(
for(let i=0;i<30;i++){
  if(outNow()){send({state:'done',name:''});return;}
  const t=document.title.replace(/^\(\d+\)\s*/,'').split('|')[0].trim();
  if(t&&!/^facebook$/i.test(t)&&i>3){send({state:'done',name:t});return;}
  await sleep(500);
}
send({state:'done',name:''});
)JS";

const char* CHATS_JS = R"JS(
const links=new Map();let calm=0;
for(let i=0;i<70;i++){
  if(outNow()){send({state:'done',r:'signed_out'});return;}
  if(await ask()){await sleep(1500);continue;}
  const before=links.size;
  for(const a of chatLinks()){
    const m=(a.getAttribute('href')||'').match(/\/messages\/(e2ee\/)?t\/([^/?#]+)/);if(!m)continue;
    const link='https://www.facebook.com/messages/'+(m[1]||'')+'t/'+m[2]+'/';
    if(links.has(link))continue;
    const lines=(a.innerText||'').split('\n').map(x=>x.trim()).filter(Boolean);
    const name=(lines[0]||a.getAttribute('aria-label')||'').slice(0,80);
    if(name)links.set(link,name);
  }
  if(links.size>=LIMIT)break;
  calm=links.size===before?calm+1:0;
  if(links.size&&calm>=8)break;
  const a0=chatLinks()[0],sc=a0&&scrollerOf(a0);
  if(sc&&i%2===1)sc.scrollTop+=sc.clientHeight;
  await sleep(450);
}
send({state:'done',r:links.size?'ok':'none',chats:[...links].map(([link,name])=>({link,name})),url:location.href.slice(0,120)});
)JS";

const char* MEDIA_JS = R"JS(
const known=new Set(KNOWN);
const keyOf=u=>{try{const x=new URL(u,location.href);if(x.protocol==='blob:'||x.protocol==='data:')return '';return decodeURIComponent(x.pathname.split('/').pop());}catch(e){return '';}};
const scrolls=e=>{const s=getComputedStyle(e);return /(auto|scroll)/.test(s.overflowY);};
const composer=()=>{
  const all=[...document.querySelectorAll('[role="textbox"][contenteditable="true"],div[contenteditable="true"],textarea')].filter(vis)
    .filter(e=>{const r=e.getBoundingClientRect();return r.width>=150&&r.top>innerHeight*0.45;});
  const named=all.filter(e=>/message|wiadomo|aa|napisz/i.test((e.getAttribute('aria-label')||'')+' '+(e.getAttribute('aria-placeholder')||'')+' '+(e.getAttribute('placeholder')||'')));
  return (named.length?named:all).sort((a,b)=>b.getBoundingClientRect().top-a.getBoundingClientRect().top)[0]||null;
};
let col=null;
const findSc=()=>{
  const c=composer();const cr=c&&c.getBoundingClientRect();
  const g=document.querySelector('[aria-label*="Messages in conversation" i],[aria-label*="Wiadomo" i][role="grid"],[role="main"] [role="grid"]');
  let best=null,bs=0;
  for(const e of document.querySelectorAll('div')){
    if(e.clientHeight<120||!scrolls(e))continue;
    if(e.querySelectorAll('a[href*="/messages/t/"],a[href*="/messages/e2ee/t/"]').length>2)continue;
    const r=e.getBoundingClientRect();
    let score=r.width*r.height;
    if(cr){if(r.right<cr.left+10||r.left>cr.right-10||r.top>cr.top)continue;score*=4;}
    if(g&&(e.contains(g)||g.contains(e)))score*=3;
    if(e.scrollHeight>e.clientHeight+40)score*=2;
    if(score>bs){bs=score;best=e;}
  }
  if(best){const r=best.getBoundingClientRect();col={l:r.left,r:r.right,t:r.top,b:cr?cr.top:r.bottom};}
  else if(cr){col={l:cr.left-40,r:cr.right+40,t:60,b:cr.top};}
  return best;
};
let sc=null;
for(let i=0;i<90;i++){
  if(outNow()){send({state:'done',r:'signed_out'});return;}
  if(await ask()){await sleep(1500);continue;}
  if(i>6){sc=findSc();if(sc||(col&&i>20))break;}
  await sleep(400);
}
if(!sc&&!col){send({state:'done',r:'no_chat',url:location.href.slice(0,120),text:txt().replace(/\s+/g,' ').slice(0,200)});return;}
if(sc){sc.scrollTop=sc.scrollHeight;await sleep(600);}
await sleep(1500);
send({state:'step',step:'chat open',saved:0,seen:0});
const inCol=e=>{const r=e.getBoundingClientRect();if(!col)return true;const cx=(r.left+r.right)/2;
  if(!(cx>=col.l&&cx<=col.r&&r.top<col.b+5))return false;
  if(THEIRS)return cx<col.l+(col.r-col.l)*0.45;
  return true;};
const photoSrc=e=>{
  if(e.tagName==='IMG')return e.currentSrc||e.src||'';
  const m=(getComputedStyle(e).backgroundImage||'').match(/url\(["']?(.*?)["']?\)/);return m?m[1]:'';
};
const ok=(e,s)=>{const r=e.getBoundingClientRect();if(r.width<60||r.height<60)return false;
  if(!s||/\/t39\.1997-6\/|emoji|static\.xx\.fbcdn|rsrc\.php|\/images\/emoji|\.svg/.test(s))return false;
  if(e.closest('a[href*="/messages/t/"],a[href*="/messages/e2ee/t/"],[role="navigation"],[role="banner"],[role="dialog"]'))return false;
  return inCol(e);};
const pictures=()=>{
  const root=sc||document;const out=[];
  for(const e of root.querySelectorAll('img')){const s=photoSrc(e);if(ok(e,s))out.push({e,u:s,v:false});}
  for(const e of root.querySelectorAll('div[style*="background-image"]')){const s=photoSrc(e);if(ok(e,s))out.push({e,u:s,v:false});}
  if(VIDEOS)for(const v of root.querySelectorAll('video')){const s=v.currentSrc||v.src||'';if(s&&!s.startsWith('blob:')&&inCol(v))out.push({e:v,u:s,v:true});}
  return out;
};
const grab=async u=>{
  if(/^https?:/.test(u)){
    try{const r=await fetch(u,{credentials:'omit',mode:'cors'});if(r.ok){const b=await r.blob();if(b.size>=300)return await pack(b,u);}}catch(e){}
    return {url:u,key:keyOf(u)};
  }
  const r=await fetch(u);if(!r.ok)throw new Error('http '+r.status);
  return await pack(await r.blob(),u);
};
const pack=async(b,u)=>{
  if(b.size>45e6)throw new Error('too big');if(b.size<300)throw new Error('tiny');
  const data=await new Promise((ok2,no)=>{const fr=new FileReader();fr.onload=()=>ok2(String(fr.result).split(',')[1]||'');fr.onerror=()=>no(fr.error);fr.readAsDataURL(b);});
  let key=u?keyOf(u):"";
  if(!key){const h=await crypto.subtle.digest('SHA-1',await b.arrayBuffer());key=[...new Uint8Array(h)].map(x=>x.toString(16).padStart(2,'0')).join('').slice(0,24);}
  return {data,type:b.type,key};
};
const viaCanvas=async el=>{
  if(!el||el.tagName!=='IMG')throw new Error('no img');
  if(!el.complete||!el.naturalWidth){await new Promise(r=>{el.onload=r;setTimeout(r,3000);});}
  if(!el.naturalWidth)throw new Error('not loaded');
  const c=document.createElement('canvas');c.width=el.naturalWidth;c.height=el.naturalHeight;
  c.getContext('2d').drawImage(el,0,0);
  const b=await new Promise((ok2,no)=>{try{c.toBlob(x=>x?ok2(x):no(new Error('canvas')),'image/jpeg',0.95);}catch(e){no(e);}});
  return await pack(b,'');
};
const snap=async(el,tk)=>{
  el.scrollIntoView({block:'center'});await sleep(700);
  const r=el.getBoundingClientRect();if(r.width<40||r.height<40)return false;
  send({state:'snap',x:r.left+scrollX,y:r.top+scrollY,w:r.width,h:r.height,key:tk,saved:saved+1,seen});
  await sleep(1200);return true;
};
let full=FULL,fullFails=0;
const bigger=async img=>{
  const r0=img.getBoundingClientRect(),a0=r0.width*r0.height,pos=sc?sc.scrollTop:0,path=location.pathname;
  (img.closest('a,[role="button"],[role="link"]')||img).click();
  let src='';
  for(let i=0;i<16&&!src;i++){await sleep(200);
    for(const e of document.querySelectorAll('img')){if(sc&&sc.contains(e))continue;const r=e.getBoundingClientRect();const s=e.currentSrc||e.src||'';
      if(r.width*r.height>Math.max(a0*1.3,240*240)&&s&&!s.startsWith('data:')){src=s;break;}}}
  const dlg=document.querySelector('[role="dialog"]');
  const x=dlg&&[...dlg.querySelectorAll('[aria-label]')].find(b=>/^(close|zamknij)$/i.test(b.getAttribute('aria-label')||''));
  if(x)x.click();else document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',code:'Escape',keyCode:27,bubbles:true}));
  await sleep(400);
  if(location.pathname!==path){history.back();await sleep(1500);}
  if(sc&&!document.contains(sc))sc=findSc();
  if(sc)sc.scrollTop=pos;
  return src;
};
const looks=()=>{const all=[...document.querySelectorAll('img')].filter(vis);
  return 'imgs '+all.length+' big '+all.filter(e=>{const r=e.getBoundingClientRect();return r.width>=60&&r.height>=60;}).length+
    ' blob '+all.filter(e=>(e.currentSrc||e.src||'').startsWith('blob:')).length+
    ' | box '+(sc?(sc.scrollHeight+'/'+sc.clientHeight+' '+(sc.getAttribute('aria-label')||sc.getAttribute('role')||'')):'none')+
    ' | page '+innerWidth+'x'+innerHeight+' | col '+(col?[col.l,col.r,col.t,col.b].map(Math.round).join(','):'none')+' | typing box '+(composer()?'yes':'no')+
    ' | dialogs '+[...document.querySelectorAll('[role="dialog"]')].filter(vis).map(d=>(d.innerText||'').replace(/\s+/g,' ').slice(0,80)).join(' / ');};
const done=new Set();let saved=0,seen=0,knownRun=0,still=0;const start=Date.now();
while(Date.now()-start<MAXMS){
  if(outNow()){send({state:'done',r:'signed_out',saved,seen});return;}
  if(await ask()){await sleep(1500);continue;}
  if(sc&&!document.contains(sc))sc=findSc();
  const items=pictures();
  items.sort((a,b)=>b.e.getBoundingClientRect().top-a.e.getBoundingClientRect().top);
  for(const it of items){
    const tk=keyOf(it.u)||it.u.slice(-90);
    if(done.has(tk))continue;done.add(tk);seen++;
    if(known.has(tk)){knownRun++;continue;}
    let u=it.u;
    if(full&&!it.v&&it.e.tagName==='IMG'){const f=await bigger(it.e);if(f){u=f;fullFails=0;}else if(++fullFails>=3)full=false;}
    try{
      let g;
      try{g=await grab(u);}
      catch(e1){
        try{g=await viaCanvas(it.e);}
        catch(e2){
          if(!it.v&&await snap(it.e,tk)){known.add(tk);knownRun=0;saved++;continue;}
          throw new Error(String((e1&&e1.message)||e1)+' / '+String((e2&&e2.message)||e2)+' ('+u.slice(0,8)+')');
        }
      }
      if(g.key&&known.has(g.key)){knownRun++;continue;}
      if(g.key)known.add(g.key);known.add(tk);knownRun=0;saved++;
      if(g.url)send({state:'fileurl',url:g.url,key:g.key||tk,alt:tk,video:it.v,saved,seen});
      else send({state:'file',key:g.key,alt:tk,data:g.data,type:g.type,video:it.v,saved,seen});
      await sleep(100);
    }catch(e){send({state:'step',step:'skipped one: '+String((e&&e.message)||e).slice(0,60),saved,seen});}
  }
  if(!EVERYTHING&&knownRun>=25){send({state:'done',r:'caught_up',saved,seen});return;}
  if(!sc){if(++still>=4)break;await sleep(1500);continue;}
  const before=sc.scrollTop,h=sc.scrollHeight;
  sc.scrollTop=before-sc.clientHeight*0.85;
  await sleep(1100);
  if(Math.abs(sc.scrollTop-before)<2&&sc.scrollHeight===h){
    if(++still>=7)break;
    await sleep(900);
  }else still=0;
  send({state:'step',step:'going back',saved,seen});
}
if(Date.now()-start>=MAXMS){send({state:'done',r:'time',saved,seen});return;}
send({state:'done',r:seen?'start':'empty',saved,seen,text:seen?'':looks()});
)JS";

}

void FacebookUi::paint_mark(Canvas& c, RectF r, Color col) {
    static const char* f =
        "M9.101 23.691v-7.98H6.627v-3.667h2.474v-1.58c0-4.085 1.848-5.978 5.858-5.978.401 0 .955.042 1.468.103a8.68 8.68 0 0 "
        "1 1.141.195v3.325a8.623 8.623 0 0 0-.653-.036 26.805 26.805 0 0 0-.733-.009c-.707 0-1.259.096-1.675.309a1.686 1.686 0 0 "
        "0-.679.622c-.258.42-.374.995-.374 1.752v1.297h3.919l-.386 2.103-.287 1.564h-3.246v8.245C19.396 23.238 24 18.179 24 "
        "12.044c0-6.627-5.373-12-12-12s-12 5.373-12 12c0 5.628 3.874 10.35 9.101 11.647Z";
    c.fill_svg(f, 24, 24, r, col);
}

FacebookUi::FacebookUi(App& a) : app(a) {
    std::string text;
    if (!(read_file(state_path(), text) && Json::try_parse(text, st_) && st_.is_object())) st_ = Json::object();
    for (auto& c : st_["chats"].arr())
        if (c["r"].str() == "running") c["r"] = "";
    load_settings();
    for (auto& p : fb_pages()) dirty_.insert(p.key);
}

FacebookUi::~FacebookUi() = default;

void FacebookUi::load_settings() {
    const Json& s = st_["settings"];
    auto flag = [&](const char* k, bool def) { const Json* v = s.find(k); return v ? v->truthy() : def; };
    v_auto.set_quiet(flag("auto", true));
    v_videos.set_quiet(flag("videos", true));
    v_full.set_quiet(flag("full", false));
    std::string ev = s["every"].str("360");
    if (ev == "1") ev = "60";
    else if (ev == "6") ev = "360";
    else if (ev == "24") ev = "1440";
    v_every.set_quiet(ev == "15" || ev == "60" || ev == "360" || ev == "1440" ? ev : "360");
    v_all.set_quiet(flag("all_chats", false));
    v_visible.set_quiet(flag("visible", false));
    v_theirs.set_quiet(flag("theirs", true));
    v_theirs.watch_forever([this] { save(); });
    v_visible.watch_forever([this] { save(); });
    v_pin.set_quiet(unprotect(s["pin"].str()));
    for (BoolVar* b : {&v_auto, &v_videos, &v_full, &v_all}) b->watch_forever([this] { save(); });
    v_pin.watch_forever([this] {
        pin_bad_ = false;
        save();
    });
    v_every.watch_forever([this] { save(); });
    v_hook.set_quiet(unprotect(s["hook"].str()));
    std::string gap = s["hook_gap"].str("3");
    v_hook_gap.set_quiet(gap == "5" || gap == "10" || gap == "30" ? gap : "3");
    for (StrVar* v : {&v_hook, &v_hook_gap})
        v->watch_forever([this] {
            save();
            app.post([this] { fill_send_bar(); });
        });
}

void FacebookUi::save() {
    Json s = Json::object();
    s["auto"] = v_auto.get();
    s["videos"] = v_videos.get();
    s["full"] = v_full.get();
    s["every"] = v_every.get();
    s["all_chats"] = v_all.get();
    s["visible"] = v_visible.get();
    s["theirs"] = v_theirs.get();
    std::string pin;
    for (char ch : v_pin.get())
        if (ch >= '0' && ch <= '9') pin += ch;
    s["pin"] = protect(pin);
    s["hook"] = protect(trim(v_hook.get()));
    s["hook_gap"] = v_hook_gap.get();
    s["folder"] = st_["settings"]["folder"].str();
    st_["settings"] = s;
    write_atomic(state_path(), st_.dump(1));
}

std::string FacebookUi::pin() const {
    std::string p;
    for (char ch : v_pin.get())
        if (ch >= '0' && ch <= '9') p += ch;
    return p.size() >= 4 && p.size() <= 8 ? p : "";
}

std::string FacebookUi::base_js() const {
    return std::string("const HAVE_PIN=") + (!pin().empty() && !pin_bad_ ? "true" : "false") + ";\n" + BASE_JS;
}

bool FacebookUi::pin_msg(const Json& m) {
    std::string st = m["state"].str();
    if (st == "pin") {
        browser().type_keys(pin());
        log_line("facebook: typed your PIN");
        return true;
    }
    if (st == "pin_ok") {
        log_line("facebook: PIN accepted");
        return true;
    }
    if (st == "pin_wrong") {
        pin_bad_ = true;
        log_line("facebook: PIN refused");
        app.toast("Facebook says your saved PIN is wrong. Fix it on Chat photos.", glyph::WARN, 8000);
        return true;
    }
    return false;
}

GamesBrowser& FacebookUi::browser() {
    if (!br_) {
        br_ = std::make_unique<GamesBrowser>(app.hwnd(), app.scale(), app.dark_, L"Facebook", L"Yoizentra Facebook");
        br_->set_size(1280, 900);
    }
    return *br_;
}

fs::path FacebookUi::folder() const {
    std::string f = st_["settings"]["folder"].str();
    return f.empty() ? default_folder() : fs::path(widen(f));
}

fs::path FacebookUi::chat_dir(const Json& c) const {
    std::string name = c["name"].str();
    return folder() / widen(tiktok::safe_name(name.empty() ? "Chat" : name));
}

Json* FacebookUi::chat(const std::string& link) {
    for (auto& c : st_["chats"].arr())
        if (c["link"].str() == link) return &c;
    return nullptr;
}

Json& FacebookUi::add_chat(const std::string& name, const std::string& link) {
    if (Json* c = chat(link)) return *c;
    Json& list = st_["chats"];
    if (!list.is_array()) list = Json::array();
    Json c = Json::object();
    c["name"] = name;
    c["link"] = link;
    list.push_back(c);
    return list.arr().back();
}

std::vector<PageDef> FacebookUi::page_list() const {
    if (!signed_in()) return {{"fb_account", G(0xE77B), "Sign in"}};
    std::vector<PageDef> out;
    for (auto& p : fb_pages())
        if (std::string(p.key) != "fb_account") out.push_back(p);
    return out;
}

std::vector<PageDef> FacebookUi::menu_pages() const {
    std::vector<PageDef> out;
    for (auto& p : fb_pages())
        if (std::string(p.key) != "fb_account") out.push_back(p);
    return out;
}

void FacebookUi::shutdown() {
    app.cancel(loop_);
    app.cancel(send_timer_);
    if (br_) br_->stop_all();
}

void FacebookUi::start() {
    if (const char* lg = std::getenv("YOIZENTRA_LOGIN"))
        if (std::string(lg) == "facebook") app.after(700, [this] { sign_in(); });
    if (std::getenv("YOIZENTRA_FB_CHATS")) app.after(1500, [this] { load_chat_names(); });
    if (std::getenv("YOIZENTRA_OFFLINE")) return;
    loop_ = app.after(60000, [this] { loop(); });
}

void FacebookUi::loop() {
    loop_ = 0;
    if (signed_in() && !busy()) {
        int every = 360;
        try {
            every = std::max(15, std::stoi(v_every.get()));
        } catch (...) {
        }
        if (v_auto.get() && (!st_["chats"].empty() || v_all.get()) && unix_now() - st_["last"].as_num() >= every * 60.0 - 30) download_all(false);
    }
    loop_ = app.after(60 * 1000, [this] { loop(); });
}

void FacebookUi::toggle() {
    if (picking()) {
        send_start();
        return;
    }
    if (!running_.empty()) {
        queue_.clear();
        browser().cancel();
        return;
    }
    if (st_["chats"].empty() && !v_all.get()) {
        app.toast("Add a chat first.", glyph::INFO);
        if (app.page() != "fb_photos") app.show_page("fb_photos");
        return;
    }
    download_all(false);
}

void FacebookUi::sign_in() {
    browser().sign_in(GamesBrowser::Store::Facebook, [this](const std::string& err) {
        if (err == "closed") return;
        if (!err.empty()) {
            app.toast(err, glyph::WARN, 5000);
            return;
        }
        on_signed_in();
    });
}

void FacebookUi::import_cookie(const std::string& value, std::function<void(bool)> done) {
    browser().import_session(GamesBrowser::Store::Facebook, value, [this, done](bool ok) {
        if (!ok) {
            if (done) done(false);
            return;
        }
        auto name = std::make_shared<std::string>();
        browser().job(
            L"https://www.facebook.com/me", base_js() + ME_JS, 60000,
            [name](const Json& m) {
                if (m["state"].str() != "done") return m["state"].str() == "error";
                *name = m["name"].str();
                return true;
            },
            [this, done, name](const std::string&) {
                if (name->empty()) {
                    browser().sign_out(GamesBrowser::Store::Facebook, nullptr);
                    st_["account"] = "";
                    save();
                    refresh();
                } else {
                    on_signed_in();
                }
                if (done) done(!name->empty());
            },
            30000);
    });
}

void FacebookUi::on_signed_in() {
    st_["account"] = "Signed in";
    save();
    app.toast("Signed in to Facebook.", glyph::CHECK);
    if (IsIconic(app.hwnd())) ShowWindow(app.hwnd(), SW_RESTORE);
    SetForegroundWindow(app.hwnd());
    who_am_i();
    refresh();
}

void FacebookUi::sign_out() {
    queue_.clear();
    browser().sign_out(GamesBrowser::Store::Facebook, [this] {
        st_["account"] = "";
        save();
        app.toast("Signed out of Facebook.", glyph::CHECK);
        refresh();
    });
}

void FacebookUi::who_am_i() {
    browser().job(
        L"https://www.facebook.com/me", base_js() + ME_JS, 60000,
        [this](const Json& m) {
            if (pin_msg(m)) return false;
            if (m["state"].str() != "done") return m["state"].str() == "error";
            std::string name = m["name"].str();
            if (!name.empty()) {
                st_["account"] = name;
                save();
                refresh();
            }
            return true;
        },
        [](const std::string&) {}, 30000);
}

void FacebookUi::load_chat_names(std::function<void()> then) {
    if (!signed_in()) return sign_in();
    if (loading_chats_) return;
    loading_chats_ = true;
    refresh();
    browser().job(
        L"https://www.facebook.com/messages/", base_js() + "const LIMIT=80;\n" + CHATS_JS, 90000,
        [this, then](const Json& m) {
            if (pin_msg(m)) return false;
            std::string state = m["state"].str();
            if (state == "need_you") {
                browser().reveal(L"Facebook wants you to confirm it's you", false);
                browser().extend(5 * 60 * 1000);
                return false;
            }
            if (state != "done") return state == "error";
            picks_.clear();
            for (auto& c : m["chats"].arr())
                if (!c["name"].str().empty()) picks_.emplace_back(c["name"].str(), c["link"].str());
            log_line("facebook: chats " + m["r"].str() + " " + std::to_string(picks_.size()) + " | " + m["url"].str());
            if (m["r"].str() == "signed_out") {
                st_["account"] = "";
                save();
            } else if (picks_.empty() && !then)
                app.toast("Couldn't read your chats. Paste the chat's link instead.", glyph::INFO, 6000);
            return true;
        },
        [this, then](const std::string& err) {
            loading_chats_ = false;
            if (!err.empty() && err != "stopped" && !then) app.toast("Couldn't read your chats.", glyph::WARN);
            refresh();
            if (then) then();
        },
        45000);
}

void FacebookUi::download_all(bool everything, bool listed) {
    if (!signed_in()) return sign_in();
    if (v_all.get() && !listed) {
        if (loading_chats_ || !running_.empty()) return;
        return load_chat_names([this, everything] {
            int added = 0;
            for (auto& [n, l] : picks_)
                if (!chat(l)) {
                    add_chat(n, l);
                    ++added;
                }
            if (added) {
                log_line("facebook: added " + std::to_string(added) + " new chats");
                app.toast("Added " + std::to_string(added) + (added == 1 ? " new chat." : " new chats."), glyph::ADD);
            }
            save();
            download_all(everything, true);
        });
    }
    for (auto& c : st_["chats"].arr()) {
        std::string link = c["link"].str();
        bool all = everything || !c["full"].truthy();
        bool queued = running_ == link;
        for (auto& q : queue_)
            if (q.first == link) queued = true;
        if (!queued) queue_.emplace_back(link, all);
    }
    st_["last"] = unix_now();
    save();
    next_in_queue();
}

void FacebookUi::download_chat(const std::string& link, bool everything) {
    if (!signed_in()) return sign_in();
    if (running_ == link) return;
    for (auto& q : queue_)
        if (q.first == link) return;
    queue_.emplace_front(link, everything);
    next_in_queue();
}

void FacebookUi::next_in_queue() {
    if (!running_.empty()) return;
    while (!queue_.empty() && !chat(queue_.front().first)) queue_.pop_front();
    if (queue_.empty()) {
        note_.clear();
        refresh();
        return;
    }
    auto [link, everything] = queue_.front();
    queue_.pop_front();
    Json& c = *chat(link);
    running_ = link;
    run_new_ = 0;
    run_seen_ = 0;
    c["r"] = "running";
    std::string name = c["name"].str();
    note_ = "Opening " + name + "\xE2\x80\xA6";
    fs::path dir = chat_dir(c);
    std::set<std::string> known = read_known(dir);
    Json kn = Json::array();
    for (auto& k : known) kn.push_back(k);
    int maxms = everything ? 45 * 60 * 1000 : 10 * 60 * 1000;
    std::string script = base_js() + "const KNOWN=" + kn.dump() + ",EVERYTHING=" + (everything ? "true" : "false") +
                         ",VIDEOS=" + (v_videos.get() ? "true" : "false") + ",FULL=" + (v_full.get() ? "true" : "false") + ",THEIRS=" + (v_theirs.get() ? "true" : "false") +
                         ",MAXMS=" + std::to_string(maxms) + ";\n" + MEDIA_JS;
    log_line("facebook: saving " + name + (everything ? " (everything)" : " (new)"));
    app.schedule_tick(50);
    refresh();
    auto result = std::make_shared<std::string>();
    auto shown = std::make_shared<bool>(false);
    browser().job(
        widen(link), script, maxms + 5 * 60 * 1000,
        [this, link, name, result, shown](const Json& m) {
            if (pin_msg(m)) return false;
            std::string state = m["state"].str();
            if (v_visible.get() && !*shown) {
                *shown = true;
                browser().reveal(widen("Saving photos from " + name + " \xC2\xB7 leave this window open"), false);
            }
            if (state == "file") {
                save_file(link, m);
                return false;
            }
            if (state == "fileurl") {
                fetch_file(link, m);
                return false;
            }
            if (state == "snap") {
                Json info = m;
                browser().snap(m["x"].as_num(), m["y"].as_num(), m["w"].as_num(), m["h"].as_num(),
                               [this, link, info](std::string png) mutable {
                                   if (png.empty()) {
                                       log_line("facebook: couldn't take a picture of a photo");
                                       return;
                                   }
                                   info["type"] = "image/png";
                                   info["key"] = "shot_" + info["key"].str();
                                   save_file(link, info, &png);
                               });
                return false;
            }
            if (state == "step") {
                if (m["step"].str().rfind("skipped", 0) == 0) log_line("facebook: " + name + " " + m["step"].str());
                run_seen_ = static_cast<int>(m["seen"].as_int());
                note_ = name + "  \xC2\xB7  " + commas(run_new_) + " new of " + commas(run_seen_) + " looked at";
                redraw_soon();
                return false;
            }
            if (state == "need_you") {
                browser().extend(15 * 60 * 1000);
                browser().reveal(widen("Facebook needs you: " + name), true);
                app.toast("Facebook wants your PIN or a check. Finish it in the window that opened.", glyph::INFO, 8000);
                return false;
            }
            if (state == "ok_now") {
                if (!v_visible.get()) browser().conceal();
                return false;
            }
            if (state == "error") {
                *result = "error";
                log_line("facebook: error " + m["error"].str());
                return true;
            }
            if (state != "done") return false;
            *result = m["r"].str();
            log_line("facebook: " + name + " -> " + *result + " saved " + std::to_string(m["saved"].as_int()) + " of " +
                     std::to_string(m["seen"].as_int()) + (m["url"].str().empty() ? "" : " | " + m["url"].str()) +
                     (m["text"].str().empty() ? "" : " | " + m["text"].str()));
            return true;
        },
        [this, link, name, everything, result](const std::string& err) {
            running_.clear();
            std::string r = err.empty() ? *result : err;
            if (Json* c = chat(link)) {
                (*c)["when"] = unix_now();
                (*c)["r"] = r;
                if (everything && r == "start") (*c)["full"] = true;
            }
            if (r == "signed_out") {
                st_["account"] = "";
                queue_.clear();
                app.toast("Your Facebook sign-in ended. Sign in again.", glyph::WARN, 6000);
            } else if (r == "stopped") {
                queue_.clear();
                app.toast("Stopped.", glyph::INFO);
            } else if (run_new_ > 0) {
                app.toast("Saved " + commas(run_new_) + (run_new_ == 1 ? " new file from " : " new files from ") + name + ".",
                          glyph::CHECK, 5000);
            } else if (r == "no_chat") {
                app.toast("Couldn't open the chat " + name + ".", glyph::WARN, 5000);
            } else if (r == "empty") {
                app.toast("Yoizentra sees no photos in " + name +
                              ". If it's an encrypted chat, press Show and enter your PIN so Facebook loads the history.",
                          glyph::INFO, 9000);
            }
            save();
            next_in_queue();
        },
        120000);
}

void FacebookUi::fetch_file(const std::string& link, const Json& m) {
    std::string url = m["url"].str();
    if (url.rfind("https://", 0) != 0) return;
    ++downloading_;
    Json info = m;
    info.erase("url");
    app.bg([this, link, url, info]() mutable {
        std::string bytes, type, err;
        try {
            auto r = net::get(url, {{"User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36"},
                                    {"Referer", "https://www.facebook.com/"}}, 60000);
            if (r.ok() && r.body.size() >= 300) {
                bytes = std::move(r.body);
                type = r.header("content-type");
            } else err = "http " + std::to_string(r.status);
        } catch (const std::exception& e) {
            err = e.what();
        }
        app.post([this, link, info, bytes = std::move(bytes), type, err]() mutable {
            if (downloading_ > 0) --downloading_;
            if (bytes.empty()) {
                log_line("facebook: couldn't download a picture (" + err + ")");
                return;
            }
            info["type"] = type;
            save_file(link, info, &bytes);
        });
    });
}

void FacebookUi::save_file(const std::string& link, const Json& m, const std::string* raw) {
    Json* c = chat(link);
    if (!c) return;
    fs::path dir = chat_dir(*c);
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string key = tiktok::safe_name(m["key"].str());
    if (key.empty()) return;
    std::string name = key;
    if (name.find('.') == std::string::npos) name += ext_of(m["type"].str());
    fs::path out = dir / widen(name);
    if (!fs::exists(out, ec)) {
        std::string bytes = raw ? *raw : base64_decode(m["data"].str());
        if (bytes.empty()) return;
        write_atomic(out, bytes);
    }
    {
        adopt_known(dir);
        std::ofstream f(dir / KNOWN_FILE, std::ios::app);
        f << key << "\n";
        if (!m["alt"].str().empty() && m["alt"].str() != key) f << m["alt"].str() << "\n";
    }
    ++run_new_;
    (*c)["count"] = (*c)["count"].as_int() + 1;
    Json recent = Json::array();
    if (!m["video"].truthy()) recent.push_back(narrow(out.wstring()));
    for (auto& x : (*c)["recent"].arr())
        if (recent.size() < 6) recent.push_back(x);
    (*c)["recent"] = recent;
    note_ = (*c)["name"].str() + "  \xC2\xB7  " + commas(run_new_) + " new of " + commas(m["seen"].as_int()) + " looked at";
    if (run_new_ % 20 == 0) save();
    redraw_soon();
}

void FacebookUi::show_chat(const std::string& link, const std::string& name) {
    if (!signed_in()) return sign_in();
    if (!running_.empty()) {
        app.toast("Wait until Yoizentra is done saving, or press Stop.", glyph::INFO);
        return;
    }
    browser().job(
        widen(link), base_js() + "send({state:'here'});\nwhile(true){await ask();await sleep(3000);}", 20 * 60 * 1000,
        [this, name](const Json& m) {
            if (pin_msg(m)) return false;
            if (m["state"].str() == "here") browser().reveal(widen(name + " \xC2\xB7 close this window when you're done"), true);
            return false;
        },
        [this, link](const std::string&) {
            if (Json* c = chat(link))
                if ((*c)["r"].str() == "empty") download_chat(link, true);
            refresh();
        });
}

void FacebookUi::choose_folder() {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))) || !d) return;
    DWORD opt = 0;
    d->GetOptions(&opt);
    d->SetOptions(opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    d->SetTitle(L"Where Facebook photos go");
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

bool FacebookUi::update_view(bool hidden) {
    if (hidden) return false;
    bool run = !running_.empty();
    bool pk = picking();
    std::string key = std::string("fb") + (run ? "1" : "0") +
                      (pk ? (sending_ ? (send_stop_ ? "x" : "s") : "p" + std::to_string(sel_.size())) : "");
    if (key != app.btn_key_) {
        app.btn_key_ = key;
        if (pk && sending_) app.btn_->update_look(send_stop_ ? "Stopping\xE2\x80\xA6" : "Stop sending", Button::Secondary, "", !send_stop_);
        else if (pk) app.btn_->update_look("Send " + commas(static_cast<int>(sel_.size())), Button::Primary, "", true);
        else if (run) app.btn_->update_look("Stop", Button::Secondary, "", true);
        else app.btn_->update_look("Download now", Button::Primary, "", true);
    }
    std::string log;
    if (sending_) log = "Sending " + commas(std::min(send_done_ + send_failed_ + 1, send_total_)) + " of " + commas(send_total_);
    else if (busy() && !note_.empty()) log = note_;
    else if (loading_chats_) log = "Reading your chats\xE2\x80\xA6";
    else if (!signed_in()) log = "Not signed in";
    else if (st_["last"].as_num() > 0) log = "Saved " + ago(st_["last"].as_num());
    else log = st_["chats"].empty() ? "No chats yet" : "Not saved yet";
    bool work = busy() || sending_;
    std::string st = work ? "running" : "idle";
    app.status_lbl_->set_text(work ? "Working\xE2\x80\xA6" : signed_in() ? "Ready" : "Signed out");
    app.log_lbl_->set_text(log);
    if (app.dot_status_ != st || work) {
        app.dot_status_ = st;
        app.dot_->invalidate();
    }
    return work && anim().enabled;
}

std::pair<std::string, std::string> FacebookUi::rpc_status() const {
    if (!running_.empty()) return {"Saving Messenger photos", run_new_ ? std::to_string(run_new_) + " saved" : "Looking through a chat"};
    return {};
}

void FacebookUi::refresh() {
    app.gate("facebook");
    for (auto& p : fb_pages()) dirty_.insert(p.key);
    if (app.category == "facebook" && dirty_.count(app.page())) render(app.page());
}

void FacebookUi::redraw_soon() {
    app.schedule_tick(50);
    if (redraw_) return;
    redraw_ = app.after(700, [this] {
        redraw_ = 0;
        dirty_.insert("fb_photos");
        if (app.category == "facebook" && app.page() == "fb_photos") render("fb_photos");
    });
}

void FacebookUi::on_show(const std::string& key) {
    if (dirty_.count(key) || (key == "fb_gallery" && !gal_scanning_ && mono() - gal_scanned_ > 15)) render(key);
}

void FacebookUi::on_theme() {
    for (auto& p : fb_pages()) dirty_.insert(p.key);
    if (app.shell_ && app.category == "facebook" && dirty_.count(app.page())) render(app.page());
}

void FacebookUi::build_page(const std::string& key, Box* p) {
    if (key == "fb_photos") app.header(p, key, "Chat photos", "Every photo and video sent in the Messenger chats you pick, saved to a folder.");
    else if (key == "fb_gallery") app.header(p, key, "Gallery", "Every photo and video Yoizentra saved from your chats, newest first.");
    else if (key == "fb_config") app.header(p, key, "Settings", "How often photos are saved, your chat PIN and the folder.");
    else if (key == "fb_account") app.header(p, key, "Account", "Your Facebook sign-in and where photos go.");
    boxes_[key] = col(p);
    dirty_.insert(key);
    render(key);
}

void FacebookUi::render(const std::string& key) {
    auto it = boxes_.find(key);
    if (it == boxes_.end() || !app.built(key)) return;
    dirty_.erase(key);
    Box* b = it->second;
    bool skel = has_skeleton(b);
    if (key == "fb_gallery") send_bar_ = nullptr;
    b->clear();
    if (key == "fb_photos") fill_photos(b);
    else if (key == "fb_gallery") fill_gallery(b);
    else if (key == "fb_config") fill_config(b);
    else if (key == "fb_account") fill_account(b);
    if (skel && !has_skeleton(b)) reveal_kids(b);
    bump_layout_gen();
    app.relayout();
}

gfx::Image::Ptr FacebookUi::thumb(const fs::path& p) {
    if (p.empty()) return nullptr;
    auto it = thumbs_.find(p.wstring());
    if (it != thumbs_.end()) return it->second;
    gfx::Image::Ptr im;
    std::error_code ec;
    if (fs::exists(p, ec))
        if (auto full = gfx::Image::load_file(p.wstring()))
            if (full->w() > 0 && full->h() > 0) {
                float k = std::min(1.0f, 160.0f / std::max(full->w(), full->h()));
                im = k < 1 ? full->resized(std::max(1, static_cast<int>(full->w() * k)), std::max(1, static_cast<int>(full->h() * k)))
                           : full;
            }
    if (thumbs_.size() > 200) thumbs_.clear();
    thumbs_[p.wstring()] = im;
    return im;
}

void FacebookUi::need_sign_in(Box* b) {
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
    app.label(t, "Not signed in to Facebook", F().bodyb);
    app.label(t, "Sign in once in the window that opens. Yoizentra never sees your password.", F().small, Ink(&Theme::muted), true)
        ->margin.t = 2;
    r->add<Button>("Sign in", [this] { sign_in(); }, Button::Primary, nullptr, 34);
}

void FacebookUi::fill_photos(Box* b) {
    need_sign_in(b);
    int total = 0;
    for (auto& c : st_["chats"].arr()) total += static_cast<int>(c["count"].as_int());
    if (!st_["chats"].empty())
        app.wr->tiles(b, {
            {commas(total), "files saved", G(0xE722), Color::hex("#1877f2")},
            {std::to_string(st_["chats"].size()), st_["chats"].size() == 1 ? "chat" : "chats", G(0xE8BD), Color::hex("#a855f7")},
            {st_["last"].as_num() > 0 ? ago(st_["last"].as_num()) : std::string("never"), "last saved", glyph::CLOCK, Color::hex("#22c55e")},
        }, 3);

    if (!st_["chats"].empty()) app.section(b, "Chats");
    else if (loading_chats_) b->add<Skeleton>(3, 66);
    for (auto& ch : st_["chats"].arr()) {
        std::string name = ch["name"].str(), link = ch["link"].str(), r = ch["r"].str();
        bool run = running_ == link, waiting = false;
        for (auto& q : queue_)
            if (q.first == link) waiting = true;
        Card* k = b->add<Card>(14);
        k->margin.b = 8;
        Box* row = ui::row(k, 12);
        row->cross = Align::Center;
        auto* pic = row->add<Picture>(38, 19);
        std::wstring first;
        for (auto& x : ch["recent"].arr())
            if (first.empty()) first = widen(x.str());
        auto im = thumb(fs::path(first));
        pic->img = im ? im->square() : nullptr;
        pic->placeholder = name.substr(0, 1);
        Box* t = col(row);
        t->flex = 1;
        app.label(t, name, F().bodyb);
        std::vector<std::string> meta;
        Ink ink = Ink(&Theme::muted);
        if (run) meta.push_back(note_.empty() ? "Saving\xE2\x80\xA6" : commas(run_new_) + " new so far");
        else if (waiting) meta.push_back("Waiting\xE2\x80\xA6");
        else if (r == "no_chat") {
            meta.push_back("Couldn't open this chat");
            ink = Ink(DANGER);
        } else if (r == "empty") {
            meta.push_back(pin().empty() ? "No photos found. Encrypted chat? Save your Chat PIN in Settings" : "No photos found. Press Show to look at the chat");
            ink = Ink(DANGER);
        } else if (r == "error" || r == "stuck" || r == "timeout") {
            meta.push_back("Didn't finish, trying again next time");
            ink = Ink(DANGER);
        } else if (ch["when"].as_num() > 0) {
            meta.push_back(ch["full"].truthy() ? "Whole chat saved" : "Partly saved");
            meta.push_back("checked " + ago(ch["when"].as_num()));
        } else meta.push_back("Not saved yet");
        meta.push_back(commas(ch["count"].as_int()) + " files");
        if (link.find("/e2ee/") != std::string::npos) meta.push_back("encrypted");
        app.label(t, join(meta, "  \xC2\xB7  "), F().small, ink, true)->margin.t = 2;
        fs::path dir = chat_dir(ch);
        if (!run && !waiting)
            row->add<Button>(ch["full"].truthy() ? "Save new" : "Save all", [this, link, full = ch["full"].truthy()] {
                app.post([this, link, full] { download_chat(link, !full); });
            }, Button::Secondary, nullptr, 32);
        if (!run)
            row->add<Button>("Show", [this, link, name] { app.post([this, link, name] { show_chat(link, name); }); },
                             Button::Ghost, glyph::EYE, 32);
        row->add<Button>("Folder", [dir] {
            std::error_code ec;
            fs::create_directories(dir, ec);
            platform::open_folder(dir.wstring());
        }, Button::Ghost, nullptr, 32);
        if (!run)
            row->add<IconButton>(glyph::CLOSE, [this, link] { app.post([this, link] {
                Json keep = Json::array();
                for (auto& x : st_["chats"].arr())
                    if (x["link"].str() != link) keep.push_back(x);
                st_["chats"] = keep;
                save();
                refresh();
            }); });
        std::vector<gfx::Image::Ptr> shots;
        for (auto& x : ch["recent"].arr())
            if (auto s = thumb(fs::path(widen(x.str())))) shots.push_back(s);
        if (shots.size() > 1) {
            Box* strip = ui::row(k, 8);
            strip->margin.t = 12;
            for (auto& s : shots)
                strip->add<Painter>(64, 64, [s](Canvas& cv, RectF rr) {
                    float kk = std::max(rr.w / s->w(), rr.h / s->h());
                    float w = s->w() * kk, h = s->h() * kk;
                    cv.push_layer(rr, 8);
                    cv.image(*s, {rr.cx() - w / 2, rr.cy() - h / 2, w, h});
                    cv.pop_layer();
                });
        }
    }
    Card* add = b->add<Card>(14);
    Box* ar = ui::row(add, 10);
    ar->cross = Align::Center;
    app.label(ar, st_["chats"].empty() ? "Pick the chats to save" : "Add another chat", F().bodyb)->flex = 1;
    ar->add<Button>(loading_chats_ ? "Loading\xE2\x80\xA6" : "Pick from chats", [this] { load_chat_names(); },
                    Button::Primary, glyph::ADD, 34);
    if (!picks_.empty()) {
        Box* picks = col(add, 6);
        picks->margin.t = 12;
        Box* line = nullptr;
        int in_line = 0;
        auto add_one = [this](const std::string& n, const std::string& l) {
            app.post([this, n, l] {
                add_chat(n, l);
                save();
                refresh();
            });
        };
        for (auto& [n, l] : picks_) {
            if (chat(l)) continue;
            if (!line || in_line == 4) {
                line = ui::row(picks, 6);
                line->cross = Align::Center;
                in_line = 0;
            }
            ++in_line;
            line->add<Button>(ellipsize(n, 22), [add_one, n = n, l = l] { add_one(n, l); }, Button::Chip, glyph::ADD, 30);
        }
        auto* all = add->add<Button>("Add every chat", [this] {
            app.post([this] {
                for (auto& [n, l] : picks_) add_chat(n, l);
                save();
                refresh();
            });
        }, Button::Secondary, nullptr, 32);
        all->align = Align::Start;
        all->margin.t = 12;
    }
}

void FacebookUi::fill_config(Box* b) {
    need_sign_in(b);
    Card* c = b->add<Card>();
    app.row(c, "Save new photos by itself", "Looks through your chats in the background and saves what's new.",
            std::make_unique<Toggle>(&v_auto), false);
    app.row(c, "Every", "",
            std::make_unique<Segmented>(&v_every, std::vector<std::pair<std::string, std::string>>{
                                                      {"15", "15 min"}, {"60", "1 h"}, {"360", "6 h"}, {"1440", "Day"}}));
    app.row(c, "Only photos they sent", "Skips what you sent yourself. Off: everything in the chat.",
            std::make_unique<Toggle>(&v_theirs));
    app.row(c, "Videos too", "Videos sent in the chat, up to 45 MB each.", std::make_unique<Toggle>(&v_videos));
    app.row(c, "Full size", "Opens every photo to get the biggest one. Slower.", std::make_unique<Toggle>(&v_full));
    app.row(c, "Show the window while saving", "Manual mode: you watch it work and can help (PIN, a check, scrolling) when it gets stuck.",
            std::make_unique<Toggle>(&v_visible));
    app.row(c, "Every chat", "Adds new chats from your Messenger list by itself, so you don't have to pick them.",
            std::make_unique<Toggle>(&v_all));
    {
        auto f = std::make_unique<Field>(&v_pin, true, 140, HAlign::Center);
        f->placeholder = "PIN";
        f->set_error(pin_bad_, !pin_shaken_);
        if (pin_bad_) pin_shaken_ = true;
        else pin_shaken_ = false;
        app.row(c, "Chat PIN", pin_bad_ ? "Facebook said this PIN is wrong. Type it again."
                                       : "Your Messenger PIN for encrypted chats. Yoizentra types it when Facebook asks, so no window opens. Saved encrypted, only for your Windows account.",
                std::move(f));
    }
    {
        Box* fr = ui::row(c, 10);
        fr->cross = Align::Center;
        fr->margin.t = 14;
        Box* ft = col(fr);
        ft->flex = 1;
        app.label(ft, "Folder", F().bodyb);
        app.label(ft, narrow(folder().wstring()), F().small, Ink(&Theme::muted), true)->margin.t = 2;
        fr->add<Button>("Change", [this] { app.post([this] { choose_folder(); }); }, Button::Secondary, nullptr, 32);
        fr->add<Button>("Open", [this] {
            std::error_code ec;
            fs::create_directories(folder(), ec);
            platform::open_folder(folder().wstring());
        }, Button::Secondary, nullptr, 32);
    }

}

void FacebookUi::fill_account(Box* b) {
    Card* c = b->add<Card>(20);
    c->margin.b = 12;
    Box* r = ui::row(c, 14);
    r->cross = Align::Center;
    r->add<Painter>(44, 44, [](Canvas& cv, RectF rr) {
        cv.fill_rrect(rr, 12, T().card2);
        paint_mark(cv, rr.inset(11, 11, 11, 11), T().text);
    });
    Box* t = col(r);
    t->flex = 1;
    app.label(t, "Facebook", F().h2);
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

namespace {

bool is_pic(const std::wstring& ext) {
    return ext == L".jpg" || ext == L".jpeg" || ext == L".png" || ext == L".webp" || ext == L".gif" || ext == L".bmp";
}
bool is_vid(const std::wstring& ext) { return ext == L".mp4" || ext == L".mov" || ext == L".webm" || ext == L".m4v"; }

class PhotoGrid : public Widget {
public:
    struct Tile {
        std::wstring path;
        bool video = false;
    };
    std::function<int(const std::wstring&)> order;
    std::function<size_t()> count;
    std::function<void(const std::wstring&)> pick;

    PhotoGrid(std::vector<Tile> tiles, std::function<gfx::Image::Ptr(const std::wstring&)> get, int skeleton = 0)
        : tiles_(std::move(tiles)), get_(std::move(get)), skel_(skeleton) {}
    SizeF measure_self(float max_w) override {
        cols_ = std::max(2, static_cast<int>((max_w + GAP) / (152 + GAP)));
        cell_ = (max_w - GAP * (cols_ - 1)) / cols_;
        int n = skel_ > 0 ? skel_ : static_cast<int>(tiles_.size());
        int rows = (n + cols_ - 1) / cols_;
        return {max_w, rows > 0 ? rows * cell_ + (rows - 1) * GAP : 0};
    }
    bool wants_mouse() const override { return skel_ == 0; }
    Cursor cursor() const override { return hover_ >= 0 ? Cursor::Hand : Cursor::Arrow; }
    void on_move(const MouseEv& e) override {
        int h = at(e.x, e.y);
        if (h == hover_) return;
        hover_ = h;
        hp_.resize(tiles_.size(), 0.0f);
        fade_tiles(200);
    }
    void on_leave() override {
        hover_ = -1;
        fade_tiles(260);
    }
    void on_up(const MouseEv& e, bool inside) override {
        int i = at(e.x, e.y);
        if (!inside || i < 0 || e.button) return;
        RectF r = cell(i);
        bool circle = e.x > r.r() - 42 && e.y < r.y + 42;
        if (pick && (circle || (count && count() > 0))) pick(tiles_[i].path);
        else platform::open_url(tiles_[i].path);
    }
    void paint(Canvas& c) override {
        const Theme& t = T();
        if (cols_ <= 0) measure_self(rect.w);
        if (skel_ > 0) {
            bool more = paint_shimmer(c, rect, [&](Color col) {
                for (int i = 0; i < skel_; ++i) c.fill_rect(cell(i), col);
            });
            if (more && !looping_) {
                looping_ = true;
                loop("gskel", [this] {
                    if (worth_a_frame()) invalidate();
                    return true;
                });
            }
            return;
        }
        hp_.resize(tiles_.size(), 0.0f);
        bool any = count && count() > 0;
        for (size_t i = 0; i < tiles_.size(); ++i) {
            RectF r = cell(static_cast<int>(i));
            if (!c.visible(r, 40)) continue;
            float h = hp_[i];
            RectF rr = r.inset(-3 * h);
            c.fill_rect(rr, t.card2);
            auto img = tiles_[i].video ? nullptr : get_(tiles_[i].path);
            if (img && img->w() > 0) {
                float k = std::max(rr.w / img->w(), rr.h / img->h());
                float w2 = img->w() * k, h2 = img->h() * k;
                c.push_layer(rr, 0);
                c.image(*img, {rr.cx() - w2 / 2, rr.cy() - h2 / 2, w2, h2});
                c.pop_layer();
            } else if (tiles_[i].video) {
                c.text(glyph::PLAY, with_size(F().icon, 20), rr, t.muted, HAlign::Center, VAlign::Middle);
                c.text("VIDEO", F().tiny, {rr.x + 8, rr.b() - 22, rr.w - 16, 16}, t.faint);
            } else {
                c.fill_rect(rr, t.text.with_alpha(0.04f));
            }
            if (h > 0.01f) {
                c.fill_rect(rr, Color{0, 0, 0, 0.18f * h});
                paint_brackets(c, rr, bracket_color().with_alpha(h), 2 + 6 * (1 - h), 12, 2);
            }
            int at = order ? order(tiles_[i].path) : -1;
            float see = at >= 0 ? 1.0f : any ? std::max(0.6f, h) : pick ? h : 0.0f;
            if (see <= 0.01f) continue;
            float cx = rr.r() - 20, cy = rr.y + 20;
            if (at >= 0) {
                c.fill_rect(rr, Color{0, 0, 0, 0.30f});
                c.stroke_rrect(rr, 0, bracket_color(), 2);
                c.fill_ellipse(cx, cy, 12, 12, t.accent);
                c.text(std::to_string(at + 1), with_size(F().bodyb, at > 98 ? 7.5f : 9), {cx - 14, cy - 12, 28, 24}, t.on_accent,
                       HAlign::Center, VAlign::Middle);
            } else {
                c.fill_ellipse(cx, cy, 12, 12, Color{0, 0, 0, 0.45f * see});
                c.stroke_ellipse(cx, cy, 11, 11, Color{1, 1, 1, 0.9f * see}, 1.6f);
            }
        }
    }

private:
    static constexpr float GAP = 10;
    void fade_tiles(int ms) {
        animate("gh", ms, [this, from = hp_, h = hover_](double t) {
            for (size_t i = 0; i < hp_.size() && i < from.size(); ++i) {
                float target = static_cast<int>(i) == h ? 1.0f : 0.0f;
                hp_[i] = from[i] + (target - from[i]) * static_cast<float>(t);
            }
            invalidate();
        });
    }
    std::vector<Tile> tiles_;
    std::function<gfx::Image::Ptr(const std::wstring&)> get_;
    int skel_ = 0, cols_ = 0, hover_ = -1;
    float cell_ = 150;
    std::vector<float> hp_;
    bool looping_ = false;
    RectF cell(int i) const {
        return {rect.x + (i % cols_) * (cell_ + GAP), rect.y + (i / cols_) * (cell_ + GAP), cell_, cell_};
    }
    int at(float x, float y) const {
        for (size_t i = 0; i < tiles_.size(); ++i)
            if (cell(static_cast<int>(i)).contains(x, y)) return static_cast<int>(i);
        return -1;
    }
};

}

void FacebookUi::scan_gallery() {
    if (gal_scanning_) return;
    gal_scanning_ = true;
    fs::path root = folder();
    app.bg([this, root] {
        std::vector<GalItem> out;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec;
             it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            std::wstring ext = it->path().extension().wstring();
            for (auto& ch : ext) ch = static_cast<wchar_t>(towlower(ch));
            bool v = is_vid(ext);
            if (!v && !is_pic(ext)) continue;
            GalItem g;
            g.path = it->path().wstring();
            g.video = v;
            fs::path rel = it->path().parent_path().lexically_relative(root);
            g.chat = rel.empty() || rel == "." ? "" : narrow(rel.begin()->wstring());
            auto ft = fs::last_write_time(it->path(), ec);
            g.when = static_cast<double>(ft.time_since_epoch().count());
            out.push_back(std::move(g));
        }
        std::sort(out.begin(), out.end(), [](const GalItem& a, const GalItem& b) { return a.when > b.when; });
        app.post([this, out = std::move(out)]() mutable {
            gal_ = std::move(out);
            gal_scanning_ = false;
            gal_scanned_ = mono();
            if (app.category == "facebook" && app.page() == "fb_gallery") render("fb_gallery");
        });
    });
}

static gfx::Image::Ptr load_thumb(const std::wstring& path) {
    std::string bytes;
    if (!read_file(fs::path(path), bytes)) return nullptr;
    return gfx::Image::decode(bytes, 360);
}

void FacebookUi::thumb_done(std::wstring path, gfx::Image::Ptr pic) {
    thumb_pending_.erase(path);
    if (gthumbs_.size() > 600) gthumbs_.clear();
    gthumbs_[path] = std::move(pic);
    if (thumb_redraw_) return;
    thumb_redraw_ = true;
    app.after(90, [this] {
        thumb_redraw_ = false;
        app.invalidate();
    });
}

gfx::Image::Ptr FacebookUi::gal_thumb(const std::wstring& path) {
    auto it = gthumbs_.find(path);
    if (it != gthumbs_.end()) return it->second;
    if (thumb_pending_.count(path) || thumb_pending_.size() > 24) return nullptr;
    thumb_pending_.insert(path);
    std::wstring p = path;
    app.bg([this, p] {
        gfx::Image::Ptr pic = load_thumb(p);
        app.post([this, p, pic] { thumb_done(p, pic); });
    });
    return nullptr;
}

void FacebookUi::fill_gallery(Box* b) {
    if (!gal_scanning_ && (gal_scanned_ == 0 || mono() - gal_scanned_ > 15)) scan_gallery();
    if (gal_scanning_ && gal_.empty()) {
        b->add<PhotoGrid>(std::vector<PhotoGrid::Tile>{}, nullptr, 12);
        return;
    }
    if (gal_.empty()) {
        Card* c = b->add<Card>(22);
        app.label(c, "Nothing saved yet", F().bodyb);
        app.label(c, "Photos from your chats show up here once Yoizentra saves them. Add a chat in Chat photos.", F().small,
                  Ink(&Theme::muted), true)->margin.t = 4;
        c->add<Button>("Open Chat photos", [this] { app.post([this] { app.show_page("fb_photos"); }); }, Button::Secondary,
                       nullptr, 32)->margin.t = 12;
        return;
    }
    fill_send(b);
    std::map<std::string, int> per;
    for (auto& g : gal_) ++per[g.chat];
    Box* chips = ui::row(b, 6);
    chips->margin.b = 14;
    auto chip = [&](const std::string& key, const std::string& label, int n) {
        bool on = gal_chat_ == key;
        chips->add<Button>(label + "  " + commas(n), [this, key] {
            app.post([this, key] {
                gal_chat_ = key;
                gal_limit_ = 120;
                render("fb_gallery");
            });
        }, on ? Button::Primary : Button::Secondary, nullptr, 30);
    };
    chip("", "All", static_cast<int>(gal_.size()));
    int shown_chats = 0;
    for (auto& [k, n] : per) {
        if (k.empty() || ++shown_chats > 6) continue;
        chip(k, k, n);
    }
    std::vector<PhotoGrid::Tile> tiles;
    size_t total = 0;
    for (auto& g : gal_) {
        if (!gal_chat_.empty() && g.chat != gal_chat_) continue;
        ++total;
        if (tiles.size() < gal_limit_) tiles.push_back({g.path, g.video});
    }
    shown_.clear();
    for (auto& t : tiles) shown_.push_back(t.path);
    auto* grid = b->add<PhotoGrid>(std::move(tiles), [this](const std::wstring& p) { return gal_thumb(p); });
    grid->order = [this](const std::wstring& p) {
        auto it = std::find(sel_.begin(), sel_.end(), p);
        return it == sel_.end() ? -1 : static_cast<int>(it - sel_.begin());
    };
    grid->count = [this] { return sel_.size(); };
    grid->pick = [this](const std::wstring& p) { pick(p); };
    fill_send_bar();
    if (total > gal_limit_) {
        auto* more = b->add<Button>("Show more  \xC2\xB7  " + commas(static_cast<int>(total - gal_limit_)) + " left", [this] {
            app.post([this] {
                gal_limit_ += 120;
                render("fb_gallery");
            });
        }, Button::Secondary, nullptr, 34);
        more->margin.t = 16;
        more->align = Align::Center;
    }
}

int FacebookUi::hook_gap() const {
    const std::string& g = v_hook_gap.get();
    return g == "5" ? 5 : g == "10" ? 10 : g == "30" ? 30 : 3;
}

bool FacebookUi::picking() const { return app.page() == "fb_gallery" && (sending_ || !sel_.empty()); }

void FacebookUi::fill_send(Box* b) {
    Card* c = b->add<Card>(18);
    c->margin.b = 14;
    app.label(c, "Send to Discord", F().bodyb);
    app.label(c, "Paste a webhook link, pick photos and press Send. To get the link in Discord: channel settings, Integrations, Webhooks, Copy Webhook URL.",
              F().small, Ink(&Theme::muted), true)->margin.t = 2;
    auto* f = c->add<Field>(&v_hook, true);
    f->fixed_w = -1;
    f->margin.t = 10;
    f->placeholder = "https://discord.com/api/webhooks/\xE2\x80\xA6";
    app.row(c, "One photo every", "The pause keeps you under Discord's rate limit.",
            std::make_unique<Segmented>(&v_hook_gap, std::vector<std::pair<std::string, std::string>>{
                                                         {"3", "3 s"}, {"5", "5 s"}, {"10", "10 s"}, {"30", "30 s"}}));
    send_bar_ = col(c);
    send_bar_->margin.t = 12;
}

void FacebookUi::fill_send_bar() {
    if (!send_bar_ || !app.built("fb_gallery")) return;
    Box* b = send_bar_;
    b->clear();
    if (!sending_ && sel_.size() == 1) {
        auto* ta = b->add<TextArea>(&v_hook_text, 74, 2000);
        ta->placeholder = "Description (optional)";
        ta->margin.b = 12;
    }
    Box* r = ui::row(b, 8);
    r->cross = Align::Center;
    std::string text;
    if (sending_) {
        text = "Sending " + commas(std::min(send_done_ + send_failed_ + 1, send_total_)) + " of " + commas(send_total_) + "\xE2\x80\xA6";
        if (!send_trouble_.empty()) text += "  \xC2\xB7  " + send_trouble_;
    } else if (sel_.empty()) {
        text = "Nothing picked. Point at a photo and click its circle.";
    } else {
        text = commas(static_cast<int>(sel_.size())) + " picked";
        if (sel_.size() > 1) {
            int secs = static_cast<int>(sel_.size() - 1) * hook_gap();
            text += "  \xC2\xB7  about " + (secs < 90 ? std::to_string(secs) + " s" : std::to_string((secs + 30) / 60) + " min");
        }
    }
    app.label(r, text, F().small, Ink(&Theme::muted), true)->flex = 1;
    if (sending_) {
        auto* stop = r->add<Button>(send_stop_ ? "Stopping\xE2\x80\xA6" : "Stop", [this] { app.post([this] { send_start(); }); },
                                    Button::Secondary, nullptr, 32);
        if (send_stop_) stop->update_look(std::nullopt, std::nullopt, std::nullopt, false);
    } else {
        if (!sel_.empty())
            r->add<Button>("Clear", [this] {
                app.post([this] {
                    if (sending_) return;
                    sel_.clear();
                    picked_changed();
                });
            }, Button::Ghost, nullptr, 32);
        r->add<Button>("Pick all shown", [this] {
            app.post([this] {
                if (sending_) return;
                std::set<std::wstring> have(sel_.begin(), sel_.end());
                for (auto& p : shown_)
                    if (have.insert(p).second) sel_.push_back(p);
                picked_changed();
            });
        }, Button::Secondary, nullptr, 32);
        if (!sel_.empty())
            r->add<Button>("Send " + commas(static_cast<int>(sel_.size())), [this] { app.post([this] { send_start(); }); },
                           Button::Primary, "\xEE\x9C\xA4", 32);
    }
    bump_layout_gen();
    app.relayout();
}

void FacebookUi::picked_changed() {
    fill_send_bar();
    app.schedule_tick(15);
    app.invalidate();
}

void FacebookUi::pick(const std::wstring& path) {
    if (sending_) {
        app.toast("Wait until these are sent, or press Stop.", glyph::INFO);
        return;
    }
    auto it = std::find(sel_.begin(), sel_.end(), path);
    if (it != sel_.end()) sel_.erase(it);
    else sel_.push_back(path);
    picked_changed();
}

void FacebookUi::send_start() {
    if (sending_) {
        send_stop_ = true;
        if (send_flight_) picked_changed();
        else send_end();
        return;
    }
    if (sel_.empty()) return;
    send_url_ = webhook_url(v_hook.get());
    if (send_url_.empty()) {
        app.toast(trim(v_hook.get()).empty() ? "Paste a webhook link first, at the top of the gallery."
                                             : "That's not a Discord webhook link. It starts with https://discord.com/api/webhooks/",
                  glyph::WARN, 5000);
        return;
    }
    send_left_.assign(sel_.begin(), sel_.end());
    send_text_ = sel_.size() == 1 ? trim(v_hook_text.get()) : "";
    send_total_ = static_cast<int>(sel_.size());
    send_done_ = send_failed_ = send_tries_ = 0;
    send_trouble_.clear();
    sending_ = true;
    send_stop_ = false;
    send_next();
}

void FacebookUi::send_next() {
    send_timer_ = 0;
    if (!sending_) return;
    if (send_left_.empty() || send_stop_) {
        send_end();
        return;
    }
    send_flight_ = true;
    picked_changed();
    std::wstring path = send_left_.front();
    std::string ext = lower(narrow(fs::path(path).extension().wstring()));
    std::string name = (is_vid(widen(ext)) ? "video_" : "photo_") + std::to_string(send_done_ + send_failed_ + 1) + ext;
    app.bg([this, path, name, url = send_url_, text = send_text_] {
        HookReply r;
        std::string bytes;
        if (!read_file(fs::path(path), bytes) || bytes.empty()) {
            r.kind = HookReply::Skip;
            r.text = "the file is gone";
        } else {
            r = hook_send(url, name, bytes, text);
        }
        app.post([this, path, r] { send_reply(path, r); });
    });
}

void FacebookUi::send_reply(const std::wstring& path, HookReply r) {
    send_flight_ = false;
    if (!sending_) return;
    if (r.kind == HookReply::Retry && ++send_tries_ >= 4) r.kind = HookReply::Dead, r.text = "Couldn't reach Discord. Check your internet and try again.";
    if (r.kind == HookReply::Dead) {
        send_end(r.text);
        return;
    }
    double wait = std::max<double>(hook_gap(), r.wait + 0.3);
    send_trouble_.clear();
    if (r.kind == HookReply::Sent || r.kind == HookReply::Skip) {
        send_tries_ = 0;
        if (!send_left_.empty()) send_left_.pop_front();
        if (r.kind == HookReply::Sent) {
            ++send_done_;
            sel_.erase(std::remove(sel_.begin(), sel_.end(), path), sel_.end());
        } else {
            ++send_failed_;
            log_line("gallery: a file was skipped, " + r.text);
        }
        if (send_left_.empty()) {
            send_end();
            return;
        }
    } else if (r.kind == HookReply::Wait) {
        send_trouble_ = "Discord asked to wait " + std::to_string(static_cast<int>(wait + 0.9)) + " s";
    } else {
        wait = std::max(wait, 5.0 * send_tries_);
        send_trouble_ = "no connection, trying again";
    }
    if (send_stop_) {
        send_end();
        return;
    }
    picked_changed();
    send_timer_ = app.after(static_cast<int>(wait * 1000), [this] { send_next(); });
}

void FacebookUi::send_end(const std::string& dead) {
    app.cancel(send_timer_);
    send_timer_ = 0;
    bool stopped = send_stop_;
    sending_ = send_stop_ = false;
    send_left_.clear();
    send_trouble_.clear();
    auto photos = [](int n) { return commas(n) + (n == 1 ? " file" : " files"); };
    if (!dead.empty()) {
        app.toast(send_done_ ? "Sent " + commas(send_done_) + " of " + commas(send_total_) + ". " + dead : dead, glyph::WARN, 7000);
    } else if (send_failed_) {
        app.toast("Sent " + photos(send_done_) + ". " + commas(send_failed_) + " couldn't go (too big for Discord, or gone) and stayed picked.",
                  glyph::WARN, 7000);
    } else if (stopped && send_done_ < send_total_) {
        app.toast("Stopped. Sent " + commas(send_done_) + " of " + commas(send_total_) + ", the rest stayed picked.", glyph::INFO, 4500);
    } else {
        app.toast("Sent " + photos(send_done_) + " to Discord.", glyph::CHECK);
    }
    if (send_done_ == send_total_) v_hook_text.set("");
    picked_changed();
}

}
