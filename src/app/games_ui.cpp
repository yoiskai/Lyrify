#include "app/games_ui.h"

#include <algorithm>
#include <cstdlib>

#include "app/games_browser.h"
#include "app/wrapped_parts.h"
#include "core/format.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "net/http.h"
#include "platform/win.h"

namespace ly::app {

namespace {

const char* G(char32_t cp) {
    static std::map<char32_t, std::string> cache;
    auto& s = cache[cp];
    if (s.empty()) append_utf8(s, cp);
    return s.c_str();
}

const std::vector<PageDef>& gm_pages() {
    static const std::vector<PageDef> p = {
        {"gm_free", G(0xE8EC), "Free now"},
        {"gm_claimed", G(0xE73E), "Claimed"},
        {"gm_accounts", G(0xE77B), "Accounts"},
        {"gm_auto", G(0xE895), "Auto claim"},
    };
    return p;
}

const Color STEAM_C = Color::hex("#1b9df0");
const Color EPIC_C = Color::hex("#9ca3af");
Color store_color(const std::string& s) { return s == "steam" ? STEAM_C : EPIC_C; }
std::string store_name(const std::string& s) { return s == "steam" ? "Steam" : "Epic Games"; }

const char* STEAM_JS = R"JS(
const acct=document.querySelector('#account_pulldown');
const signed=!!(window.g_AccountID)||!!acct;
const name=acct?acct.textContent.trim():'';
if(!signed){send({state:'done',signed:false});return;}
const sid=window.g_sessionID||((document.cookie.match(/(?:^|; )sessionid=([^;]+)/)||[])[1])||'';
const ud=async()=>{const r=await fetch('/dynamicstore/userdata/?t='+Date.now(),{credentials:'include',cache:'no-store'});return r.json();};
let u=await ud();
let apps=new Set(u.rgOwnedApps||[]),subs=new Set(u.rgOwnedPackages||[]);
const out=[];
for(const w of want){
  if(subs.has(w.sub)||apps.has(w.app)){out.push({key:w.key,r:'owned'});continue;}
  if(w.base&&!apps.has(w.base)){out.push({key:w.key,r:'nobase'});continue;}
  if(!w.claim){out.push({key:w.key,r:'free'});continue;}
  let st=0,body='';
  try{const r=await fetch('/freelicense/addfreelicense/'+w.sub,{method:'POST',credentials:'include',
      headers:{'Content-Type':'application/x-www-form-urlencoded; charset=UTF-8','X-Requested-With':'XMLHttpRequest'},
      body:'ajax=true&sessionid='+encodeURIComponent(sid)});st=r.status;body=(await r.text()).slice(0,300);}catch(e){body=String(e);}
  out.push({key:w.key,r:'tried',status:st,body});
  await sleep(250);
}
for(let round=0;round<2&&out.some(o=>o.r==='tried');round++){
  await sleep(round?4000:1200);
  u=await ud();apps=new Set(u.rgOwnedApps||[]);subs=new Set(u.rgOwnedPackages||[]);
  for(const o of out)if(o.r==='tried'){const w=want.find(x=>x.key===o.key);if(subs.has(w.sub)||apps.has(w.app))o.r='claimed';}
}
for(const o of out)if(o.r==='tried')o.r=(o.status===200&&!/error|fail|purchaseresultdetail|"success":\s*(false|2)/i.test(o.body))?'claimed':'failed';
send({state:'done',signed:true,name,out,wish:(u.rgWishlist||[]).slice(0,400)});
)JS";

const char* AGE_JS = R"JS(
const avis=e=>!!(e&&e.getClientRects().length);
const abtn=re=>[...document.querySelectorAll('button')].find(b=>avis(b)&&!b.disabled&&re.test((b.innerText||'').replace(/\s+/g,' ').trim()));
const ctaBtn=()=>{
  const c=document.querySelector('button[data-testid="purchase-cta-button"]');
  if(c&&avis(c))return c;
  return [...document.querySelectorAll('button')].find(b=>avis(b)&&/^(in library|owned|get|free|add to library|buy now|pre-purchase|purchase|requires base game)$/i.test((b.innerText||'').replace(/\s+/g,' ').trim()))||null;
};
let ages=0;
const pick=async(tg,menu,want)=>{const b=document.querySelector(tg);if(!b||!avis(b))return false;b.click();await sleep(250);
  const li=[...document.querySelectorAll(menu+' li,'+menu+' [role=option]')].find(x=>(x.innerText||'').trim()===want);if(li){li.click();await sleep(200);}return !!li;};
const ageGate=async()=>{
  if(ages>=4)return false;
  const t=(document.body&&document.body.innerText)||'';
  if(!/(date of birth|your birthday|your age|age verification|enter your age|how old)/i.test(t))return false;
  let did=false;
  for(const sel of document.querySelectorAll('select')){
    if(!avis(sel))continue;const o=[...sel.options].map(x=>x.value);
    const v=o.includes('1990')?'1990':o.find(x=>/^0?1$/.test(x))||o[1];
    if(v&&sel.value!==v){sel.value=v;sel.dispatchEvent(new Event('input',{bubbles:true}));sel.dispatchEvent(new Event('change',{bubbles:true}));did=true;}
  }
  if(await pick('#month_toggle','#month_menu','01'))did=true;
  if(await pick('#day_toggle','#day_menu','01'))did=true;
  if(await pick('#year_toggle','#year_menu','1990'))did=true;
  const go=document.querySelector('#btn_age_continue')||abtn(/^(continue|submit|confirm|enter)$/i);
  if(go&&!go.disabled){go.click();did=true;await sleep(800);}
  if(did)ages++;
  return did;
};
)JS";

const char* EPIC_JS = R"JS(
const txt=()=>(document.body&&document.body.innerText)||'';
const top_=window===window.top;
const buy=/purchase/i.test(location.pathname)||location.href.includes(OFFER);
if(/\/id\/login/.test(location.pathname)){if(top_)send({state:'done',r:'signed_out'});return;}
if(!top_&&!buy)return;
const vis=e=>!!(e&&e.getClientRects().length);
const btn=re=>[...document.querySelectorAll('button')].find(b=>vis(b)&&!b.disabled&&re.test((b.innerText||'').replace(/\s+/g,' ').trim()));
let real=0;
const press=el=>{
  if(top_&&real<4){try{el.scrollIntoView({block:'center'});}catch(e){}
    const r=el.getBoundingClientRect();
    if(r.width>2&&r.height>2){real++;send({state:'click',x:r.left+r.width/2,y:r.top+r.height/2});return;}}
  el.click();
};
let step='',beat=0;
const say=x=>{if(x!==step||Date.now()-beat>8000){step=x;beat=Date.now();send({state:'step',step:x,frame:!top_,url:location.href.slice(0,200),text:txt().replace(/\s+/g,' ').slice(0,200)});}};
const went='ly_went_'+OFFER;
const product=top_&&/\/p\//.test(location.pathname);
if(top_&&!buy&&!product){
  say('other page');
  if(PRODUCT&&!sessionStorage.getItem(went)){sessionStorage.setItem(went,'1');location.href=PRODUCT;}
  return;
}
let clicked=0,last=0,cta=0,asked=false,accepted=false,start=Date.now(),end=Date.now()+150000;
const agreeBoxes=()=>{
  let did=false;
  for(const c of document.querySelectorAll('input[type=checkbox]')){
    if(c.checked||c.disabled)continue;
    const l=((c.closest('label')||c.parentElement||{}).innerText||'')+' '+(c.id||'')+' '+(c.name||'');
    if(/agree|accept|certify|eula|terms|age|18/i.test(l)&&(vis(c)||vis(c.parentElement))){c.click();did=true;}
  }
  return did;
};
while(Date.now()<end){
  if(await ageGate()){last=Date.now();continue;}
  if(agreeBoxes()){say('ticked agree');await sleep(300);continue;}
  const t=txt();
  if(/thanks? (you )?for (your order|buying|purchasing)|order (is )?complete|purchase complete|(was |been |now )?added to your library|is now in your library/i.test(t)){send({state:'done',r:'claimed'});return;}
  if(/already own|already in your library|you own this/i.test(t)){send({state:'done',r:'owned'});return;}
  if(/(not available|unavailable) in your (region|country)/i.test(t)){send({state:'done',r:'region'});return;}
  const nav=top_&&document.querySelector('egs-navigation');
  if(/account id is missing/i.test(t)||(nav&&nav.getAttribute('isloggedin')==='false'&&Date.now()-start>10000)){send({state:'done',r:'signed_out'});return;}
  if(product){
    const c=ctaBtn();
    const ct=((c&&c.innerText)||'').replace(/\s+/g,' ').trim().toLowerCase();
    if(/in library|^owned/.test(ct)){send({state:'done',r:'owned'});return;}
    if(/requires base game/.test(ct)){send({state:'done',r:'nobase'});return;}
    const open=document.querySelector('#webPurchaseContainer iframe,iframe[src*="purchase"]');
    const ag=document.querySelector('input#agree');
    if(ag&&vis(ag)&&!ag.checked){ag.click();await sleep(200);continue;}
    const ok=btn(/^(continue|accept|yes, buy now)$/i);
    if(ok&&Date.now()-last>1500){press(ok);last=Date.now();say('confirmed a dialog');}
    else if(!open&&c&&!c.disabled&&/^(get|free|claim|add to library)/.test(ct)&&cta<2&&Date.now()-last>5000){press(c);cta++;last=Date.now();say('pressed get');}
    else say(open?'checkout open':cta?'waiting for the checkout':'game page');
    await sleep(300);continue;
  }
  const po=btn(/^(place order|add to library|get it free|get)$/i);
  if(po&&clicked<3&&!asked&&Date.now()-last>5000){if(clicked<2)press(po);else po.click();clicked++;last=Date.now();say('placed order');await sleep(300);continue;}
  const acc=btn(/^(i accept|i agree|accept|agree)$/i);
  if(clicked&&acc&&!accepted){press(acc);accepted=true;last=Date.now();say('accepted');await sleep(300);continue;}
  const cap=document.querySelector('iframe[src*="hcaptcha"],iframe[src*="arkose"],iframe[src*="talon"],iframe[title*="challenge" i],#h_captcha_challenge_checkout_free_prod');
  if((cap&&vis(cap))||(clicked>=3&&po&&Date.now()-last>6000)||(accepted&&acc&&Date.now()-last>5000)){
    if(!asked){asked=true;end=Date.now()+600000;send({state:'need_you'});}
  }else if(top_&&buy&&!po&&!clicked&&Date.now()-start>20000&&PRODUCT&&!sessionStorage.getItem(went)&&!document.querySelector('iframe[src*="purchase"]')){
    sessionStorage.setItem(went,'1');say('checkout empty, opening the game page');location.href=PRODUCT;return;
  }
  say(asked?'waiting for you':po?'checkout':clicked?'order sent':'loading checkout');
  await sleep(250);
}
send({state:'done',r:asked?'gave_up':'timeout',text:txt().replace(/\s+/g,' ').slice(0,200)});
)JS";

std::string when_text(double ts) { return ts > 0 ? local_time_str("%d %b, %H:%M", ts) : ""; }

}

void GamesUi::paint_steam(Canvas& c, RectF r, Color col) {
    static const char* steam =
        "M11.979 0C5.678 0 .511 4.86.022 11.037l6.432 2.658c.545-.371 1.203-.59 1.912-.59.063 0 .125.004.188.006l2.861-4.142V8.91"
        "c0-2.495 2.028-4.524 4.524-4.524 2.494 0 4.524 2.031 4.524 4.527s-2.03 4.525-4.524 4.525h-.105l-4.076 2.911c0 .052.004.105"
        ".004.159 0 1.875-1.515 3.396-3.39 3.396-1.635 0-3.016-1.173-3.331-2.727L.436 15.27C1.862 20.307 6.486 24 11.979 24c6.627 0 "
        "11.999-5.373 11.999-12S18.605 0 11.979 0zM7.54 18.21l-1.473-.61c.262.543.714.999 1.314 1.25 1.297.539 2.793-.076 3.332-1.375"
        ".263-.63.264-1.319.005-1.949s-.75-1.121-1.377-1.383c-.624-.26-1.29-.249-1.878-.03l1.523.63c.956.4 1.409 1.5 1.009 2.455-.397"
        ".957-1.497 1.41-2.454 1.012H7.54zm11.415-9.303c0-1.662-1.353-3.015-3.015-3.015-1.665 0-3.015 1.353-3.015 3.015 0 1.665 1.35 "
        "3.015 3.015 3.015 1.663 0 3.015-1.35 3.015-3.015zm-5.273-.005c0-1.252 1.013-2.266 2.265-2.266 1.249 0 2.266 1.014 2.266 2.266 "
        "0 1.251-1.017 2.265-2.266 2.265-1.253 0-2.265-1.014-2.265-2.265z";
    c.fill_svg(steam, 24, 24, r, col);
}

void GamesUi::paint_epic(Canvas& c, RectF r, Color col) {
    static const char* epic =
        "M2 0H18C19.1 0 20 .9 20 2V18L10 24L0 18V2C0 .9 .9 0 2 0Z"
        "M3.6 2.2C2.9 2.2 2.2 2.9 2.2 3.6V16.8L10 21.4L17.8 16.8V3.6C17.8 2.9 17.1 2.2 16.4 2.2Z"
        "M6 5H14V7.4H8.8V10H13V12.4H8.8V15H14V17.4H6Z";
    float w = r.h * 20.0f / 24.0f;
    c.fill_svg(epic, 20, 24, {r.cx() - w / 2, r.y, w, r.h}, col);
}

void GamesUi::paint_mark(Canvas& c, RectF r, Color col) {
    float u = r.w / 24.0f;
    paint_steam(c, {r.x - 1.0f * u, r.y - 1.0f * u, 13.5f * u, 13.5f * u}, col);
    paint_epic(c, {r.x + 14.0f * u, r.y + 10.5f * u, 11.0f * u, 13.5f * u}, col);
    c.line(r.x + 9.0f * u, r.y + 23.0f * u, r.x + 16.0f * u, r.y + 1.0f * u, col, 1.5f * u);
}

int GamesUi::badge() const {
    int n = 0;
    for (auto& g : free_) {
        if (g.upcoming) continue;
        std::string s = status(g.key);
        if (s != "claimed" && s != "owned" && s != "nobase" && s != "region") ++n;
    }
    return n;
}

GamesUi::GamesUi(App& a) : app(a) {
    std::string text;
    if (!(read_file(games::state_path(), text) && Json::try_parse(text, st_) && st_.is_object())) st_ = Json::object();
    for (auto& j : st_["free"].arr()) free_.push_back(FreeGame::from_json(j));
    for (auto& [k, v] : st_["status"].items())
        if (v.str() == "claiming" || v.str() == "need_you") v = "failed";
    for (auto& [k, v] : st_["opened"].items())
        if (v.truthy()) st_["tried"][k] = true;
    for (auto& p : gm_pages()) dirty_.insert(p.key);
}

GamesUi::~GamesUi() = default;

GamesBrowser& GamesUi::browser() {
    if (!br_) br_ = std::make_unique<GamesBrowser>(app.hwnd(), app.scale(), app.dark_);
    return *br_;
}

void GamesUi::shutdown() {
    app.cancel(loop_);
    if (br_) br_->stop_all();
}

void GamesUi::save() { write_atomic(games::state_path(), st_.dump(1)); }

std::string GamesUi::account(const std::string& store) const { return st_["accounts"][store].str(); }
void GamesUi::set_account(const std::string& store, const std::string& name) {
    st_["accounts"][store] = name;
    save();
    app.gate("games");
}
std::string GamesUi::status(const std::string& key) const { return st_["status"][key].str(); }
void GamesUi::set_status(const std::string& key, const std::string& s) { st_["status"][key] = s; }
double GamesUi::last_check() const { return st_["last"].as_num(); }
int GamesUi::hours() const {
    try {
        return std::clamp(std::stoi(app.v_gm_hours.get()), 1, 48);
    } catch (...) {
        return 6;
    }
}

bool GamesUi::wants(const FreeGame& g, bool manual) const {
    if (g.upcoming) return false;
    std::string s = status(g.key);
    if (s == "claimed" || s == "owned" || s == "nobase" || s == "region" || s == "claiming" || s == "need_you") return false;
    if (account(g.store).empty()) return false;
    if (manual) return true;
    if (!app.v_gm_auto.get()) return false;
    if (g.store == "steam" ? !app.v_gm_steam.get() : !app.v_gm_epic.get()) return false;
    if (g.kind != "game" && !app.v_gm_dlc.get()) return false;
    return true;
}

std::vector<PageDef> GamesUi::page_list() const {
    if (account("steam").empty() && account("epic").empty()) return {{"gm_accounts", G(0xE77B), "Sign in"}};
    std::vector<PageDef> out;
    for (auto& p : gm_pages())
        if (std::string(p.key) != "gm_accounts") out.push_back(p);
    return out;
}

std::vector<PageDef> GamesUi::menu_pages() const {
    std::vector<PageDef> out;
    for (auto& p : gm_pages())
        if (std::string(p.key) != "gm_accounts") out.push_back(p);
    return out;
}

void GamesUi::start() {
    if (const char* lg = std::getenv("YOIZENTRA_LOGIN")) {
        std::string who = lg;
        if (who == "steam" || who == "epic") app.after(700, [this, who] { sign_in(who == "steam"); });
    }
    if (std::getenv("YOIZENTRA_GAMES_CHECK")) app.after(1500, [this] { check(false); });
    if (std::getenv("YOIZENTRA_OFFLINE")) return;
    loop_ = app.after(45000, [this] { loop(); });
}

void GamesUi::loop() {
    loop_ = 0;
    bool due = unix_now() - last_check() >= hours() * 3600.0 - 60;
    bool any = !account("steam").empty() || !account("epic").empty() || !trim(app.v_gm_hook.get()).empty();
    if (app.v_gm_auto.get() && any && due && !checking_) check(false);
    loop_ = app.after(10 * 60 * 1000, [this] { loop(); });
}

void GamesUi::toggle() {
    if (checking_) {
        app.toast("Already checking\xE2\x80\xA6", glyph::INFO);
        return;
    }
    check(true);
}

void GamesUi::check(bool manual) {
    if (checking_) return;
    checking_ = true;
    error_.clear();
    phase_ = "Looking for free games\xE2\x80\xA6";
    app.schedule_tick(50);
    std::string cc = games::country();
    app.bg([this, cc, manual] {
        std::vector<FreeGame> list;
        std::string err;
        try {
            auto e = games::epic_free(cc);
            list.insert(list.end(), e.begin(), e.end());
        } catch (const std::exception& e) {
            err += std::string("Epic: ") + e.what();
        }
        try {
            auto s = games::steam_free(cc);
            list.insert(list.end(), s.begin(), s.end());
        } catch (const std::exception& e) {
            err += std::string(err.empty() ? "" : "  \xC2\xB7  ") + "Steam: " + e.what();
        }
        app.post([this, list = std::move(list), err, manual]() mutable { on_found(std::move(list), err, manual); });
    });
}

void GamesUi::on_found(std::vector<FreeGame> list, const std::string& err, bool manual) {
    error_ = err;
    bool epic_ok = err.find("Epic:") == std::string::npos, steam_ok = err.find("Steam:") == std::string::npos;
    for (auto& g : free_)
        if ((g.store == "epic" && !epic_ok) || (g.store == "steam" && !steam_ok)) list.push_back(g);
    free_ = std::move(list);
    Json arr = Json::array();
    for (auto& g : free_) arr.push_back(g.to_json());
    st_["free"] = arr;
    st_["last"] = unix_now();

    std::set<std::string> seen;
    for (auto& s : st_["seen"].arr()) seen.insert(s.str());
    for (auto& g : free_) {
        if (g.upcoming || seen.count(g.key)) continue;
        seen.insert(g.key);
        if (app.v_gm_ping.get()) webhook("Free now on " + store_name(g.store), &g, false);
    }
    Json sj = Json::array();
    for (auto& g : free_) sj.push_back(g.key);
    st_["seen"] = sj;
    save();

    std::vector<FreeGame> steam;
    bool steam_claim = false;
    for (auto& g : free_)
        if (g.store == "steam" && !g.upcoming) {
            std::string s = status(g.key);
            if (s == "claimed" || s == "owned") continue;
            steam.push_back(g);
            if (wants(g, false)) steam_claim = true;
        }
    if (!account("steam").empty()) steam_job(steam, steam_claim);
    bool epic_open = false;
    for (auto& g : free_) {
        std::string s = status(g.key);
        if (g.store == "epic" && !g.upcoming && s != "claimed" && s != "owned") epic_open = true;
    }
    if (!account("epic").empty() && epic_open) {
        ++pending_;
        epic_owned([this] {
            for (auto& g : free_)
                if (g.store == "epic" && wants(g, false)) epic_job(g);
            job_done();
        });
    }
    if (pending_ == 0) job_done();
    else phase_ = "Claiming\xE2\x80\xA6";
    refresh();
    if (manual && free_.empty() && err.empty()) app.toast("Nothing is free right now.", glyph::INFO);
    if (!err.empty() && manual) app.toast(err, glyph::WARN, 6000);
}

void GamesUi::steam_job(std::vector<FreeGame> items, bool claim) {
    Json want = Json::array();
    for (auto& g : items) {
        Json w = Json::object();
        w["key"] = g.key;
        w["sub"] = g.subid;
        w["app"] = g.appid;
        w["base"] = g.base_appid;
        w["kind"] = g.kind;
        bool c = claim && (wants(g, false) || status(g.key) == "claiming");
        w["claim"] = c;
        if (c) {
            set_status(g.key, "claiming");
            tried(g.key);
        }
        want.push_back(w);
    }
    ++pending_;
    std::string script = "const want=" + want.dump() + ";\n" + STEAM_JS;
    browser().job(
        L"https://store.steampowered.com/account/", script, 4 * 60 * 1000,
        [this](const Json& m) {
            std::string state = m["state"].str();
            if (state == "error") {
                error_ = "Steam: " + m["error"].str();
                return true;
            }
            if (state != "done") return false;
            if (!m["signed"].truthy()) {
                if (!account("steam").empty()) app.toast("Your Steam sign-in ended. Sign in again.", glyph::WARN, 6000);
                set_account("steam", "");
                for (auto& [k, v] : st_["status"].items())
                    if (k.rfind("steam:", 0) == 0 && v.str() == "claiming") v = "";
                return true;
            }
            std::string name = trim(m["name"].str());
            set_account("steam", name.empty() ? "Signed in" : name);

            for (auto& o : m["out"].arr()) {
                std::string key = o["key"].str(), r = o["r"].str();
                if (r == "owned" && was_tried(key) && !in_history(key)) r = "claimed";
                set_status(key, r == "free" ? "" : r);
                if (r == "claimed")
                    for (auto& g : free_)
                        if (g.key == key) claimed(g);
                if (r == "failed") log_line("games: steam claim failed " + key + " " + o["body"].str());
            }
            return true;
        },
        [this](const std::string& err) {
            if (!err.empty() && err != "closed") {
                error_ = "Steam: " + (err == "timeout" ? std::string("the store didn't answer") : err);
                for (auto& [k, v] : st_["status"].items())
                    if (k.rfind("steam:", 0) == 0 && v.str() == "claiming") v = "failed";
            }
            job_done();
        });
}

const char* EPIC_OWNED_JS = R"JS(
if(window!==window.top)return;
if(!/\/p\//.test(location.pathname)){send({state:'done',owned:null,why:'page '+location.pathname});return;}
for(let i=0;i<60;i++){
  const nav=document.querySelector('egs-navigation');
  if(i>16&&nav&&nav.getAttribute('isloggedin')==='false'){send({state:'done',owned:null,why:'signed out'});return;}
  if(await ageGate())continue;
  const c=ctaBtn();
  const t=((c&&c.innerText)||'').replace(/\s+/g,' ').trim().toLowerCase();
  if(/in library|^owned|^play|^install/.test(t)){send({state:'done',owned:true,why:t});return;}
  if(t&&!/loading/.test(t)&&i>6){send({state:'done',owned:false,why:t});return;}
  await sleep(500);
}
send({state:'done',owned:null,why:'no button: ids '+[...new Set([...document.querySelectorAll('[data-testid]')].map(e=>e.getAttribute('data-testid')).filter(x=>/purchase|cta|buy|library|get|offer/i.test(x)))].slice(0,20).join(' ')+' | buttons '+[...document.querySelectorAll('button')].filter(avis).map(b=>(b.innerText||'').replace(/\s+/g,' ').trim()).filter(x=>x&&x.length<30).slice(0,25).join(' / ')});
)JS";

const char* EPIC_REFRESH_JS = R"JS(
if(window!==window.top)return;
const vis=e=>!!(e&&e.getClientRects().length);
const txt=()=>(document.body&&document.body.innerText)||'';
send({state:'step',step:'at '+location.href.slice(0,90)});
for(let i=0;i<40;i++){
  if(/store\.epicgames\.com$/.test(location.host)){
    const nav=document.querySelector('egs-navigation');
    if(nav&&nav.getAttribute('isloggedin')==='true'){send({state:'done',ok:true});return;}
    if(i===20&&!sessionStorage.getItem('ly_reload')){sessionStorage.setItem('ly_reload','1');location.reload();return;}
    if(i>36){send({state:'done',ok:false,why:'store still signed out '+location.href.slice(0,80)+' nav='+(nav?nav.getAttribute('isloggedin'):'none')});return;}
  }else if(/\/id\//.test(location.pathname)){
    if([...document.querySelectorAll('input[type=password]')].some(vis)){send({state:'done',ok:false,why:'password'});return;}
    if(/welcome back|switch-account/i.test(txt()+location.pathname)){
      const tile=[...document.querySelectorAll('button,[role=button],a')].find(e=>vis(e)&&/\*\*\*|@/.test(e.innerText||'')&&!/another account|privacy|manage/i.test(e.innerText||''));
      if(tile){tile.click();send({state:'step',step:'continue as you'});await sleep(4000);continue;}
    }
  }
  await sleep(500);
}
send({state:'done',ok:false,why:'stuck '+location.href.slice(0,80)});
)JS";

void GamesUi::epic_refresh(std::function<void(bool)> then) {
    auto res = std::make_shared<bool>(false);
    browser().job(
        L"https://www.epicgames.com/id/login?redirectUrl=https%3A%2F%2Fstore.epicgames.com%2Fen-US%2F", EPIC_REFRESH_JS, 60000,
        [res](const Json& m) {
            if (m["state"].str() == "step") log_line("games: epic session " + m["step"].str());
            if (m["state"].str() != "done") return m["state"].str() == "error";
            *res = m["ok"].as_bool();
            log_line(std::string("games: epic session ") + (*res ? "renewed" : "not renewed (" + m["why"].str() + ")"));
            return true;
        },
        [res, then = std::move(then)](const std::string&) { then(*res); });
}

void GamesUi::epic_owned(std::function<void()> then, bool retried) {
    owned_at_ = mono();
    auto todo = std::make_shared<std::vector<FreeGame>>();
    for (auto& g : free_) {
        std::string s = status(g.key);
        if (g.store == "epic" && !g.upcoming && s != "claimed" && s != "owned" &&
            g.url.find("/p/") != std::string::npos)
            todo->push_back(g);
    }
    auto found = std::make_shared<int>(0);
    auto out = std::make_shared<bool>(false);
    auto step = std::make_shared<std::function<void()>>();
    *step = [this, todo, found, out, retried, step, then = std::move(then)] {
        if (*out) {
            auto keep = then;
            *step = nullptr;
            if (retried) return keep();
            epic_refresh([this, keep](bool ok) {
                if (ok) epic_owned(keep, true);
                else keep();
            });
            return;
        }
        if (todo->empty()) {
            if (*found) {
                save();
                refresh();
            }
            auto keep = then;
            *step = nullptr;
            keep();
            return;
        }
        FreeGame g = todo->front();
        todo->erase(todo->begin());
        browser().job(
            widen(g.url), std::string(AGE_JS) + EPIC_OWNED_JS, 60000,
            [this, g, found, out](const Json& m) {
                if (m["state"].str() != "done") return m["state"].str() == "error";
                std::string why = m["why"].str();
                if (why == "signed out") *out = true;
                log_line("games: epic library " + g.title + " -> " +
                         (m["owned"].is_null() ? std::string("unknown") : m["owned"].as_bool() ? "yours" : "not yours") +
                         " (" + why.substr(0, 600) + ")");
                if (!m["owned"].is_null() && m["owned"].as_bool()) {
                    if (was_tried(g.key)) got_it(g);
                    else set_status(g.key, "owned");
                    ++*found;
                }
                return true;
            },
            [step](const std::string&) {
                if (*step) (*step)();
            });
    };
    (*step)();
}

void GamesUi::epic_job(const FreeGame& g) {
    set_status(g.key, "claiming");
    tried(g.key);
    ++pending_;
    std::string key = g.key, title = g.title;
    std::string product = g.url.find("store.epicgames.com/en-US/p/") != std::string::npos ? g.url : "";
    for (char& ch : product)
        if (ch == '\'' || ch == '\\' || ch == '\n') ch = ' ';
    std::string script = "const OFFER='1-" + g.ns + "-" + g.offer + "',PRODUCT='" + product + "';\n" + AGE_JS + EPIC_JS;
    log_line("games: epic claim " + title);
    auto asked = std::make_shared<bool>(false);
    auto last = std::make_shared<std::string>();
    browser().job(
        widen(games::epic_checkout_url(g)), script, 3 * 60 * 1000,
        [this, key, title, asked, last](const Json& m) {
            std::string state = m["state"].str();
            if (state == "step") {
                std::string st = m["step"].str() + (m["frame"].as_bool() ? " (inner page)" : "");
                if (st != *last) {
                    *last = st;
                    log_line("games: epic " + st + " | " + m["url"].str().substr(0, 120) + " | " + m["text"].str().substr(0, 120));
                }
                return false;
            }
            if (state == "click") {
                browser().click_at(m["x"].as_num(), m["y"].as_num());
                return false;
            }
            if (state == "need_you") {
                if (*asked) return false;
                *asked = true;
                browser().extend(11 * 60 * 1000);
                log_line("games: epic needs you (captcha) " + title);
                set_status(key, "need_you");
                browser().reveal(widen("Finish claiming " + title), false);
                app.toast("Epic wants you to confirm " + title + ". Finish it in the window that opened.", glyph::INFO, 8000);
                refresh();
                return false;
            }
            if (state == "error") {
                set_status(key, "failed");
                log_line("games: epic error " + key + " " + m["error"].str());
                return true;
            }
            if (state != "done") return false;
            std::string r = m["r"].str();
            if (r == "timeout" && *asked) return false;
            log_line("games: epic " + title + " -> " + r + (m["text"].str().empty() ? "" : " | " + m["text"].str().substr(0, 160)));
            if (r == "signed_out" && !epic_retry_.count(key)) {
                epic_retry_.insert(key);
                set_status(key, "claiming");
                ++pending_;
                epic_refresh([this, key](bool ok) {
                    for (auto& g : free_)
                        if (g.key == key) {
                            if (ok) epic_job(g);
                            else {
                                set_status(key, "");
                                set_account("epic", "");
                                app.toast("Your Epic sign-in ended. Sign in again.", glyph::WARN, 6000);
                            }
                        }
                    job_done();
                });
            } else if (r == "signed_out") {
                if (!account("epic").empty()) app.toast("Your Epic sign-in ended. Sign in again.", glyph::WARN, 6000);
                set_account("epic", "");
                set_status(key, "");
            } else if (r == "claimed" || r == "owned" || r == "region") {
                set_status(key, r);
                if (r == "claimed")
                    for (auto& g : free_)
                        if (g.key == key) claimed(g);
            } else {
                set_status(key, "failed");
                for (auto& g : free_)
                    if (g.key == key) open_in_epic(g, true);
                recheck_epic(90000);
            }
            return true;
        },
        [this, key, title, last](const std::string& err) {
            if (!err.empty()) {
                set_status(key, "failed");
                log_line("games: epic " + title + " -> " + err + " (last: " + *last + ")");
                bool opened = false;
                if (err != "closed")
                    for (auto& g : free_)
                        if (g.key == key) opened = open_in_epic(g, true);
                if (!opened && (err == "stuck" || err == "timeout"))
                    app.toast("Couldn't claim " + title + " on Epic. Press Claim to try again.", glyph::WARN, 6000);
                recheck_epic(err == "closed" ? 2500 : 90000);
            }
            job_done();
        },
        45000);
}

bool GamesUi::open_in_epic(const FreeGame& g, bool automatic) {
    if (automatic) {
        if (!app.v_gm_epic_app.get() || st_["opened"][g.key].truthy()) return false;
        st_["opened"][g.key] = true;
        save();
    }
    tried(g.key);
    save();
    std::string slug;
    if (auto at = g.url.find("/p/"); at != std::string::npos) slug = g.url.substr(at + 3);
    if (auto q = slug.find_first_of("?#"); q != std::string::npos) slug.resize(q);
    HKEY k = nullptr;
    bool launcher = RegOpenKeyExW(HKEY_CLASSES_ROOT, L"com.epicgames.launcher\\shell\\open\\command", 0, KEY_READ, &k) == ERROR_SUCCESS;
    if (k) RegCloseKey(k);
    std::string url;
    if (launcher && !slug.empty()) url = "com.epicgames.launcher://store/product/" + slug;
    else if (!g.ns.empty() && !g.offer.empty()) url = "https://store.epicgames.com/purchase?offers=1-" + g.ns + "-" + g.offer;
    else url = g.url;
    log_line("games: epic opened " + std::string(launcher ? "in the app " : "in the browser ") + url);
    platform::open_url(widen(url));
    app.toast((automatic ? "Couldn't claim " + g.title + " by itself. " : std::string()) +
                  (launcher ? "Opened it in the Epic Games app: press Get there." : "Opened it in your browser: press Get there."),
              glyph::INFO, 8000);
    recheck_epic(automatic ? 180000 : 60000);
    recheck_epic(240000);
    return true;
}

void GamesUi::claim_one(const std::string& key) {
    for (auto& g : free_) {
        if (g.key != key) continue;
        if (account(g.store).empty()) {
            sign_in(g.store == "steam");
            return;
        }
        set_status(key, "claiming");
        if (g.store == "steam") steam_job({g}, true);
        else
            epic_owned([this, key] {
                for (auto& x : free_)
                    if (x.key == key) {
                        if (status(key) == "owned") {
                            phase_.clear();
                            refresh();
                        }
                        else epic_job(x);
                        return;
                    }
            });
        phase_ = "Claiming " + g.title + "\xE2\x80\xA6";
        app.schedule_tick(50);
        refresh();
        return;
    }
}

void GamesUi::job_done() {
    if (pending_ > 0) --pending_;
    if (pending_ > 0) {
        refresh();
        return;
    }
    checking_ = false;
    phase_.clear();
    save();
    refresh();
}

void GamesUi::tried(const std::string& key) { st_["tried"][key] = true; }
bool GamesUi::was_tried(const std::string& key) const { return st_["tried"][key].truthy(); }
bool GamesUi::in_history(const std::string& key) const {
    for (auto& x : st_["history"].arr())
        if (x["key"].str() == key) return true;
    return false;
}

void GamesUi::got_it(const FreeGame& g) {
    set_status(g.key, "claimed");
    if (!in_history(g.key)) claimed(g, true);
    else save();
    refresh();
}

void GamesUi::forget(const std::string& key) {
    Json keep = Json::array();
    for (auto& x : st_["history"].arr())
        if (x["key"].str() != key) keep.push_back(x);
    st_["history"] = keep;
    if (status(key) == "claimed") set_status(key, "owned");
    st_["tried"].erase(key);
    save();
    refresh();
}

void GamesUi::recheck_epic(int ms) {
    if (account("epic").empty()) return;
    app.after(ms, [this] {
        bool open = false;
        for (auto& g : free_) {
            std::string s = status(g.key);
            if (g.store == "epic" && !g.upcoming && s != "claimed" && s != "owned" && s != "claiming" && s != "need_you") open = true;
        }
        if (open && !account("epic").empty()) epic_owned([this] { refresh(); });
    });
}

void GamesUi::claimed(const FreeGame& g, bool by_hand) {
    Json h = g.to_json();
    h["when"] = unix_now();
    if (by_hand) h["by_hand"] = true;
    Json hist = Json::array();
    hist.push_back(h);
    for (auto& x : st_["history"].arr())
        if (hist.size() < 500 && x["key"].str() != g.key) hist.push_back(x);
    st_["history"] = hist;
    save();
    app.toast((by_hand ? "Added " + g.title + " to Claimed." : "Claimed " + g.title + " on " + store_name(g.store) + "."),
              glyph::CHECK, 5000);
    webhook("Claimed on " + store_name(g.store), &g, false);
}

void GamesUi::webhook(const std::string& headline, const FreeGame* g, bool report) {
    std::string url = trim(app.v_gm_hook.get());
    if (url.empty()) {
        if (report) app.toast("Paste a webhook URL first.", glyph::WARN);
        return;
    }
    std::shared_ptr<FreeGame> copy = g ? std::make_shared<FreeGame>(*g) : nullptr;
    app.bg([this, url, headline, copy, report] {
        std::string err;
        bool ok = games::send_webhook(url, headline, copy.get(), err);
        if (!ok) log_line("games: webhook failed: " + err);
        app.post([this, ok, err, report] {
            if (report) app.toast(ok ? "Webhook works." : err, ok ? glyph::CHECK : glyph::WARN, 5000);
            else if (!ok) app.toast("Webhook: " + err, glyph::WARN, 5000);
        });
    });
}

void GamesUi::sign_in(bool steam) {
    auto store = steam ? GamesBrowser::Store::Steam : GamesBrowser::Store::Epic;
    browser().sign_in(store, [this, steam](const std::string& err) {
        if (err == "closed") return;
        if (!err.empty()) {
            app.toast(err, glyph::WARN, 5000);
            return;
        }
        signed_in(steam);
    });
}

void GamesUi::import_cookie(bool steam, const std::string& value, std::function<void(bool)> done) {
    auto store = steam ? GamesBrowser::Store::Steam : GamesBrowser::Store::Epic;
    browser().import_session(store, value, [this, steam, done](bool ok) {
        if (ok) signed_in(steam);
        if (done) done(ok);
    });
}

void GamesUi::signed_in(bool steam) {
    {
        std::string name = steam ? "steam" : "epic";
        set_account(name, "Signed in");
        app.toast(std::string("Signed in to ") + (steam ? "Steam." : "Epic Games."), glyph::CHECK);
        if (IsIconic(app.hwnd())) ShowWindow(app.hwnd(), SW_RESTORE);
        SetForegroundWindow(app.hwnd());
        if (steam) {
            std::vector<FreeGame> list;
            for (auto& g : free_)
                if (g.store == "steam" && !g.upcoming) list.push_back(g);
            ++pending_;
            checking_ = true;
            steam_job(list, false);
            job_done();
        } else {
            browser().session(GamesBrowser::Store::Epic, [this](const std::string& v) {
                std::string dn = games::jwt_field(v, "dn");
                if (!dn.empty()) set_account("epic", dn);
                refresh();
            });
        }
        refresh();
        if (app.v_gm_auto.get()) app.after(1500, [this] { if (!checking_) check(false); });
    }
}

void GamesUi::sign_out(bool steam) {
    browser().sign_out(steam ? GamesBrowser::Store::Steam : GamesBrowser::Store::Epic, [this, steam] {
        set_account(steam ? "steam" : "epic", "");
        app.toast(std::string("Signed out of ") + (steam ? "Steam." : "Epic Games."), glyph::CHECK);
        refresh();
    });
}

bool GamesUi::update_view(bool hidden) {
    if (hidden) return false;
    std::string key = std::string("gm") + (checking_ ? "1" : "0");
    if (key != app.btn_key_) {
        app.btn_key_ = key;
        if (checking_) app.btn_->update_look("Checking\xE2\x80\xA6", Button::Secondary, "", false);
        else app.btn_->update_look("Check now", Button::Primary, "", true);
    }
    std::string log;
    if (checking_) log = phase_;
    else if (!error_.empty()) log = error_;
    else if (last_check() > 0) {
        log = "Checked " + ago(last_check());
        if (app.v_gm_auto.get()) {
            double next = last_check() + hours() * 3600.0 - unix_now();
            if (next > 60) log += "  \xC2\xB7  next in " + (next >= 3600 ? std::to_string(static_cast<int>(next / 3600 + 0.5)) + " h"
                                                                           : std::to_string(static_cast<int>(next / 60)) + " min");
        }
    } else log = "Not checked yet";
    std::string st = checking_ ? "running" : (!error_.empty() ? "error" : "idle");
    app.status_lbl_->set_text(checking_ || std::getenv("YOIZENTRA_SKELETON") ? "Checking\xE2\x80\xA6" : (st == "error" ? "Error" : "Ready"));
    app.log_lbl_->set_text(log);
    if (app.dot_status_ != st || checking_) {
        app.dot_status_ = st;
        app.dot_->invalidate();
    }
    return checking_ && anim().enabled;
}

void GamesUi::refresh() {
    app.gate("games");
    if (app.shell_) app.rebuild_sidebar();
    for (auto& p : gm_pages()) dirty_.insert(p.key);
    if (app.category == "games" && dirty_.count(app.page())) render(app.page());
}

void GamesUi::on_show(const std::string& key) {
    if (dirty_.count(key)) render(key);
    if (key == "gm_free" && !checking_ && !account("epic").empty() && mono() - owned_at_ > 300) {
        bool open = false;
        for (auto& g : free_) {
            std::string s = status(g.key);
            if (g.store == "epic" && !g.upcoming && s != "claimed" && s != "owned" && s != "claiming" && s != "need_you") open = true;
        }
        if (open) epic_owned([] {});
    }
}

void GamesUi::on_theme() {
    for (auto& p : gm_pages()) dirty_.insert(p.key);
    if (app.shell_ && app.category == "games" && dirty_.count(app.page())) render(app.page());
}

void GamesUi::build_page(const std::string& key, Box* p) {
    if (key == "gm_auto") return page_auto(p);
    if (key == "gm_free") app.header(p, key, "Free games", "Free to keep right now on Steam and Epic.");
    else if (key == "gm_claimed") app.header(p, key, "Claimed", "Everything Yoizentra picked up for you.");
    else if (key == "gm_accounts") app.header(p, key, "Accounts", "Your Steam and Epic sign-ins.");
    boxes_[key] = col(p);
    dirty_.insert(key);
    render(key);
}

void GamesUi::render(const std::string& key) {
    auto it = boxes_.find(key);
    if (it == boxes_.end() || !app.built(key)) return;
    dirty_.erase(key);
    Box* b = it->second;
    bool skel = has_skeleton(b);
    b->clear();
    if (key == "gm_free") fill_free(b);
    else if (key == "gm_claimed") fill_claimed(b);
    else if (key == "gm_accounts") fill_accounts(b);
    if (skel && !has_skeleton(b)) reveal_kids(b);
    bump_layout_gen();
    app.relayout();
}

gfx::Image::Ptr GamesUi::pic(const std::string& url) {
    if (url.empty()) return nullptr;
    auto it = pics_.find(url);
    if (it != pics_.end()) return it->second;
    if (pic_pending_.count(url)) return nullptr;
    pic_pending_.insert(url);
    app.bg([this, url] {
        gfx::Image::Ptr im;
        try {
            auto r = net::get(url, {{"User-Agent", "Mozilla/5.0 Yoizentra"}}, 15000);
            if (r.ok()) im = gfx::Image::decode(r.body, 480);
        } catch (...) {
        }
        app.post([this, url, im] {
            pic_pending_.erase(url);
            pics_[url] = im;
            if (redraw_pending_) return;
            redraw_pending_ = true;
            app.after(250, [this] {
                redraw_pending_ = false;
                dirty_.insert("gm_free");
                dirty_.insert("gm_claimed");
                if (app.category == "games" && dirty_.count(app.page())) render(app.page());
            });
        });
    });
    return nullptr;
}

void GamesUi::game_row(Box* parent, const FreeGame& g, bool history, double when, bool by_hand) {
    Card* c = parent->add<Card>(12);
    c->margin.b = 10;
    Box* r = ui::row(c, 14);
    r->cross = Align::Center;
    auto img = pic(g.image);
    Color sc = store_color(g.store);
    std::string letter = g.store == "steam" ? "S" : "E";
    auto* cover = r->add<Painter>(124, 58, [img, sc, letter](Canvas& cv, RectF rr) {
        if (img && img->w() > 0 && img->h() > 0) {
            float k = std::max(rr.w / img->w(), rr.h / img->h());
            float w = img->w() * k, h = img->h() * k;
            cv.push_layer(rr, 8);
            cv.image(*img, {rr.cx() - w / 2, rr.cy() - h / 2, w, h});
            cv.pop_layer();
        } else {
            cv.fill_rrect(rr, 8, T().card2);
            cv.text(letter, with_size(F().h1, 20), rr, T().text, HAlign::Center, VAlign::Middle);
        }
    });
    std::string url = g.url;
    cover->click = [url](const MouseEv&) { platform::open_url(widen(url)); };
    cover->cur = Cursor::Hand;
    Box* t = col(r);
    t->flex = 1;
    auto* title = app.label(t, g.title, F().bodyb);
    title->on_click = [url] { platform::open_url(widen(url)); };
    std::vector<std::string> meta = {store_name(g.store)};
    if (g.kind == "dlc") meta.push_back("DLC");
    else if (g.kind != "game") meta.push_back(g.kind);
    if (!g.was.empty()) meta.push_back("was " + g.was);
    if (history) meta.push_back((by_hand ? "got by hand " : "claimed ") + ago(when));
    else if (g.upcoming && g.starts > 0) meta.push_back("free from " + when_text(g.starts));
    else if (g.ends > 0) meta.push_back("free until " + when_text(g.ends));
    app.label(t, join(meta, "  \xC2\xB7  "), F().small, Ink(&Theme::muted))->margin.t = 3;
    if (!history && !g.upcoming) status_ctrl(r, g);
    if (history) {
        std::string key = g.key;
        r->add<IconButton>(glyph::CLOSE, [this, key] { app.post([this, key] { forget(key); }); });
    }
}

Widget* GamesUi::status_ctrl(Box* parent, const FreeGame& g) {
    std::string s = status(g.key);
    std::string key = g.key;
    auto tag = [&](const std::string& text, Ink ink) {
        auto* l = app.label(parent, text, F().bodyb, std::move(ink));
        l->margin.r = 6;
        return l;
    };
    if (s == "claimed") return tag("Claimed", Ink(GREEN));
    if (s == "owned") {
        tag("In your library", Ink(&Theme::muted));
        if (in_history(key)) return nullptr;
        return parent->add<Button>("Add to Claimed", [this, g] { app.post([this, g] { got_it(g); }); }, Button::Secondary,
                                   glyph::ADD, 34);
    }
    if (s == "nobase") return tag("Needs the base game", Ink(&Theme::muted));
    if (s == "region") return tag("Not in your region", Ink(&Theme::muted));
    if (s == "claiming") return tag("Claiming\xE2\x80\xA6", Ink(&Theme::muted));
    if (s == "failed" || s == "need_you") {
        auto* m = parent->add<Button>("I got it", [this, g] { app.post([this, g] { got_it(g); }); }, Button::Secondary,
                                      glyph::CHECK, 34);
        m->margin.r = 8;
    }
    if (s == "need_you")
        return parent->add<Button>("Show", [this, title = g.title] { browser().reveal(widen("Finish claiming " + title), true); },
                                   Button::Primary, nullptr, 34);
    if (account(g.store).empty())
        return parent->add<Button>("Sign in", [this, steam = g.store == "steam"] { sign_in(steam); }, Button::Secondary,
                                   nullptr, 34);
    if (g.store == "epic") {
        auto* o = parent->add<Button>(s == "failed" ? "Open in Epic" : "Epic app", [this, g] { open_in_epic(g, false); },
                                      s == "failed" ? Button::Primary : Button::Secondary, nullptr, 34);
        o->margin.r = 8;
        if (s == "failed")
            return parent->add<Button>("Try again", [this, key] { claim_one(key); }, Button::Secondary, nullptr, 34);
    }
    return parent->add<Button>(s == "failed" ? "Try again" : "Claim", [this, key] { claim_one(key); }, Button::Primary,
                               nullptr, 34);
}

void GamesUi::fill_free(Box* b) {
    std::vector<const FreeGame*> now, soon;
    for (auto& g : free_) (g.upcoming ? soon : now).push_back(&g);
    std::stable_sort(now.begin(), now.end(), [](const FreeGame* a, const FreeGame* c) {
        if ((a->kind == "game") != (c->kind == "game")) return a->kind == "game";
        return a->store == "epic" && c->store != "epic";
    });
    if (std::getenv("YOIZENTRA_SKELETON")) now.clear();
    if (now.empty() && (checking_ || std::getenv("YOIZENTRA_SKELETON"))) {
        b->add<Skeleton>(3, 82);
    } else if (now.empty()) {
        Card* c = b->add<Card>(22);
        app.label(c, last_check() > 0 ? "Nothing is free right now." : "Not checked yet.", F().bodyb);
        auto* btn = c->add<Button>("Check now", [this] { toggle(); }, Button::Secondary, glyph::REFRESH, 34);
        btn->align = Align::Start;
        btn->margin.t = 12;
    }
    for (auto* g : now) game_row(b, *g, false, 0);
    if (!soon.empty()) {
        app.section(b, "Coming next");
        for (auto* g : soon) game_row(b, *g, false, 0);
    }
}

void GamesUi::fill_claimed(Box* b) {
    const Json& h = st_["history"];
    if (h.empty()) {
        Card* c = b->add<Card>(22);
        app.label(c, "Nothing claimed yet.", F().bodyb);
        return;
    }
    int steam = 0, epic = 0, hand = 0;
    for (auto& x : h.arr()) {
        (x["store"].str() == "steam" ? steam : epic)++;
        if (x["by_hand"].truthy()) ++hand;
    }
    app.wr->tiles(b, {
        {std::to_string(h.size()), "claimed in total", G(0xE73E), Color::hex("#a855f7")},
        {std::to_string(steam), "on Steam", "@steam", STEAM_C},
        {std::to_string(epic), "on Epic Games", "@epic", EPIC_C},
        {std::to_string(hand), "got by hand", glyph::PERSON, Color::hex("#22c55e")},
    });
    app.section(b, "History");
    for (auto& x : h.arr()) game_row(b, FreeGame::from_json(x), true, x["when"].as_num(), x["by_hand"].truthy());
}

void GamesUi::fill_accounts(Box* b) {
    for (bool steam : {true, false}) {
        std::string store = steam ? "steam" : "epic";
        std::string who = account(store);
        Card* c = b->add<Card>(20);
        c->margin.b = 12;
        Box* r = ui::row(c, 14);
        r->cross = Align::Center;
        Color sc = store_color(store);
        (void)sc;
        r->add<Painter>(44, 44, [steam](Canvas& cv, RectF rr) {
            cv.fill_rrect(rr, 10, T().card2);
            cv.stroke_rrect(rr.inset(0.5f, 0.5f, 0.5f, 0.5f), 10, T().line, 1);
            RectF in = rr.inset(12, 12, 12, 12);
            if (steam) paint_steam(cv, in, T().text);
            else paint_epic(cv, in, T().text);
        });
        Box* t = col(r);
        t->flex = 1;
        app.label(t, steam ? "Steam" : "Epic Games", F().h2);
        app.label(t, who.empty() ? "Not signed in" : who, F().small, Ink(&Theme::muted))->margin.t = 2;
        if (who.empty())
            r->add<Button>("Sign in", [this, steam] { sign_in(steam); }, Button::Primary, "\xEE\xA3\x97", 36);
        else
            r->add<Button>("Sign out", [this, steam] { sign_out(steam); }, Button::Secondary, nullptr, 36);
    }
}

void GamesUi::page_auto(Box* p) {
    app.header(p, "gm_auto", "Auto claim", "What gets claimed, how often, and who hears about it.");
    Card* c = p->add<Card>();
    app.row(c, "Auto claim", "Checks in the background and claims what's free.", std::make_unique<Toggle>(&app.v_gm_auto),
            false);
    app.row(c, "Steam", "", std::make_unique<Toggle>(&app.v_gm_steam));
    app.row(c, "Epic Games", "", std::make_unique<Toggle>(&app.v_gm_epic));
    app.row(c, "Open the Epic app", "When Epic won't let Yoizentra claim a game, opens it in the Epic Games app for you.",
            std::make_unique<Toggle>(&app.v_gm_epic_app));
    app.row(c, "DLC and extras", "Also claims free DLC. On Steam only for games you own.",
            std::make_unique<Toggle>(&app.v_gm_dlc));
    app.row(c, "Check every", "",
            std::make_unique<Segmented>(&app.v_gm_hours, std::vector<std::pair<std::string, std::string>>{
                                                              {"1", "1 h"}, {"3", "3 h"}, {"6", "6 h"}, {"12", "12 h"}}));
    app.section(p, "Webhook");
    Card* w = p->add<Card>();
    app.label(w, "Webhook URL", F().bodyb);
    app.label(w, "Discord, or anything that takes JSON.", F().small, Ink(&Theme::muted))->margin.t = 2;
    auto* f = w->add<Field>(&app.v_gm_hook, true);
    f->fixed_w = -1;
    f->margin.t = 10;
    f->placeholder = "https://discord.com/api/webhooks/\xE2\x80\xA6";
    app.row(w, "New free games too", "A message when something becomes free, not only when it's claimed.",
            std::make_unique<Toggle>(&app.v_gm_ping));
    auto* t = w->add<Button>("Send a test", [this] { webhook("Yoizentra webhook works.", nullptr, true); }, Button::Secondary,
                             "\xEE\x9C\xA4", 34);
    t->align = Align::Start;
    t->margin.t = 16;
}

}
