#include "koleos_ota.h"

#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "koleos_ble.h"
#include "koleos_board.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

static const char *TAG = "koleos_ota";

#ifndef CONFIG_KOLEOS_OTA_AP_SSID
#define CONFIG_KOLEOS_OTA_AP_SSID "Koleos-OBD-OTA"
#endif
#ifndef CONFIG_KOLEOS_OTA_AP_PASSWORD
#define CONFIG_KOLEOS_OTA_AP_PASSWORD "12345678"
#endif
#ifndef CONFIG_KOLEOS_OTA_STA_SSID
#define CONFIG_KOLEOS_OTA_STA_SSID ""
#endif
#ifndef CONFIG_KOLEOS_OTA_STA_PASSWORD
#define CONFIG_KOLEOS_OTA_STA_PASSWORD ""
#endif
#ifndef CONFIG_KOLEOS_OTA_URL
#define CONFIG_KOLEOS_OTA_URL "https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin"
#endif

#define KOLEOS_OTA_NVS_NS          "koleos_ota"
#define KOLEOS_OTA_CHUNK           4096
#define KOLEOS_OTA_STA_TIMEOUT_MS  18000
#define KOLEOS_OTA_WORKER_STACK    10240
#define KOLEOS_OTA_SCAN_JSON_MAX   6144
#define KOLEOS_OTA_SCAN_WAIT_MS    20000
#define KOLEOS_OTA_REQ_NONE        0
#define KOLEOS_OTA_REQ_AP          1
#define KOLEOS_OTA_REQ_URL         2
#define KOLEOS_OTA_REQ_STOP        3
#define KOLEOS_OTA_REQ_TIME        4
#define WIFI_GOT_IP_BIT            BIT0
#define WIFI_FAIL_BIT              BIT1

static SemaphoreHandle_t s_mux;
static SemaphoreHandle_t s_scan_mux;
static SemaphoreHandle_t s_nvs_mux;
static EventGroupHandle_t s_wifi_evt;
static koleos_ota_snapshot_t s_snap;
static _Atomic bool s_inited;
static _Atomic bool s_active;
static _Atomic bool s_flashing;
static _Atomic bool s_abort;
static _Atomic bool s_stop_pending;
static _Atomic bool s_sta_connecting;
static _Atomic bool s_sntp_synced;
static _Atomic int s_req;
static _Atomic int s_state;
static _Atomic int s_ota_source;
static TaskHandle_t s_worker;
static httpd_handle_t s_httpd;
static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;
static esp_timer_handle_t s_reboot_timer;
static bool s_nvs_ready;
static bool s_netif_ready;
static bool s_event_ready;
static bool s_wifi_inited;
static _Atomic bool s_wifi_started;
static bool s_handlers_ready;
static _Atomic int s_sta_retries;
static _Atomic bool s_src_dirty;
static char s_sta_ssid[KOLEOS_OTA_SSID_MAX + 1];
static char s_sta_pass[KOLEOS_OTA_PASS_MAX];
static char s_ota_url[KOLEOS_OTA_URL_MAX + 1];

static void post_req(int req);
static void resolve_running_identity(char *ver_out, size_t ver_len, char *slot_out, size_t slot_len);

static const char INDEX_HTML[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Koleos OTA</title><style>"
    "body{margin:0;background:#000;color:#18D97A;font-family:sans-serif;}"
    "main{max-width:420px;margin:24px auto;padding:16px;}"
    "h1{color:#38BDF8;font-size:22px;margin:0 0 8px;}"
    "p,label{color:#8E9299;font-size:14px;}"
    ".card{background:#0D1117;border:1px solid #38BDF8;border-radius:12px;padding:14px;margin:12px 0;}"
    "input,button,select{width:100%;box-sizing:border-box;margin:6px 0;padding:10px;border-radius:8px;border:0;}"
    "input,select{background:#111;color:#fff;}"
    "button{background:#18D97A;color:#000;font-weight:700;}"
    ".row{display:flex;gap:8px;align-items:center;}"
    ".row input{flex:1;}"
    ".row button{width:auto;flex:0 0 auto;background:#38BDF8;padding:10px 12px;}"
    "#scanmsg{min-height:18px;margin:4px 0 0;}"
    "#bar{height:10px;background:#1F2937;border-radius:6px;overflow:hidden;}"
    "#fill{height:10px;width:0;background:#38BDF8;}"
    "#pct{color:#F59E0B;}"
    ".frow{display:flex;gap:8px;align-items:center;padding:8px 0;border-top:1px solid #1F2937;}"
    ".finfo{flex:1;min-width:0;}"
    ".fname{color:#E5E7EB;font-size:13px;word-break:break-all;}"
    ".fsize{color:#8E9299;font-size:11px;}"
    ".fbtn{width:auto;flex:0 0 auto;margin:0;padding:6px 10px;font-size:12px;border-radius:6px;text-decoration:none;font-weight:700;border:0;cursor:pointer;}"
    ".fdl{background:#38BDF8;color:#000;}"
    ".fdel{background:#374151;color:#F87171;}"
    ".fdel.arm{background:#EF4444;color:#fff;}"
    "#sdmsg{min-height:16px;margin:6px 0 0;}"
    "#blelog{background:#05070A;color:#E5E7EB;font:11px/1.4 monospace;padding:8px;border-radius:8px;max-height:220px;overflow:auto;white-space:pre-wrap;word-break:break-all;margin:6px 0 0;border:1px solid #1F2937;}"
    ".bgrid{display:flex;gap:6px;flex-wrap:wrap;}"
    ".bgrid button{width:auto;flex:1 1 auto;margin:0;padding:8px 8px;font-size:12px;}"
    "</style></head><body><main>"
    "<h1>KOLEOS OTA</h1>"
    "<p id='meta'>Loading...</p>"
    "<div class='row'><p id='rtc' style='flex:1;margin:0'>RTC: --</p>"
    "<button type='button' onclick='syncTime(false)' style='margin:0'>SYNC PHONE TIME</button></div>"
    "<div class='card'><label>Firmware .bin</label>"
    "<input id='fw' type='file' accept='.bin'>"
    "<button onclick='upload()'>UPLOAD AND FLASH</button>"
    "<div id='bar'><div id='fill'></div></div><p id='pct'>0%</p></div>"
    "<div class='card'><div class='row'>"
    "<label style='flex:1;margin:0'>SD Card Files</label>"
    "<button type='button' onclick='loadFiles()' style='margin:0;padding:6px 10px'>REFRESH</button></div>"
    "<p id='sdmsg'>Loading...</p><div id='sdlist'></div></div>"
    "<div class='card'><div class='row'>"
    "<label style='flex:1;margin:0'>BLE Remote &amp; Pairing Log</label>"
    "<button type='button' onclick='loadBleLog()' style='margin:0;padding:6px 10px'>REFRESH</button></div>"
    "<div class='bgrid' style='margin-top:6px'>"
    "<button type='button' onclick='bleCmd(\"/ble/pair\")'>BLE PAIR</button>"
    "<button type='button' onclick='bleCmd(\"/ble/unpair\")' style='background:#374151;color:#F59E0B'>UNPAIR</button>"
    "<button type='button' onclick='bleCmd(\"/ble/log/clear\")' style='background:#374151;color:#E5E7EB'>CLEAR</button>"
    "<button type='button' onclick='saveBleLog()' style='background:#38BDF8;color:#000'>SAVE TXT</button></div>"
    "<pre id='blelog'>Loading...</pre>"
    "<div style='border-top:1px solid #1F2937;margin-top:10px;padding-top:8px'>"
    "<label>Dial Resolution (CPR / 360&deg;)</label>"
    "<select id='dcpr' onchange='previewDial()'>"
    "<option value='0'>Auto (step=15)</option>"
    "<option value='3600'>3600 (0.1&deg; High-Res)</option>"
    "<option value='360'>360 (1&deg; Standard)</option>"
    "<option value='180'>180 (2&deg;)</option>"
    "<option value='72'>72 (5&deg;)</option>"
    "<option value='36'>36 (10&deg; Detent)</option>"
    "<option value='24'>24 (15&deg; Detent)</option>"
    "</select>"
    "<label>Angle per Page (&deg;)</label>"
    "<input id='ddeg' type='number' min='1' max='180' step='1' value='15' oninput='previewDial()'>"
    "<p id='dialmsg' style='min-height:16px;margin:4px 0'></p>"
    "<button type='button' onclick='saveDial()'>SAVE DIAL SETTINGS</button>"
    "</div></div>"
    "<div class='card'><label>Station SSID</label>"
    "<div class='row'><input id='ssid' maxlength='32'>"
    "<button type='button' onclick='scanWifi()'>SCAN WIFI</button></div>"
    "<select id='nets'><option value=''>Nearby networks</option></select>"
    "<p id='scanmsg'></p>"
    "<label>Station password</label><input id='pass' type='password' maxlength='63'>"
    "<label>Download Source</label>"
    "<select id='src'>"
    "<option value='0'>AUTO (Custom / 16 Mirrors / GitHub fallback)</option>"
    "<option value='10'>EO-COM (edgeone.gh-proxy.com)</option>"
    "<option value='11'>HK-COM (hk.gh-proxy.com)</option>"
    "<option value='12'>MONLOR (gh.monlor.com)</option>"
    "<option value='13'>GH-J8 (gh.j8.work)</option>"
    "<option value='2'>GHPROXY (gh-proxy.com)</option>"
    "<option value='14'>CDN-ORG (cdn.gh-proxy.org)</option>"
    "<option value='6'>GH-ORG (gh-proxy.org)</option>"
    "<option value='8'>HK-PROXY (hk.gh-proxy.org)</option>"
    "<option value='15'>WGET-LA (wget.la)</option>"
    "<option value='16'>NXNOW (gh.nxnow.top)</option>"
    "<option value='17'>FASTGIT (fastgit.cc)</option>"
    "<option value='7'>GH-NET (ghproxy.net)</option>"
    "<option value='18'>DPIK (gh.dpik.top)</option>"
    "<option value='5'>EdgeOne Org (edgeone.gh-proxy.org)</option>"
    "<option value='1'>GHFAST (ghfast.top)</option>"
    "<option value='9'>AKAMS (github.akams.cn)</option>"
    "<option value='3'>GitHub Direct</option>"
    "<option value='4'>Custom URL only</option>"
    "</select>"
    "<label>Custom / Default OTA URL</label><input id='url' maxlength='256' placeholder='https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin'>"
    "<button onclick='save()'>SAVE WIFI AND SOURCE</button><p id='msg'></p></div>"
    "<script>"
    "async function refresh(){try{const r=await fetch('/status');const j=await r.json();"
    "document.getElementById('meta').textContent=((j.version&&j.version[0]==='v')?'':'v')+j.version+' - '+j.slot+' - '+j.state;"
    "document.getElementById('rtc').textContent='RTC: '+(j.rtc||'NOT SET');"
    "document.getElementById('ssid').value=j.sta_ssid||'';"
    "document.getElementById('url').value=j.url||'';"
    "if(typeof j.src==='number'){document.getElementById('src').value=String(j.src);}}catch(e){}}"
    "async function syncTime(autoMode){const d=new Date();if(d.getFullYear()<2024)return;"
    "const b=new URLSearchParams();b.set('year',String(d.getFullYear()));"
    "b.set('month',String(d.getMonth()+1));b.set('day',String(d.getDate()));"
    "b.set('hour',String(d.getHours()));b.set('min',String(d.getMinutes()));"
    "b.set('sec',String(d.getSeconds()));b.set('dotw',String(d.getDay()));"
    "try{const r=await fetch('/time',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b});"
    "const t=await r.text();"
    "if(r.ok){document.getElementById('rtc').textContent='RTC: '+t.replace('SYNCED ','')+' (SYNCED)';}"
    "else if(!autoMode){document.getElementById('rtc').textContent='RTC: SYNC FAILED';}}"
    "catch(e){if(!autoMode)document.getElementById('rtc').textContent='RTC: SYNC FAILED';}}"
    "function fillNets(list){const sel=document.getElementById('nets');"
    "sel.innerHTML='';const first=document.createElement('option');first.value='';"
    "first.textContent=list.length?('Select network ('+list.length+')'):'No networks found';"
    "sel.appendChild(first);list.forEach(function(n){const o=document.createElement('option');"
    "o.value=n.ssid;o.textContent=n.ssid+' ('+n.rssi+' dBm, '+(n.auth?'WPA':'OPEN')+')';"
    "sel.appendChild(o);});}"
    "async function scanWifi(){const st=document.getElementById('scanmsg');"
    "st.textContent='Scanning...';try{const r=await fetch('/scan');"
    "if(!r.ok){st.textContent=r.status==409?'Scan busy, try again':'Scan failed';return;}"
    "const j=await r.json();if(!Array.isArray(j)){st.textContent='Scan failed';return;}"
    "fillNets(j);st.textContent=j.length?(j.length+' network(s) found'):'No networks found';}"
    "catch(e){st.textContent='Scan failed';}}"
    "document.getElementById('nets').onchange=function(){"
    "const v=this.value;if(!v){return;}"
    "document.getElementById('ssid').value=v;document.getElementById('pass').focus();};"
    "function upload(){const f=document.getElementById('fw').files[0];if(!f){return;}"
    "const x=new XMLHttpRequest();x.open('POST','/ota');"
    "x.setRequestHeader('Content-Type','application/octet-stream');"
    "x.upload.onprogress=function(e){if(!e.lengthComputable)return;"
    "const p=Math.round(e.loaded*100/e.total);document.getElementById('fill').style.width=p+'%';"
    "document.getElementById('pct').textContent=p+'%';};"
    "x.onload=function(){document.getElementById('pct').textContent=x.status==200?'DONE':'ERROR';};"
    "x.send(f);}"
    "async function save(){const b=new URLSearchParams();"
    "b.set('ssid',document.getElementById('ssid').value);"
    "b.set('pass',document.getElementById('pass').value);"
    "b.set('url',document.getElementById('url').value);"
    "b.set('src',document.getElementById('src').value);"
    "const r=await fetch('/config',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b});"
    "document.getElementById('msg').textContent=r.ok?'SAVED':'SAVE FAILED';}"
    "function fmtSz(n){if(n>=1048576)return(n/1048576).toFixed(2)+' MB';"
    "if(n>=1024)return(n/1024).toFixed(1)+' KB';return n+' B';}"
    "async function delFile(name,btn){if(!btn.dataset.arm){btn.dataset.arm='1';"
    "btn.className='fbtn fdel arm';btn.textContent='CONFIRM';"
    "setTimeout(function(){if(btn.isConnected&&btn.dataset.arm){delete btn.dataset.arm;"
    "btn.className='fbtn fdel';btn.textContent='DEL';}},4000);return;}"
    "const st=document.getElementById('sdmsg');btn.disabled=true;"
    "try{const b=new URLSearchParams();b.set('name',name);"
    "const r=await fetch('/sd/delete',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b});"
    "if(r.ok){await loadFiles();}else{st.textContent='Delete failed ('+r.status+')';btn.disabled=false;}}"
    "catch(e){st.textContent='Delete failed';btn.disabled=false;}}"
    "async function loadFiles(){const st=document.getElementById('sdmsg');"
    "const box=document.getElementById('sdlist');st.textContent='Reading SD...';"
    "try{const r=await fetch('/sd/list',{cache:'no-store'});"
    "if(!r.ok){st.textContent=r.status==409?'SD busy, retry':'SD read failed';return;}"
    "const j=await r.json();box.textContent='';"
    "if(!j||!j.ok){st.textContent='No SD card detected';return;}"
    "const list=Array.isArray(j.files)?j.files:[];"
    "if(!list.length){st.textContent='SD card empty';return;}"
    "st.textContent=list.length+' file(s)';"
    "list.forEach(function(f){const row=document.createElement('div');row.className='frow';"
    "const info=document.createElement('div');info.className='finfo';"
    "const nm=document.createElement('div');nm.className='fname';nm.textContent=f.name;"
    "const sz=document.createElement('div');sz.className='fsize';sz.textContent=fmtSz(f.size||0);"
    "info.appendChild(nm);info.appendChild(sz);row.appendChild(info);"
    "const a=document.createElement('a');a.className='fbtn fdl';"
    "a.href='/sd/download?name='+encodeURIComponent(f.name);"
    "a.setAttribute('download',f.name);a.textContent='DL';row.appendChild(a);"
    "const d=document.createElement('button');d.type='button';d.className='fbtn fdel';"
    "d.textContent='DEL';d.onclick=function(){delFile(f.name,d);};row.appendChild(d);"
    "box.appendChild(row);});}catch(e){st.textContent='SD read failed';}}"
    "let lastBleLog='';"
    "async function loadBleLog(){try{const r=await fetch('/ble/log',{cache:'no-store'});if(!r.ok)return;"
    "const t=await r.text();lastBleLog=t;const el=document.getElementById('blelog');"
    "const atBot=(el.scrollTop+el.clientHeight>=el.scrollHeight-24);el.textContent=t;"
    "if(atBot)el.scrollTop=el.scrollHeight;}catch(e){}}"
    "async function bleCmd(u){try{await fetch(u,{method:'POST'});setTimeout(loadBleLog,250);}catch(e){}}"
    "function saveBleLog(){const b=new Blob([lastBleLog||document.getElementById('blelog').textContent||''],{type:'text/plain'});"
    "const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='koleos_ble_log.txt';"
    "a.click();setTimeout(function(){URL.revokeObjectURL(a.href);},1000);}"
    "function previewDial(){const c=parseInt(document.getElementById('dcpr').value,10)||0;"
    "const d=parseInt(document.getElementById('ddeg').value,10)||15;"
    "const m=document.getElementById('dialmsg');"
    "if(c===0){m.textContent='Effective step: 15 (Auto; choose CPR to tune by angle)';}"
    "else{const s=Math.max(1,Math.floor((c*Math.min(180,Math.max(1,d))+180)/360));"
    "m.textContent='Effective step: '+s+' count(s) (~'+d+' deg/page)';}}"
    "function setDialCpr(val){const sel=document.getElementById('dcpr');const sv=String(val);"
    "if(![].some.call(sel.options,function(o){return o.value===sv;})){"
    "const o=document.createElement('option');o.value=sv;o.textContent=sv+' (Custom)';sel.appendChild(o);}"
    "sel.value=sv;}"
    "async function loadDialCfg(){try{const r=await fetch('/ble/dial',{cache:'no-store'});if(!r.ok)return;"
    "const j=await r.json();setDialCpr(j.cpr||0);"
    "document.getElementById('ddeg').value=String(j.deg||15);previewDial();}catch(e){}}"
    "async function saveDial(){const c=parseInt(document.getElementById('dcpr').value,10)||0;"
    "const d=parseInt(document.getElementById('ddeg').value,10);"
    "const m=document.getElementById('dialmsg');"
    "if(!Number.isFinite(d)||d<1||d>180){m.textContent='Angle must be 1..180';return;}"
    "try{const b=new URLSearchParams();b.set('cpr',String(c));b.set('deg',String(d));"
    "const r=await fetch('/ble/dial',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b});"
    "if(!r.ok){m.textContent='SAVE FAILED ('+r.status+')';return;}"
    "const j=await r.json();setDialCpr(j.cpr||0);document.getElementById('ddeg').value=String(j.deg||15);"
    "m.textContent='SAVED: step='+j.step+' (cpr='+j.cpr+', deg='+j.deg+')';}catch(e){m.textContent='SAVE FAILED';}}"
    "refresh();loadBleLog();loadDialCfg();setInterval(loadBleLog,2000);loadFiles().then(function(){syncTime(true);scanWifi();});"
    "</script></main></body></html>";

static void copy_trunc(char *dst, size_t dst_len, const char *src)
{
    size_t n = 0;

    if (dst == NULL || dst_len == 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    /* Copy by hand instead of strncpy(): GCC's -Wstringop-truncation fires
     * when the source length is known to be >= dst_len - 1, which is the
     * normal case for the fixed-size buffers below. The loop keeps the exact
     * same semantics: at most dst_len - 1 characters plus a NUL terminator. */
    while (src[n] != '\0' && n + 1 < dst_len) {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
}

static void set_status_locked(koleos_ota_state_t state, const char *status, const char *info)
{
    if (!koleos_ota_transition_ok(s_snap.state, state) && s_snap.state != state) {
        ESP_LOGW(TAG, "State %s -> %s", koleos_ota_state_label(s_snap.state),
                 koleos_ota_state_label(state));
    }
    s_snap.state = state;
    s_snap.active = koleos_ota_state_inhibits_sleep(state);
    atomic_store(&s_state, (int)state);
    atomic_store(&s_active, s_snap.active);
    copy_trunc(s_snap.status, sizeof(s_snap.status),
               status ? status : koleos_ota_state_label(state));
    if (info != NULL) {
        copy_trunc(s_snap.info, sizeof(s_snap.info), info);
    }
}

static void set_status(koleos_ota_state_t state, const char *status, const char *info)
{
    if (s_mux == NULL) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    set_status_locked(state, status, info);
    xSemaphoreGive(s_mux);
}

static void set_time_sync_state(bool syncing, int src_update)
{
    if (s_mux == NULL) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_snap.time_syncing = syncing;
    if (src_update >= 0) {
        s_snap.time_sync_src = (koleos_time_sync_src_t)src_update;
    }
    xSemaphoreGive(s_mux);
}

static void set_progress(uint8_t pct)
{
    if (s_mux == NULL) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_snap.progress = koleos_ota_clamp_progress(pct);
    xSemaphoreGive(s_mux);
}

static void set_wifi_flag(bool on, const char *ip)
{
    if (s_mux == NULL) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_snap.wifi_on = on;
    if (ip != NULL) {
        copy_trunc(s_snap.ip, sizeof(s_snap.ip), ip);
    } else if (!on) {
        s_snap.ip[0] = '\0';
    }
    xSemaphoreGive(s_mux);
}

static bool nvs_init_once(void)
{
    if (s_nvs_ready) {
        return true;
    }
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        if (nvs_flash_erase() != ESP_OK) {
            return false;
        }
        err = nvs_flash_init();
    }
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
        return false;
    }
    s_nvs_ready = true;
    return true;
}

static void apply_source_local(koleos_ota_source_t src)
{
    if (!koleos_ota_source_valid((int)src)) {
        src = KOLEOS_OTA_SRC_AUTO;
    }
    atomic_store(&s_ota_source, (int)src);
    if (s_mux != NULL) {
        xSemaphoreTake(s_mux, portMAX_DELAY);
        s_snap.source = src;
        xSemaphoreGive(s_mux);
    }
}

static void snapshot_config(char *ssid, size_t ssid_len,
                            char *pass, size_t pass_len,
                            char *url, size_t url_len)
{
    if (ssid != NULL && ssid_len > 0) {
        ssid[0] = '\0';
    }
    if (pass != NULL && pass_len > 0) {
        pass[0] = '\0';
    }
    if (url != NULL && url_len > 0) {
        url[0] = '\0';
    }
    if (s_mux != NULL && xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (ssid != NULL && ssid_len > 0) {
            copy_trunc(ssid, ssid_len, s_sta_ssid);
        }
        if (pass != NULL && pass_len > 0) {
            copy_trunc(pass, pass_len, s_sta_pass);
        }
        if (url != NULL && url_len > 0) {
            copy_trunc(url, url_len, s_ota_url);
        }
        xSemaphoreGive(s_mux);
    }
}

static void load_config(void)
{
    char ssid[KOLEOS_OTA_SSID_MAX + 1];
    char pass[KOLEOS_OTA_PASS_MAX];
    char url[KOLEOS_OTA_URL_MAX + 1];
    uint8_t src_val = (uint8_t)KOLEOS_OTA_SRC_AUTO;
    bool have_nvs_src = false;

    copy_trunc(ssid, sizeof(ssid), CONFIG_KOLEOS_OTA_STA_SSID);
    copy_trunc(pass, sizeof(pass), CONFIG_KOLEOS_OTA_STA_PASSWORD);
    copy_trunc(url, sizeof(url), CONFIG_KOLEOS_OTA_URL);

    if (s_nvs_mux != NULL) {
        xSemaphoreTake(s_nvs_mux, portMAX_DELAY);
    }
    nvs_handle_t h;
    if (nvs_open(KOLEOS_OTA_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(ssid);
        if (nvs_get_str(h, "ssid", ssid, &len) != ESP_OK) {
            copy_trunc(ssid, sizeof(ssid), CONFIG_KOLEOS_OTA_STA_SSID);
        }
        len = sizeof(pass);
        if (nvs_get_str(h, "pass", pass, &len) != ESP_OK) {
            copy_trunc(pass, sizeof(pass), CONFIG_KOLEOS_OTA_STA_PASSWORD);
        }
        len = sizeof(url);
        if (nvs_get_str(h, "url", url, &len) != ESP_OK || url[0] == '\0') {
            copy_trunc(url, sizeof(url), CONFIG_KOLEOS_OTA_URL);
        }
        if (nvs_get_u8(h, "src", &src_val) == ESP_OK && koleos_ota_source_valid((int)src_val)) {
            have_nvs_src = true;
        }
        nvs_close(h);
    }

    if (s_mux != NULL && xSemaphoreTake(s_mux, portMAX_DELAY) == pdTRUE) {
        copy_trunc(s_sta_ssid, sizeof(s_sta_ssid), ssid);
        copy_trunc(s_sta_pass, sizeof(s_sta_pass), pass);
        copy_trunc(s_ota_url, sizeof(s_ota_url), url);
        if (!atomic_load(&s_src_dirty)) {
            koleos_ota_source_t next = have_nvs_src ? (koleos_ota_source_t)src_val
                                                    : KOLEOS_OTA_SRC_AUTO;
            s_snap.source = next;
            atomic_store(&s_ota_source, (int)next);
        }
        xSemaphoreGive(s_mux);
    }
    if (s_nvs_mux != NULL) {
        xSemaphoreGive(s_nvs_mux);
    }
}

static bool save_source_nvs(koleos_ota_source_t src)
{
    nvs_handle_t h;
    if (!koleos_ota_source_valid((int)src)) {
        return false;
    }
    if (!nvs_init_once()) {
        return false;
    }
    if (nvs_open(KOLEOS_OTA_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    bool ok = nvs_set_u8(h, "src", (uint8_t)src) == ESP_OK &&
              nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

static void flush_src_if_dirty(void)
{
    if (s_nvs_mux == NULL || s_mux == NULL) {
        return;
    }
    if (xSemaphoreTake(s_nvs_mux, pdMS_TO_TICKS(500)) != pdTRUE) {
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool dirty = atomic_exchange(&s_src_dirty, false);
    koleos_ota_source_t src = s_snap.source;
    xSemaphoreGive(s_mux);
    if (dirty) {
        (void)save_source_nvs(src);
    }
    xSemaphoreGive(s_nvs_mux);
}

static bool save_config(const char *ssid, const char *pass, const char *url,
                        bool has_src, koleos_ota_source_t src)
{
    nvs_handle_t h;
    bool valid_src = has_src && koleos_ota_source_valid((int)src);
    if (s_nvs_mux != NULL) {
        xSemaphoreTake(s_nvs_mux, portMAX_DELAY);
    }
    if (nvs_open(KOLEOS_OTA_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        if (s_nvs_mux != NULL) {
            xSemaphoreGive(s_nvs_mux);
        }
        return false;
    }
    bool ok = nvs_set_str(h, "ssid", ssid ? ssid : "") == ESP_OK &&
              nvs_set_str(h, "pass", pass ? pass : "") == ESP_OK &&
              nvs_set_str(h, "url", url ? url : "") == ESP_OK;
    if (ok && valid_src) {
        ok = nvs_set_u8(h, "src", (uint8_t)src) == ESP_OK;
    }
    if (ok) {
        ok = nvs_commit(h) == ESP_OK;
    }
    nvs_close(h);
    if (ok && s_mux != NULL && xSemaphoreTake(s_mux, portMAX_DELAY) == pdTRUE) {
        copy_trunc(s_sta_ssid, sizeof(s_sta_ssid), ssid);
        copy_trunc(s_sta_pass, sizeof(s_sta_pass), pass);
        copy_trunc(s_ota_url, sizeof(s_ota_url), url);
        if (valid_src) {
            s_snap.source = src;
            atomic_store(&s_ota_source, (int)src);
            atomic_store(&s_src_dirty, false);
        }
        xSemaphoreGive(s_mux);
    }
    if (s_nvs_mux != NULL) {
        xSemaphoreGive(s_nvs_mux);
    }
    return ok;
}

static void reboot_cb(void *arg)
{
    (void)arg;
    esp_restart();
}

static void schedule_reboot(void)
{
    set_status(KOLEOS_OTA_REBOOTING, "REBOOTING", "Rebooting into new firmware");
    set_progress(100);
    if (s_reboot_timer == NULL) {
        const esp_timer_create_args_t args = {
            .callback = reboot_cb,
            .name = "ota_reboot",
        };
        if (esp_timer_create(&args, &s_reboot_timer) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(800));
            esp_restart();
            return;
        }
    }
    (void)esp_timer_start_once(s_reboot_timer, 1200 * 1000);
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (atomic_load(&s_sta_connecting) && !atomic_load(&s_abort)) {
            (void)esp_wifi_connect();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (!atomic_load(&s_sta_connecting) || atomic_load(&s_abort)) {
            return;
        }
        if (atomic_load(&s_sta_retries) < 8 && !atomic_load(&s_abort)) {
            atomic_fetch_add(&s_sta_retries, 1);
            (void)esp_wifi_connect();
        } else if (s_wifi_evt != NULL) {
            xEventGroupSetBits(s_wifi_evt, WIFI_FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        char ip[16] = {0};
        if (event != NULL) {
            snprintf(ip, sizeof(ip), IPSTR, IP2STR(&event->ip_info.ip));
        }
        atomic_store(&s_sta_retries, 0);
        set_wifi_flag(true, ip);
        if (s_wifi_evt != NULL) {
            xEventGroupSetBits(s_wifi_evt, WIFI_GOT_IP_BIT);
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_START) {
        set_wifi_flag(true, "192.168.4.1");
    }
}

static bool net_stack_init(void)
{
    if (!nvs_init_once()) {
        return false;
    }
    if (!s_netif_ready) {
        esp_err_t err = esp_netif_init();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
            return false;
        }
        s_netif_ready = true;
    }
    if (!s_event_ready) {
        esp_err_t err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "event loop failed: %s", esp_err_to_name(err));
            return false;
        }
        s_event_ready = true;
    }
    if (s_ap_netif == NULL) {
        s_ap_netif = esp_netif_create_default_wifi_ap();
        if (s_ap_netif == NULL) {
            ESP_LOGE(TAG, "AP netif create failed");
            return false;
        }
    }
    if (s_sta_netif == NULL) {
        s_sta_netif = esp_netif_create_default_wifi_sta();
        if (s_sta_netif == NULL) {
            ESP_LOGE(TAG, "STA netif create failed");
            return false;
        }
    }
    if (!s_wifi_inited) {
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        if (esp_wifi_init(&cfg) != ESP_OK) {
            ESP_LOGE(TAG, "esp_wifi_init failed");
            return false;
        }
        s_wifi_inited = true;
    }
    if (!s_handlers_ready) {
        if (esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL) != ESP_OK ||
            esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL) != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi event register failed");
            return false;
        }
        s_handlers_ready = true;
    }
    if (s_wifi_evt == NULL) {
        s_wifi_evt = xEventGroupCreate();
        if (s_wifi_evt == NULL) {
            ESP_LOGE(TAG, "Wi-Fi event group create failed");
            return false;
        }
    }
    (void)esp_wifi_set_storage(WIFI_STORAGE_RAM);
    return true;
}

static void http_stop(void)
{
    if (s_httpd != NULL) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
}

static void wifi_stop_serialized(void)
{
    /* Serialize Wi-Fi RF power-down with the LVGL adapter lock so modem power
     * transitions do not overlap active QSPI DMA flushes to the CO5300 panel. */
    bool locked = koleos_board_display_ready() && koleos_board_lock();
    (void)esp_wifi_stop();
    if (locked) {
        koleos_board_unlock();
    }
    atomic_store(&s_wifi_started, false);
}

static void wifi_shutdown(void)
{
    bool was_started = atomic_load(&s_wifi_started);
    atomic_store(&s_sta_connecting, false);
    if (was_started && s_httpd != NULL) {
        (void)esp_wifi_scan_stop();
    }
    /* Wait for any active HTTP handler (including GET /scan) to return before
     * tearing down Wi-Fi so driver calls cannot overlap scan API calls. */
    http_stop();
    bool scan_locked = (s_scan_mux != NULL &&
                        xSemaphoreTake(s_scan_mux, pdMS_TO_TICKS(2000)) == pdTRUE);
    if (s_scan_mux != NULL && !scan_locked) {
        ESP_LOGW(TAG, "Scan mutex timeout during Wi-Fi shutdown");
    }
    if (was_started) {
        (void)esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(50));
        wifi_stop_serialized();
    }
    if (scan_locked) {
        xSemaphoreGive(s_scan_mux);
    }
    if (s_wifi_evt != NULL) {
        xEventGroupClearBits(s_wifi_evt, WIFI_GOT_IP_BIT | WIFI_FAIL_BIT);
    }
    /* Keep the Wi-Fi driver initialized in stopped state. Calling
     * esp_wifi_deinit() while QSPI DMA and Octal PSRAM are active tears down
     * internal MAC/PHY DMA buffers and causes transient bus contention and
     * corrupted AMOLED strips on CO5300. */
    set_wifi_flag(false, NULL);
    if (was_started && s_mux != NULL) {
        xSemaphoreTake(s_mux, portMAX_DELAY);
        s_snap.wifi_stop_seq++;
        xSemaphoreGive(s_mux);
    }
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static void url_decode(char *s)
{
    char *r = s;
    char *w = s;
    if (s == NULL) {
        return;
    }
    while (*r != '\0') {
        if (*r == '+') {
            *w++ = ' ';
            r++;
        } else if (*r == '%' && hex_nibble(r[1]) >= 0 && hex_nibble(r[2]) >= 0) {
            *w++ = (char)((hex_nibble(r[1]) << 4) | hex_nibble(r[2]));
            r += 3;
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

static bool form_get_raw(const char *body, const char *key, char *out, size_t out_len)
{
    size_t key_len;
    const char *p;
    if (body == NULL || key == NULL || out == NULL || out_len == 0) {
        return false;
    }
    out[0] = '\0';
    key_len = strlen(key);
    p = body;
    while (p != NULL && *p != '\0') {
        if (strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
            const char *v = p + key_len + 1;
            size_t n = 0;
            while (v[n] != '\0' && v[n] != '&') {
                if (n + 1 >= out_len) {
                    out[0] = '\0';
                    return false;
                }
                out[n] = v[n];
                n++;
            }
            out[n] = '\0';
            return true;
        }
        p = strchr(p, '&');
        if (p != NULL) {
            p++;
        }
    }
    return false;
}

static bool form_get(const char *body, const char *key, char *out, size_t out_len)
{
    if (!form_get_raw(body, key, out, out_len)) {
        return false;
    }
    url_decode(out);
    return true;
}

static bool content_type_is(httpd_req_t *req, const char *token)
{
    char ctype[96];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", ctype, sizeof(ctype)) != ESP_OK) {
        return false;
    }
    return strstr(ctype, token) != NULL;
}

static bool extract_boundary(httpd_req_t *req, char *out, size_t out_len)
{
    char ctype[128];
    const char *b;
    size_t n = 0;
    if (httpd_req_get_hdr_value_str(req, "Content-Type", ctype, sizeof(ctype)) != ESP_OK) {
        return false;
    }
    b = strstr(ctype, "boundary=");
    if (b == NULL) {
        return false;
    }
    b += 9;
    if (*b == '"') {
        b++;
    }
    while (b[n] != '\0' && b[n] != '"' && b[n] != ';' && b[n] != ' ' && n + 1 < out_len) {
        out[n] = b[n];
        n++;
    }
    out[n] = '\0';
    return n > 0;
}

static bool ota_write_bytes(esp_ota_handle_t handle, const uint8_t *data, size_t len, int *written)
{
    if (len == 0) {
        return true;
    }
    if (data == NULL || written == NULL) {
        return false;
    }
    if (esp_ota_write(handle, data, len) != ESP_OK) {
        return false;
    }
    *written += (int)len;
    return true;
}

static esp_err_t ota_write_stream(httpd_req_t *req, bool multipart, const char *boundary)
{
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    esp_ota_handle_t handle = 0;
    int remaining = req->content_len;
    int received_total = 0;
    int written = 0;
    bool headers_done = !multipart;
    int hdr_match = 0;
    char bound_mark[80];
    size_t mark_len = 0;
    uint8_t hold[96];
    size_t hold_len = 0;
    bool ota_started = false;
    bool body_done = false;
    esp_err_t err = ESP_OK;
    static const char HDR_END[] = "\r\n\r\n";
    uint8_t *chunk = NULL;
    uint8_t *work = NULL;

    if (part == NULL) {
        atomic_store(&s_flashing, false);
        set_status(KOLEOS_OTA_ERROR, "ERROR", "No OTA partition");
        return ESP_FAIL;
    }
    if (multipart) {
        snprintf(bound_mark, sizeof(bound_mark), "\r\n--%s", boundary);
        mark_len = strlen(bound_mark);
        if (mark_len == 0 || mark_len >= sizeof(hold)) {
            atomic_store(&s_flashing, false);
            return ESP_FAIL;
        }
    }

    chunk = (uint8_t *)malloc(KOLEOS_OTA_CHUNK);
    work = multipart ? (uint8_t *)malloc(KOLEOS_OTA_CHUNK + 96) : NULL;
    if (chunk == NULL || (multipart && work == NULL)) {
        free(chunk);
        free(work);
        atomic_store(&s_flashing, false);
        set_status(KOLEOS_OTA_ERROR, "ERROR", "Out of memory");
        return ESP_ERR_NO_MEM;
    }

    set_status(KOLEOS_OTA_FLASHING, "FLASHING", "Writing firmware");
    set_progress(0);

    err = esp_ota_begin(part, OTA_SIZE_UNKNOWN, &handle);
    if (err != ESP_OK) {
        free(chunk);
        free(work);
        atomic_store(&s_flashing, false);
        set_status(KOLEOS_OTA_ERROR, "ERROR", "OTA begin failed");
        return err;
    }
    ota_started = true;

    while (remaining > 0 && !atomic_load(&s_abort) && !body_done) {
        int want = remaining > KOLEOS_OTA_CHUNK ? KOLEOS_OTA_CHUNK : remaining;
        int got = httpd_req_recv(req, (char *)chunk, want);
        if (got == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (got <= 0) {
            err = ESP_FAIL;
            break;
        }
        remaining -= got;
        received_total += got;

        size_t idx = 0;
        if (!headers_done) {
            while (idx < (size_t)got) {
                char c = (char)chunk[idx++];
                if (c == HDR_END[hdr_match]) {
                    hdr_match++;
                    if (hdr_match == 4) {
                        headers_done = true;
                        break;
                    }
                } else {
                    hdr_match = (c == HDR_END[0]) ? 1 : 0;
                }
            }
            if (!headers_done) {
                continue;
            }
        }

        if (!multipart) {
            if (!ota_write_bytes(handle, chunk + idx, (size_t)got - idx, &written)) {
                err = ESP_FAIL;
                break;
            }
        } else {
            size_t work_len = 0;
            if (hold_len > 0) {
                memcpy(work, hold, hold_len);
                work_len = hold_len;
                hold_len = 0;
            }
            memcpy(work + work_len, chunk + idx, (size_t)got - idx);
            work_len += (size_t)got - idx;

            size_t search_lim = work_len;
            size_t found_at = work_len;
            if (work_len >= mark_len) {
                for (size_t i = 0; i + mark_len <= work_len; ++i) {
                    if (memcmp(work + i, bound_mark, mark_len) == 0) {
                        found_at = i;
                        body_done = true;
                        break;
                    }
                }
            }
            if (!body_done && work_len > mark_len) {
                size_t flush = work_len - mark_len;
                if (!ota_write_bytes(handle, work, flush, &written)) {
                    err = ESP_FAIL;
                    break;
                }
                memcpy(hold, work + flush, mark_len);
                hold_len = mark_len;
            } else if (!body_done) {
                memcpy(hold, work, work_len);
                hold_len = work_len;
            } else if (found_at > 0) {
                if (!ota_write_bytes(handle, work, found_at, &written)) {
                    err = ESP_FAIL;
                    break;
                }
            }
            (void)search_lim;
        }

        if (req->content_len > 0) {
            set_progress(koleos_ota_progress_pct(received_total, req->content_len));
        }
    }

    if (multipart && err == ESP_OK && !body_done && hold_len > 0 && !atomic_load(&s_abort)) {
        size_t keep = hold_len;
        for (size_t i = 0; i + mark_len <= hold_len; ++i) {
            if (memcmp(hold + i, bound_mark, mark_len) == 0) {
                keep = i;
                break;
            }
        }
        if (!ota_write_bytes(handle, hold, keep, &written)) {
            err = ESP_FAIL;
        }
    }

    free(chunk);
    free(work);

    if (err != ESP_OK || atomic_load(&s_abort) || written < 256) {
        if (ota_started) {
            (void)esp_ota_abort(handle);
        }
        atomic_store(&s_flashing, false);
        set_status(KOLEOS_OTA_AP_READY, "AP READY", "Upload aborted");
        return ESP_FAIL;
    }

    err = esp_ota_end(handle);
    ota_started = false;
    if (err != ESP_OK) {
        atomic_store(&s_flashing, false);
        set_status(KOLEOS_OTA_ERROR, "ERROR", "OTA image invalid");
        return err;
    }
    err = esp_ota_set_boot_partition(part);
    atomic_store(&s_flashing, false);
    if (err != ESP_OK) {
        set_status(KOLEOS_OTA_ERROR, "ERROR", "Set boot partition failed");
        return err;
    }
    set_progress(100);
    set_status(KOLEOS_OTA_DONE, "DONE", "Rebooting");
    return ESP_OK;
}

static esp_err_t root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static bool recv_full_body(httpd_req_t *req, char *buf, size_t total)
{
    size_t offset = 0;
    int timeouts = 0;

    while (offset < total) {
        int got = httpd_req_recv(req, buf + offset, total - offset);
        if (got == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts >= 4) {
                return false;
            }
            continue;
        }
        if (got <= 0) {
            return false;
        }
        offset += (size_t)got;
        timeouts = 0;
    }
    buf[total] = '\0';
    return true;
}

static void *ota_psram_calloc(size_t size)
{
    void *p = heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = calloc(1, size);
    }
    return p;
}

typedef struct {
    koleos_ota_snapshot_t snap;
    char rtc[24];
    char ssid[KOLEOS_OTA_SSID_MAX + 1];
    char url[KOLEOS_OTA_URL_MAX + 1];
    char esc_ssid[KOLEOS_OTA_SSID_MAX * 6 + 1];
    char esc_url[KOLEOS_OTA_URL_MAX * 6 + 1];
    char json[2048];
} ota_status_buf_t;

static esp_err_t status_get(httpd_req_t *req)
{
    ota_status_buf_t *b = (ota_status_buf_t *)ota_psram_calloc(sizeof(*b));
    int n;
    esp_err_t err;

    if (b == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_ERR_NO_MEM;
    }

    koleos_ota_snapshot(&b->snap);
    snapshot_config(b->ssid, sizeof(b->ssid), NULL, 0, b->url, sizeof(b->url));
    if (!koleos_board_get_datetime_str(b->rtc, sizeof(b->rtc))) {
        b->rtc[0] = '\0';
    }
    if (!koleos_ota_json_escape(b->ssid, b->esc_ssid, sizeof(b->esc_ssid)) ||
        !koleos_ota_json_escape(b->url, b->esc_url, sizeof(b->esc_url))) {
        free(b);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Encode failed");
        return ESP_FAIL;
    }
    n = snprintf(b->json, sizeof(b->json),
                 "{\"state\":\"%s\",\"version\":\"%s\",\"slot\":\"%s\",\"progress\":%u,"
                 "\"sta_ssid\":\"%s\",\"url\":\"%s\",\"src\":%d,\"src_label\":\"%s\",\"rtc\":\"%s\"}",
                 koleos_ota_state_label(b->snap.state), b->snap.version, b->snap.slot,
                 (unsigned)b->snap.progress, b->esc_ssid, b->esc_url,
                 (int)b->snap.source, koleos_ota_source_label(b->snap.source), b->rtc);
    if (n < 0 || n >= (int)sizeof(b->json)) {
        free(b);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Encode failed");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    err = httpd_resp_send(req, b->json, HTTPD_RESP_USE_STRLEN);
    free(b);
    return err;
}

static esp_err_t time_post(httpd_req_t *req)
{
    char body[256];
    char year_s[16], month_s[8], day_s[8], hour_s[8], min_s[8], sec_s[8], dotw_s[8];
    koleos_ota_datetime_t dt;
    char resp[80];

    if (req->content_len <= 0 || req->content_len >= (int)sizeof(body)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad time body");
        return ESP_FAIL;
    }
    if (!recv_full_body(req, body, (size_t)req->content_len)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Recv failed");
        return ESP_FAIL;
    }
    year_s[0] = month_s[0] = day_s[0] = hour_s[0] = min_s[0] = sec_s[0] = dotw_s[0] = '\0';
    (void)form_get(body, "year", year_s, sizeof(year_s));
    (void)form_get(body, "month", month_s, sizeof(month_s));
    (void)form_get(body, "day", day_s, sizeof(day_s));
    (void)form_get(body, "hour", hour_s, sizeof(hour_s));
    (void)form_get(body, "min", min_s, sizeof(min_s));
    (void)form_get(body, "sec", sec_s, sizeof(sec_s));
    (void)form_get(body, "dotw", dotw_s, sizeof(dotw_s));

    if (!koleos_ota_parse_time_fields(year_s, month_s, day_s, hour_s, min_s, sec_s, dotw_s, &dt)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid datetime");
        return ESP_FAIL;
    }
    if (!koleos_board_set_datetime(dt.year, dt.month, dt.day, dt.hour, dt.min, dt.sec, dt.dotw)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "RTC unavailable");
        return ESP_FAIL;
    }
    set_time_sync_state(false, (int)KOLEOS_TIME_SRC_AP);
    snprintf(resp, sizeof(resp), "SYNCED %04d-%02d-%02d %02d:%02d",
             dt.year, dt.month, dt.day, dt.hour, dt.min);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
}

typedef struct {
    char body[1024];
    char ssid[KOLEOS_OTA_SSID_MAX + 1];
    char pass[KOLEOS_OTA_PASS_MAX];
    char url[KOLEOS_OTA_URL_MAX + 1];
    char src_buf[8];
} ota_config_buf_t;

static esp_err_t config_post(httpd_req_t *req)
{
    bool has_src = false;
    koleos_ota_source_t src = KOLEOS_OTA_SRC_AUTO;
    if (req->content_len <= 0 || req->content_len >= 1024) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad config");
        return ESP_FAIL;
    }
    ota_config_buf_t *b = (ota_config_buf_t *)ota_psram_calloc(sizeof(*b));
    if (b == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_ERR_NO_MEM;
    }
    if (!recv_full_body(req, b->body, (size_t)req->content_len)) {
        free(b);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Recv failed");
        return ESP_FAIL;
    }
    (void)form_get(b->body, "ssid", b->ssid, sizeof(b->ssid));
    (void)form_get(b->body, "pass", b->pass, sizeof(b->pass));
    (void)form_get(b->body, "url", b->url, sizeof(b->url));
    if (form_get(b->body, "src", b->src_buf, sizeof(b->src_buf)) && b->src_buf[0] != '\0') {
        char *end = NULL;
        long parsed = strtol(b->src_buf, &end, 10);
        if (end != b->src_buf && *end == '\0' && koleos_ota_source_valid((int)parsed)) {
            has_src = true;
            src = (koleos_ota_source_t)parsed;
        }
    }
    if ((b->ssid[0] != '\0' && !koleos_ota_ssid_valid(b->ssid)) ||
        !koleos_ota_sta_password_valid(b->pass) ||
        (b->url[0] != '\0' && !koleos_ota_url_valid(b->url))) {
        free(b);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid config");
        return ESP_FAIL;
    }
    bool saved = save_config(b->ssid, b->pass, b->url, has_src, src);
    free(b);
    if (!saved) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "NVS save failed");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "SAVED", HTTPD_RESP_USE_STRLEN);
}

static void copy_scan_ssid(char *dst, const uint8_t *ssid)
{
    size_t n = 0;
    if (dst == NULL) {
        return;
    }
    dst[0] = '\0';
    if (ssid == NULL) {
        return;
    }
    while (n < KOLEOS_OTA_SSID_MAX && ssid[n] != 0) {
        dst[n] = (char)ssid[n];
        n++;
    }
    dst[n] = '\0';
}

static esp_err_t scan_busy(httpd_req_t *req)
{
    httpd_resp_set_status(req, "409 Conflict");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, "{\"error\":\"busy\"}", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t scan_fail(httpd_req_t *req)
{
    httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, "{\"error\":\"scan failed\"}", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t scan_get(httpd_req_t *req)
{
    wifi_scan_config_t scan_cfg;
    uint16_t ap_num = 0;
    uint16_t want = KOLEOS_OTA_SCAN_READ_MAX;
    size_t kept;
    esp_err_t err;

    if (atomic_load(&s_flashing)) {
        return scan_busy(req);
    }
    if (s_scan_mux == NULL ||
        xSemaphoreTake(s_scan_mux, pdMS_TO_TICKS(2000)) != pdTRUE) {
        return scan_busy(req);
    }
    if (atomic_load(&s_abort) || atomic_load(&s_flashing) || !atomic_load(&s_wifi_started)) {
        xSemaphoreGive(s_scan_mux);
        return atomic_load(&s_flashing) ? scan_busy(req) : scan_fail(req);
    }

    wifi_ap_record_t *scan_records = (wifi_ap_record_t *)ota_psram_calloc(
        (size_t)KOLEOS_OTA_SCAN_READ_MAX * sizeof(wifi_ap_record_t));
    koleos_ota_scan_ap_t *scan_aps = (koleos_ota_scan_ap_t *)ota_psram_calloc(
        (size_t)KOLEOS_OTA_SCAN_READ_MAX * sizeof(koleos_ota_scan_ap_t));
    char *scan_json = (char *)ota_psram_calloc(KOLEOS_OTA_SCAN_JSON_MAX);
    if (scan_records == NULL || scan_aps == NULL || scan_json == NULL) {
        free(scan_records);
        free(scan_aps);
        free(scan_json);
        xSemaphoreGive(s_scan_mux);
        return scan_fail(req);
    }

    memset(&scan_cfg, 0, sizeof(scan_cfg));
    scan_cfg.show_hidden = false;
    err = esp_wifi_scan_start(&scan_cfg, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi scan failed: %s", esp_err_to_name(err));
        free(scan_records);
        free(scan_aps);
        free(scan_json);
        xSemaphoreGive(s_scan_mux);
        return scan_fail(req);
    }
    if (esp_wifi_scan_get_ap_num(&ap_num) != ESP_OK) {
        (void)esp_wifi_clear_ap_list();
        free(scan_records);
        free(scan_aps);
        free(scan_json);
        xSemaphoreGive(s_scan_mux);
        return scan_fail(req);
    }
    if (want > ap_num) {
        want = ap_num;
    }
    if (want == 0) {
        (void)esp_wifi_clear_ap_list();
    } else if (esp_wifi_scan_get_ap_records(&want, scan_records) != ESP_OK) {
        (void)esp_wifi_clear_ap_list();
        free(scan_records);
        free(scan_aps);
        free(scan_json);
        xSemaphoreGive(s_scan_mux);
        return scan_fail(req);
    }

    for (uint16_t i = 0; i < want; ++i) {
        copy_scan_ssid(scan_aps[i].ssid, scan_records[i].ssid);
        scan_aps[i].rssi = scan_records[i].rssi;
        scan_aps[i].auth = scan_records[i].authmode != WIFI_AUTH_OPEN;
    }
    kept = koleos_ota_scan_normalize(scan_aps, want, KOLEOS_OTA_SCAN_KEEP_MAX);
    if (!koleos_ota_scan_json(scan_aps, kept, scan_json, KOLEOS_OTA_SCAN_JSON_MAX)) {
        free(scan_records);
        free(scan_aps);
        free(scan_json);
        xSemaphoreGive(s_scan_mux);
        return scan_fail(req);
    }

    httpd_resp_set_type(req, "application/json");
    err = httpd_resp_send(req, scan_json, HTTPD_RESP_USE_STRLEN);
    free(scan_records);
    free(scan_aps);
    free(scan_json);
    xSemaphoreGive(s_scan_mux);
    return err;
}

static esp_err_t ota_post(httpd_req_t *req)
{
    bool multipart = content_type_is(req, "multipart/form-data");
    char boundary[72] = {0};
    esp_err_t err;

    if (atomic_exchange(&s_flashing, true)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Flash busy");
        return ESP_FAIL;
    }
    if (req->content_len <= 0) {
        atomic_store(&s_flashing, false);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Empty body");
        return ESP_FAIL;
    }
    if (multipart && !extract_boundary(req, boundary, sizeof(boundary))) {
        atomic_store(&s_flashing, false);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing boundary");
        return ESP_FAIL;
    }

    err = ota_write_stream(req, multipart, boundary);
    atomic_store(&s_flashing, false);
    if (err != ESP_OK) {
        if (atomic_exchange(&s_stop_pending, false)) {
            post_req(KOLEOS_OTA_REQ_STOP);
        }
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA failed");
        return ESP_FAIL;
    }
    atomic_store(&s_stop_pending, false);
    atomic_store(&s_abort, false);
    httpd_resp_set_type(req, "text/plain");
    err = httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
    schedule_reboot();
    return err;
}

static esp_err_t sd_send_status_err(httpd_req_t *req, koleos_sd_status_t st)
{
    switch (st) {
    case KOLEOS_SD_ERR_BAD_NAME:
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid filename");
    case KOLEOS_SD_ERR_NOT_FOUND:
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "File not found");
    case KOLEOS_SD_ERR_BUSY:
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "SD busy", HTTPD_RESP_USE_STRLEN);
    case KOLEOS_SD_ERR_NO_CARD:
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "No SD card", HTTPD_RESP_USE_STRLEN);
    case KOLEOS_SD_ERR_IO:
    default:
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "SD I/O error");
    }
}

static esp_err_t sd_list_get(httpd_req_t *req)
{
    if (atomic_load(&s_flashing) || atomic_load(&s_abort)) {
        return scan_busy(req);
    }

    koleos_sd_file_info_t *raw = (koleos_sd_file_info_t *)ota_psram_calloc(
        (size_t)KOLEOS_OTA_SD_LIST_MAX * sizeof(koleos_sd_file_info_t));
    koleos_ota_sd_file_t *items = (koleos_ota_sd_file_t *)ota_psram_calloc(
        (size_t)KOLEOS_OTA_SD_LIST_MAX * sizeof(koleos_ota_sd_file_t));
    char *json = (char *)ota_psram_calloc(KOLEOS_OTA_SD_JSON_MAX);
    if (raw == NULL || items == NULL || json == NULL) {
        free(raw);
        free(items);
        free(json);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_ERR_NO_MEM;
    }

    size_t count = 0;
    koleos_sd_status_t st = koleos_board_list_sd_files(raw, KOLEOS_OTA_SD_LIST_MAX, &count);
    esp_err_t err;
    if (st == KOLEOS_SD_ERR_BUSY) {
        free(raw);
        free(items);
        free(json);
        return scan_busy(req);
    }
    if (st == KOLEOS_SD_ERR_NO_CARD) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
        err = httpd_resp_send(req, "{\"ok\":false,\"files\":[]}", HTTPD_RESP_USE_STRLEN);
        free(raw);
        free(items);
        free(json);
        return err;
    }
    if (st != KOLEOS_SD_OK) {
        free(raw);
        free(items);
        free(json);
        return sd_send_status_err(req, st);
    }

    size_t kept = 0;
    for (size_t i = 0; i < count && kept < KOLEOS_OTA_SD_LIST_MAX; ++i) {
        if (!koleos_ota_sd_name_valid(raw[i].name)) {
            continue;
        }
        copy_trunc(items[kept].name, sizeof(items[kept].name), raw[i].name);
        items[kept].size = raw[i].size;
        kept++;
    }
    koleos_ota_sd_sort_desc(items, kept);

    if (!koleos_ota_sd_list_json(items, kept, true, json, KOLEOS_OTA_SD_JSON_MAX)) {
        free(raw);
        free(items);
        free(json);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Encode failed");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    err = httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(raw);
    free(items);
    free(json);
    return err;
}

typedef struct {
    httpd_req_t *req;
    const char *name;
    char disp[KOLEOS_OTA_SD_NAME_MAX + 40];
    char size_str[24];
    bool started;
} sd_dl_ctx_t;

static bool sd_dl_begin(uint32_t file_size, void *arg)
{
    sd_dl_ctx_t *ctx = (sd_dl_ctx_t *)arg;
    int n = snprintf(ctx->disp, sizeof(ctx->disp), "attachment; filename=\"%s\"", ctx->name);
    if (n <= 0 || (size_t)n >= sizeof(ctx->disp)) {
        return false;
    }
    snprintf(ctx->size_str, sizeof(ctx->size_str), "%lu", (unsigned long)file_size);
    httpd_resp_set_type(ctx->req, koleos_ota_sd_content_type(ctx->name));
    httpd_resp_set_hdr(ctx->req, "Content-Disposition", ctx->disp);
    httpd_resp_set_hdr(ctx->req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(ctx->req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(ctx->req, "X-File-Size", ctx->size_str);
    ctx->started = true;
    return true;
}

static bool sd_dl_send(const uint8_t *buf, size_t len, void *arg)
{
    sd_dl_ctx_t *ctx = (sd_dl_ctx_t *)arg;
    if (atomic_load(&s_abort) || atomic_load(&s_flashing)) {
        return false;
    }
    return httpd_resp_send_chunk(ctx->req, (const char *)buf, (ssize_t)len) == ESP_OK;
}

static esp_err_t sd_download_get(httpd_req_t *req)
{
    if (atomic_load(&s_flashing) || atomic_load(&s_abort)) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Busy", HTTPD_RESP_USE_STRLEN);
    }

    size_t qlen = httpd_req_get_url_query_len(req);
    if (qlen == 0 || qlen >= 256u) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad query");
        return ESP_FAIL;
    }
    char query[256];
    char raw_name[256];
    char name[KOLEOS_OTA_SD_NAME_MAX + 1];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "name", raw_name, sizeof(raw_name)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing filename");
        return ESP_FAIL;
    }
    if (!koleos_ota_url_decode_strict(raw_name, name, sizeof(name)) ||
        !koleos_ota_sd_name_valid(name)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid filename");
        return ESP_FAIL;
    }

    sd_dl_ctx_t ctx = {
        .req = req,
        .name = name,
        .started = false,
    };
    koleos_sd_status_t st = koleos_board_stream_sd_file(name, sd_dl_begin, sd_dl_send, &ctx);
    if (st != KOLEOS_SD_OK) {
        if (!ctx.started) {
            return sd_send_status_err(req, st);
        }
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t sd_delete_post(httpd_req_t *req)
{
    if (atomic_load(&s_flashing) || atomic_load(&s_abort)) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Busy", HTTPD_RESP_USE_STRLEN);
    }
    char body[256];
    char raw_name[256];
    char name[KOLEOS_OTA_SD_NAME_MAX + 1];
    if (req->content_len <= 0 || req->content_len >= (int)sizeof(body)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad request");
        return ESP_FAIL;
    }
    if (!recv_full_body(req, body, (size_t)req->content_len)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Recv failed");
        return ESP_FAIL;
    }
    if (!form_get_raw(body, "name", raw_name, sizeof(raw_name)) ||
        !koleos_ota_url_decode_strict(raw_name, name, sizeof(name)) ||
        !koleos_ota_sd_name_valid(name)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid filename");
        return ESP_FAIL;
    }
    koleos_sd_status_t st = koleos_board_delete_sd_file(name);
    if (st != KOLEOS_SD_OK) {
        return sd_send_status_err(req, st);
    }
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    return httpd_resp_send(req, "DELETED", HTTPD_RESP_USE_STRLEN);
}

static const char *ble_state_str(koleos_ble_remote_state_t st)
{
    switch (st) {
    case KOLEOS_BLE_REM_PAIRING:
        return "PAIRING";
    case KOLEOS_BLE_REM_SEARCHING:
        return "SEARCHING";
    case KOLEOS_BLE_REM_CONNECTING:
        return "CONNECTING";
    case KOLEOS_BLE_REM_READY:
        return "READY";
    case KOLEOS_BLE_REM_UNPAIRED:
    default:
        return "UNPAIRED";
    }
}

static esp_err_t ble_log_get(httpd_req_t *req)
{
    const size_t cap = 4480u;
    char *buf = (char *)ota_psram_calloc(cap);
    if (buf == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
        return ESP_FAIL;
    }
    koleos_ble_remote_info_t info;
    koleos_ble_get_remote_info(&info);
    int hdr = snprintf(buf, cap,
                       "STATE: %s | BOND: %s | PEER: %s | RSSI: %d dBm | PHONE: %s\n---\n",
                       ble_state_str(info.state),
                       info.has_bond ? "yes" : "no",
                       info.peer_name[0] ? info.peer_name : "--",
                       (int)info.last_rssi,
                       koleos_ble_is_connected() ? "yes" : "no");
    if (hdr < 0) {
        hdr = 0;
    }
    size_t off = ((size_t)hdr < cap - 1u) ? (size_t)hdr : (cap - 1u);
    koleos_ble_get_log(buf + off, cap - off);
    if (buf[off] == '\0') {
        snprintf(buf + off, cap - off, "(no BLE log entries yet)\n");
    }
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    esp_err_t err = httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    free(buf);
    return err;
}

static esp_err_t ble_pair_post(httpd_req_t *req)
{
    koleos_ble_start_pair(60000u);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ble_unpair_post(httpd_req_t *req)
{
    koleos_ble_clear_bond();
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ble_log_clear_post(httpd_req_t *req)
{
    koleos_ble_clear_log();
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ble_dial_get(httpd_req_t *req)
{
    uint16_t cpr = 0u;
    uint16_t deg = 15u;
    int32_t step;
    char resp[96];

    koleos_ble_get_dial_cfg(&cpr, &deg);
    step = koleos_remote_calc_dial_step(cpr, deg, 65534);
    snprintf(resp, sizeof(resp), "{\"cpr\":%u,\"deg\":%u,\"step\":%ld}",
             (unsigned)cpr, (unsigned)deg, (long)step);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ble_dial_post(httpd_req_t *req)
{
    char body[128];
    char cpr_s[16];
    char deg_s[16];
    char *endp = NULL;
    long cpr_l = 0;
    long deg_l = 0;
    uint16_t cpr = 0u;
    uint16_t deg = 15u;
    int32_t step;
    char resp[112];

    if (req->content_len <= 0 || req->content_len >= (int)sizeof(body)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad dial body");
        return ESP_FAIL;
    }
    if (!recv_full_body(req, body, (size_t)req->content_len)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Recv failed");
        return ESP_FAIL;
    }
    cpr_s[0] = deg_s[0] = '\0';
    if (!form_get(body, "cpr", cpr_s, sizeof(cpr_s)) ||
        !form_get(body, "deg", deg_s, sizeof(deg_s))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing cpr or deg");
        return ESP_FAIL;
    }
    cpr_l = strtol(cpr_s, &endp, 10);
    if (endp == cpr_s || *endp != '\0' || (cpr_l != 0 && (cpr_l < 12 || cpr_l > 36000))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid cpr");
        return ESP_FAIL;
    }
    deg_l = strtol(deg_s, &endp, 10);
    if (endp == deg_s || *endp != '\0' || deg_l < 1 || deg_l > 180) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid deg");
        return ESP_FAIL;
    }
    koleos_ble_set_dial_cfg((uint16_t)cpr_l, (uint16_t)deg_l);
    koleos_ble_get_dial_cfg(&cpr, &deg);
    step = koleos_remote_calc_dial_step(cpr, deg, 65534);
    snprintf(resp, sizeof(resp), "{\"ok\":true,\"cpr\":%u,\"deg\":%u,\"step\":%ld}",
             (unsigned)cpr, (unsigned)deg, (long)step);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
}

static bool http_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = root_get};
    httpd_uri_t status = {.uri = "/status", .method = HTTP_GET, .handler = status_get};
    httpd_uri_t scan = {.uri = "/scan", .method = HTTP_GET, .handler = scan_get};
    httpd_uri_t ota = {.uri = "/ota", .method = HTTP_POST, .handler = ota_post};
    httpd_uri_t config = {.uri = "/config", .method = HTTP_POST, .handler = config_post};
    httpd_uri_t time_uri = {.uri = "/time", .method = HTTP_POST, .handler = time_post};
    httpd_uri_t sd_list = {.uri = "/sd/list", .method = HTTP_GET, .handler = sd_list_get};
    httpd_uri_t sd_dl = {.uri = "/sd/download", .method = HTTP_GET, .handler = sd_download_get};
    httpd_uri_t sd_del = {.uri = "/sd/delete", .method = HTTP_POST, .handler = sd_delete_post};
    httpd_uri_t ble_log = {.uri = "/ble/log", .method = HTTP_GET, .handler = ble_log_get};
    httpd_uri_t ble_pair = {.uri = "/ble/pair", .method = HTTP_POST, .handler = ble_pair_post};
    httpd_uri_t ble_unpair = {.uri = "/ble/unpair", .method = HTTP_POST, .handler = ble_unpair_post};
    httpd_uri_t ble_clear = {.uri = "/ble/log/clear", .method = HTTP_POST, .handler = ble_log_clear_post};
    httpd_uri_t ble_dial_r = {.uri = "/ble/dial", .method = HTTP_GET, .handler = ble_dial_get};
    httpd_uri_t ble_dial_w = {.uri = "/ble/dial", .method = HTTP_POST, .handler = ble_dial_post};

    cfg.server_port = 80;
    cfg.stack_size = 8192;
    cfg.recv_wait_timeout = 30;
    cfg.send_wait_timeout = 30;
    cfg.lru_purge_enable = true;
    cfg.max_uri_handlers = 20;

    if (s_httpd != NULL) {
        return true;
    }
    if (httpd_start(&s_httpd, &cfg) != ESP_OK) {
        s_httpd = NULL;
        ESP_LOGE(TAG, "HTTP server start failed");
        return false;
    }
    if (httpd_register_uri_handler(s_httpd, &root) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &status) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &scan) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &ota) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &config) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &time_uri) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &sd_list) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &sd_dl) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &sd_del) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &ble_log) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &ble_pair) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &ble_unpair) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &ble_clear) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &ble_dial_r) != ESP_OK ||
        httpd_register_uri_handler(s_httpd, &ble_dial_w) != ESP_OK) {
        http_stop();
        return false;
    }
    return true;
}

static bool start_softap(void)
{
    wifi_config_t cfg;
    const char *ssid = CONFIG_KOLEOS_OTA_AP_SSID;
    const char *pass = CONFIG_KOLEOS_OTA_AP_PASSWORD;
    bool wpa2 = koleos_ota_ap_password_wpa2(pass);

    memset(&cfg, 0, sizeof(cfg));
    copy_trunc((char *)cfg.ap.ssid, sizeof(cfg.ap.ssid), ssid);
    cfg.ap.ssid_len = (uint8_t)strlen((char *)cfg.ap.ssid);
    copy_trunc((char *)cfg.ap.password, sizeof(cfg.ap.password), wpa2 ? pass : "");
    cfg.ap.max_connection = 2;
    cfg.ap.authmode = wpa2 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg.ap.channel = 1;

    if (!net_stack_init()) {
        return false;
    }
    atomic_store(&s_sta_connecting, false);
    if (atomic_load(&s_wifi_started)) {
        wifi_stop_serialized();
    }
    if (atomic_load(&s_abort)) {
        return false;
    }
    bool locked = koleos_board_display_ready() && koleos_board_lock();
    esp_err_t ap_err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (ap_err == ESP_OK) {
        ap_err = esp_wifi_set_config(WIFI_IF_AP, &cfg);
    }
    if (ap_err == ESP_OK) {
        ap_err = esp_wifi_start();
    }
    if (locked) {
        koleos_board_unlock();
    }
    if (ap_err != ESP_OK) {
        ESP_LOGE(TAG, "SoftAP start failed");
        return false;
    }
    atomic_store(&s_wifi_started, true);
    if (atomic_load(&s_abort)) {
        return false;
    }
    if (s_mux != NULL) {
        xSemaphoreTake(s_mux, portMAX_DELAY);
        copy_trunc(s_snap.ssid, sizeof(s_snap.ssid), ssid);
        copy_trunc(s_snap.ip, sizeof(s_snap.ip), "192.168.4.1");
        xSemaphoreGive(s_mux);
    }
    set_wifi_flag(true, "192.168.4.1");
    return http_start();
}

static void sntp_sync_cb(struct timeval *tv)
{
    (void)tv;
    atomic_store(&s_sntp_synced, true);
}

static bool sntp_sync_single(const char *server, uint32_t timeout_ms)
{
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(server);
    cfg.sync_cb = sntp_sync_cb;
    atomic_store(&s_sntp_synced, false);
    if (esp_netif_sntp_init(&cfg) != ESP_OK) {
        return false;
    }
    uint32_t elapsed = 0;
    bool ok = false;
    while (elapsed < timeout_ms && !atomic_load(&s_abort)) {
        uint32_t step = timeout_ms - elapsed;
        if (step > 250u) {
            step = 250u;
        }
        if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(step)) == ESP_OK ||
            atomic_load(&s_sntp_synced)) {
            ok = true;
            break;
        }
        elapsed += step;
    }
    esp_netif_sntp_deinit();
    return ok;
}

static bool sntp_sync_to_rtc(uint32_t timeout_ms)
{
    time_t now = 0;
    struct tm tm_info = {0};

    setenv("TZ", "CST-8", 1);
    tzset();

    uint32_t half = timeout_ms / 2u;
    if (half < 1000u) {
        half = timeout_ms;
    }
    bool synced = sntp_sync_single("ntp.aliyun.com", half);
    if (!synced && !atomic_load(&s_abort)) {
        uint32_t rem = (timeout_ms > half) ? (timeout_ms - half) : timeout_ms;
        synced = sntp_sync_single("pool.ntp.org", rem);
    }
    if (!synced) {
        return false;
    }
    time(&now);
    localtime_r(&now, &tm_info);
    if (!koleos_board_set_datetime(
            tm_info.tm_year + 1900,
            tm_info.tm_mon + 1,
            tm_info.tm_mday,
            tm_info.tm_hour,
            tm_info.tm_min,
            tm_info.tm_sec,
            tm_info.tm_wday)) {
        return false;
    }
    set_time_sync_state(false, (int)KOLEOS_TIME_SRC_NTP);
    return true;
}

static bool start_sta_ex(uint32_t timeout_ms, bool set_err_status)
{
    wifi_config_t cfg;
    char ssid[KOLEOS_OTA_SSID_MAX + 1];
    char pass[KOLEOS_OTA_PASS_MAX];
    EventBits_t bits;

    flush_src_if_dirty();
    load_config();
    snapshot_config(ssid, sizeof(ssid), pass, sizeof(pass), NULL, 0);
    if (!koleos_ota_ssid_valid(ssid)) {
        if (set_err_status) {
            set_status(KOLEOS_OTA_ERROR, "ERROR", "SET WIFI IN AP");
        }
        return false;
    }
    if (!koleos_ota_sta_password_valid(pass)) {
        if (set_err_status) {
            set_status(KOLEOS_OTA_ERROR, "ERROR", "Bad station password");
        }
        return false;
    }
    if (!net_stack_init()) {
        return false;
    }

    memset(&cfg, 0, sizeof(cfg));
    copy_trunc((char *)cfg.sta.ssid, sizeof(cfg.sta.ssid), ssid);
    copy_trunc((char *)cfg.sta.password, sizeof(cfg.sta.password), pass);
    cfg.sta.threshold.authmode = (pass[0] == '\0') ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;

    if (atomic_load(&s_wifi_started)) {
        wifi_stop_serialized();
    }
    atomic_store(&s_sta_retries, 0);
    atomic_store(&s_sta_connecting, true);
    if (s_wifi_evt != NULL) {
        xEventGroupClearBits(s_wifi_evt, WIFI_GOT_IP_BIT | WIFI_FAIL_BIT);
    }
    if (atomic_load(&s_abort)) {
        atomic_store(&s_sta_connecting, false);
        set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
        return false;
    }
    bool locked = koleos_board_display_ready() && koleos_board_lock();
    esp_err_t sta_err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (sta_err == ESP_OK) {
        sta_err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    }
    if (sta_err == ESP_OK) {
        sta_err = esp_wifi_start();
    }
    if (sta_err == ESP_OK) {
        (void)esp_wifi_set_ps(WIFI_PS_NONE);
    }
    if (locked) {
        koleos_board_unlock();
    }
    if (sta_err != ESP_OK) {
        atomic_store(&s_sta_connecting, false);
        ESP_LOGE(TAG, "STA start failed");
        return false;
    }
    atomic_store(&s_wifi_started, true);
    if (atomic_load(&s_abort)) {
        set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
        return false;
    }
    if (set_err_status) {
        set_status(KOLEOS_OTA_CONNECTING, "CONNECTING", ssid);
    } else {
        set_status(KOLEOS_OTA_CONNECTING, "CONNECTING", "Syncing RTC...");
    }

    bits = xEventGroupWaitBits(s_wifi_evt, WIFI_GOT_IP_BIT | WIFI_FAIL_BIT, pdTRUE, pdFALSE,
                               pdMS_TO_TICKS(timeout_ms));
    atomic_store(&s_sta_connecting, false);
    if (atomic_load(&s_abort)) {
        set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
        return false;
    }
    if ((bits & WIFI_GOT_IP_BIT) == 0) {
        if (set_err_status) {
            set_status(KOLEOS_OTA_ERROR, "ERROR", "Wi-Fi connect timeout");
        }
        return false;
    }
    return true;
}

static bool start_sta(void)
{
    return start_sta_ex(KOLEOS_OTA_STA_TIMEOUT_MS, true);
}

static bool run_url_ota_single(const char *url, size_t idx, size_t total,
                               const char *host, char *err_buf, size_t err_len)
{
    esp_http_client_config_t http_cfg;
    esp_https_ota_config_t ota_cfg;
    esp_https_ota_handle_t handle = NULL;
    esp_err_t err;
    int last_pct = -1;
    char info[KOLEOS_OTA_INFO_MAX];

    memset(&http_cfg, 0, sizeof(http_cfg));
    http_cfg.url = url;
    http_cfg.timeout_ms = 10000;
    http_cfg.keep_alive_enable = true;
    http_cfg.crt_bundle_attach = esp_crt_bundle_attach;
    /* GitHub Releases uses 2 HTTPS 302 hops; Location can exceed 1 KB. */
    http_cfg.buffer_size = 4096;
    http_cfg.buffer_size_tx = 2048;
    http_cfg.disable_auto_redirect = false;
    http_cfg.max_redirection_count = 10;
    memset(&ota_cfg, 0, sizeof(ota_cfg));
    ota_cfg.http_config = &http_cfg;

    if (total > 1) {
        snprintf(info, sizeof(info), "[%u/%u] %.24s", (unsigned)(idx + 1), (unsigned)total, host);
    } else {
        snprintf(info, sizeof(info), "%.48s", host);
    }
    set_status(KOLEOS_OTA_DOWNLOADING, "DOWNLOADING", info);
    set_progress(0);
    ESP_LOGI(TAG, "OTA attempt %u/%u: %s", (unsigned)(idx + 1), (unsigned)total, url);

    err = esp_https_ota_begin(&ota_cfg, &handle);
    if (atomic_load(&s_abort)) {
        if (handle != NULL) {
            (void)esp_https_ota_abort(handle);
        }
        atomic_store(&s_flashing, false);
        set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
        return false;
    }
    if (err != ESP_OK || handle == NULL) {
        ESP_LOGW(TAG, "OTA begin failed (%s): %s", host, esp_err_to_name(err));
        if (err_buf != NULL && err_len > 0) {
            snprintf(err_buf, err_len, "%s: %s", host, esp_err_to_name(err));
        }
        return false;
    }

    /* Version comparison check: inspect remote image headers / app descriptor if available */
    {
        esp_app_desc_t remote_desc;
        char local_ver[KOLEOS_OTA_VERSION_MAX];
        char slot_buf[KOLEOS_OTA_SLOT_MAX];
        resolve_running_identity(local_ver, sizeof(local_ver), slot_buf, sizeof(slot_buf));

        if (esp_https_ota_get_img_desc(handle, &remote_desc) == ESP_OK) {
            remote_desc.version[sizeof(remote_desc.version) - 1u] = '\0';
            if (remote_desc.version[0] != '\0') {
                ESP_LOGI(TAG, "OTA version check: local=%s, remote=%s", local_ver, remote_desc.version);
                if (koleos_ota_version_cmp(local_ver, remote_desc.version) >= 0) {
                    ESP_LOGI(TAG, "Remote firmware version (%s) is not newer than local running version (%s); skipping update",
                             remote_desc.version, local_ver);
                    (void)esp_https_ota_abort(handle);
                    atomic_store(&s_flashing, false);
                    set_status(KOLEOS_OTA_DONE, "UP TO DATE", remote_desc.version);
                    if (err_buf != NULL && err_len > 0) {
                        snprintf(err_buf, err_len, "Up to date (v%s)", remote_desc.version);
                    }
                    return true; /* treated as successful check with no update needed */
                }
            }
        }
    }

    bool flashing_marked = false;
    while (!atomic_load(&s_abort)) {
        int image_size;
        int read_len;
        err = esp_https_ota_perform(handle);
        image_size = esp_https_ota_get_image_size(handle);
        read_len = esp_https_ota_get_image_len_read(handle);
        if (image_size > 0 && read_len >= 0) {
            int pct = koleos_ota_progress_pct(read_len, image_size);
            if (pct != last_pct) {
                set_progress((uint8_t)pct);
                last_pct = pct;
            }
        }
        if (read_len > 0 && !flashing_marked) {
            if (total > 1) {
                snprintf(info, sizeof(info), "[%u/%u] Flash %.20s", (unsigned)(idx + 1),
                         (unsigned)total, host);
            } else {
                snprintf(info, sizeof(info), "Flash %.48s", host);
            }
            set_status(KOLEOS_OTA_FLASHING, "FLASHING", info);
            atomic_store(&s_flashing, true);
            flashing_marked = true;
        }
        if (err == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            continue;
        }
        break;
    }

    if (atomic_load(&s_abort)) {
        (void)esp_https_ota_abort(handle);
        atomic_store(&s_flashing, false);
        set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
        return false;
    }
    if (err != ESP_OK) {
        (void)esp_https_ota_abort(handle);
        atomic_store(&s_flashing, false);
        ESP_LOGW(TAG, "OTA download failed (%s): %s", host, esp_err_to_name(err));
        if (err_buf != NULL && err_len > 0) {
            snprintf(err_buf, err_len, "%s: %s", host, esp_err_to_name(err));
        }
        return false;
    }
    if (!esp_https_ota_is_complete_data_received(handle)) {
        (void)esp_https_ota_abort(handle);
        atomic_store(&s_flashing, false);
        ESP_LOGW(TAG, "OTA incomplete image (%s)", host);
        if (err_buf != NULL && err_len > 0) {
            snprintf(err_buf, err_len, "%s: Incomplete", host);
        }
        return false;
    }
    err = esp_https_ota_finish(handle);
    atomic_store(&s_flashing, false);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "OTA finish failed (%s): %s", host, esp_err_to_name(err));
        if (err_buf != NULL && err_len > 0) {
            snprintf(err_buf, err_len, "%s: %s", host, esp_err_to_name(err));
        }
        return false;
    }
    set_progress(100);
    set_status(KOLEOS_OTA_DONE, "DONE", "Rebooting");
    schedule_reboot();
    return true;
}

static bool run_url_ota(void)
{
    const char *candidates[KOLEOS_OTA_CANDIDATES_MAX];
    char custom_url[KOLEOS_OTA_URL_MAX + 1];
    koleos_ota_source_t src = (koleos_ota_source_t)atomic_load(&s_ota_source);
    snapshot_config(NULL, 0, NULL, 0, custom_url, sizeof(custom_url));
    size_t count = koleos_ota_build_candidates(src, custom_url, CONFIG_KOLEOS_OTA_URL, candidates);
    char last_err[KOLEOS_OTA_INFO_MAX];

    last_err[0] = '\0';
    if (count == 0) {
        set_status(KOLEOS_OTA_ERROR, "ERROR", "NO VALID OTA URL");
        return false;
    }

    for (size_t i = 0; i < count; ++i) {
        char host[32];
        if (atomic_load(&s_abort)) {
            set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
            return false;
        }
        koleos_ota_url_host(candidates[i], host, sizeof(host));
        if (host[0] == '\0') {
            copy_trunc(host, sizeof(host), "mirror");
        }
        if (run_url_ota_single(candidates[i], i, count, host, last_err, sizeof(last_err))) {
            return true;
        }
        if (atomic_load(&s_abort)) {
            return false;
        }
        if (i + 1 < count) {
            char next_host[32];
            char msg[KOLEOS_OTA_INFO_MAX];
            koleos_ota_url_host(candidates[i + 1], next_host, sizeof(next_host));
            if (next_host[0] == '\0') {
                copy_trunc(next_host, sizeof(next_host), "mirror");
            }
            snprintf(msg, sizeof(msg), "%.24s fail -> %.24s", host, next_host);
            set_status(KOLEOS_OTA_DOWNLOADING, "DOWNLOADING", msg);
            for (int w = 0; w < 5; ++w) {
                if (atomic_load(&s_abort)) {
                    set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
                    return false;
                }
                vTaskDelay(pdMS_TO_TICKS(100));
            }
            if (atomic_load(&s_abort)) {
                set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
                return false;
            }
        }
    }

    set_status(KOLEOS_OTA_ERROR, "ERROR", last_err[0] ? last_err : "Download failed");
    return false;
}

static void resolve_running_identity(char *ver_out, size_t ver_len, char *slot_out, size_t slot_len)
{
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *run = esp_ota_get_running_partition();
    const char *v = (app != NULL && app->version[0] != '\0') ? app->version : "1.1.0";
    if (v[0] == 'v' || v[0] == 'V') {
        v++;
    }
    copy_trunc(ver_out, ver_len, (*v != '\0') ? v : "1.1.0");
    if (run != NULL && run->label[0] != '\0') {
        copy_trunc(slot_out, slot_len, run->label);
    } else {
        copy_trunc(slot_out, slot_len, "ota_0");
    }
}

static void fill_identity_locked(void)
{
    resolve_running_identity(s_snap.version, sizeof(s_snap.version),
                             s_snap.slot, sizeof(s_snap.slot));
}

static bool do_stop(void)
{
    int waited_ms = 0;
    atomic_store(&s_abort, true);
    while (atomic_load(&s_flashing) && waited_ms < 4000) {
        vTaskDelay(pdMS_TO_TICKS(50));
        waited_ms += 50;
    }
    if (atomic_load(&s_flashing)) {
        ESP_LOGW(TAG, "Flash still busy; deferring OTA stop");
        atomic_store(&s_stop_pending, true);
        return false;
    }
    atomic_store(&s_stop_pending, false);
    wifi_shutdown();
    set_progress(0);
    set_status(KOLEOS_OTA_IDLE, "IDLE", "Wi-Fi off");
    if (s_mux != NULL) {
        xSemaphoreTake(s_mux, portMAX_DELAY);
        s_snap.ssid[0] = '\0';
        xSemaphoreGive(s_mux);
    }
    atomic_store(&s_abort, false);
    return true;
}

static void worker_task(void *arg)
{
    (void)arg;
    while (1) {
        int req;
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
        flush_src_if_dirty();
        req = atomic_exchange(&s_req, KOLEOS_OTA_REQ_NONE);
        if (req == KOLEOS_OTA_REQ_NONE) {
            continue;
        }
        if (req == KOLEOS_OTA_REQ_STOP) {
            (void)do_stop();
            continue;
        }
        if (atomic_load(&s_state) == (int)KOLEOS_OTA_REBOOTING) {
            continue;
        }
        if (atomic_load(&s_state) != (int)KOLEOS_OTA_IDLE &&
            atomic_load(&s_state) != (int)KOLEOS_OTA_ERROR &&
            atomic_load(&s_state) != (int)KOLEOS_OTA_DONE) {
            if (!do_stop()) {
                continue;
            }
        }
        if (atomic_load(&s_req) == KOLEOS_OTA_REQ_STOP) {
            continue;
        }
        atomic_store(&s_abort, false);
        atomic_store(&s_stop_pending, false);
        load_config();
        set_progress(0);
        set_status(KOLEOS_OTA_STARTING, "STARTING", "Starting Wi-Fi");
        if (req == KOLEOS_OTA_REQ_AP) {
            if (start_softap()) {
                char info[KOLEOS_OTA_INFO_MAX];
                snprintf(info, sizeof(info), "%s  192.168.4.1", CONFIG_KOLEOS_OTA_AP_SSID);
                set_status(KOLEOS_OTA_AP_READY, "AP READY", info);
            } else if (atomic_load(&s_abort)) {
                wifi_shutdown();
                set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
            } else {
                wifi_shutdown();
                set_status(KOLEOS_OTA_ERROR, "ERROR", "AP start failed");
            }
        } else if (req == KOLEOS_OTA_REQ_URL) {
            const char *cands[KOLEOS_OTA_CANDIDATES_MAX];
            char ssid[KOLEOS_OTA_SSID_MAX + 1];
            char custom_url[KOLEOS_OTA_URL_MAX + 1];
            snapshot_config(ssid, sizeof(ssid), NULL, 0, custom_url, sizeof(custom_url));
            size_t n_cands = koleos_ota_build_candidates(
                (koleos_ota_source_t)atomic_load(&s_ota_source),
                custom_url, CONFIG_KOLEOS_OTA_URL, cands);
            if (!koleos_ota_ssid_valid(ssid) || n_cands == 0) {
                set_status(KOLEOS_OTA_ERROR, "ERROR", "SET WIFI & URL IN AP");
                continue;
            }
            if (start_sta()) {
                set_time_sync_state(true, -1);
                (void)sntp_sync_to_rtc(2500u);
                set_time_sync_state(false, -1);
                (void)run_url_ota();
                if (atomic_load(&s_state) != (int)KOLEOS_OTA_REBOOTING) {
                    wifi_shutdown();
                }
            } else if (atomic_load(&s_abort)) {
                wifi_shutdown();
                set_status(KOLEOS_OTA_IDLE, "IDLE", "Stopped");
            } else if (atomic_load(&s_state) != (int)KOLEOS_OTA_ERROR) {
                wifi_shutdown();
                set_status(KOLEOS_OTA_ERROR, "ERROR", "STA start failed");
            } else {
                wifi_shutdown();
            }
        } else if (req == KOLEOS_OTA_REQ_TIME) {
            char ssid[KOLEOS_OTA_SSID_MAX + 1];
            char pass[KOLEOS_OTA_PASS_MAX];
            snapshot_config(ssid, sizeof(ssid), pass, sizeof(pass), NULL, 0);
            if (!koleos_ota_ssid_valid(ssid) ||
                !koleos_ota_sta_password_valid(pass) ||
                atomic_load(&s_abort)) {
                set_time_sync_state(false, -1);
                set_status(KOLEOS_OTA_IDLE, "IDLE", "Wi-Fi off");
                continue;
            }
            set_time_sync_state(true, -1);
            if (start_sta_ex(7000u, false) && !atomic_load(&s_abort)) {
                (void)sntp_sync_to_rtc(3500u);
            }
            set_time_sync_state(false, -1);
            wifi_shutdown();
            set_progress(0);
            set_status(KOLEOS_OTA_IDLE, "IDLE", "Wi-Fi off");
        }
    }
}

bool koleos_ota_init(void)
{
    if (atomic_load(&s_inited)) {
        return true;
    }
    if (s_mux == NULL) {
        s_mux = xSemaphoreCreateMutex();
        if (s_mux == NULL) {
            ESP_LOGE(TAG, "OTA mutex create failed");
            return false;
        }
    }
    if (s_scan_mux == NULL) {
        s_scan_mux = xSemaphoreCreateMutex();
        if (s_scan_mux == NULL) {
            ESP_LOGE(TAG, "Scan mutex create failed");
            vSemaphoreDelete(s_mux);
            s_mux = NULL;
            return false;
        }
    }
    if (s_nvs_mux == NULL) {
        s_nvs_mux = xSemaphoreCreateMutex();
        if (s_nvs_mux == NULL) {
            ESP_LOGE(TAG, "NVS mutex create failed");
            vSemaphoreDelete(s_scan_mux);
            s_scan_mux = NULL;
            vSemaphoreDelete(s_mux);
            s_mux = NULL;
            return false;
        }
    }
    memset(&s_snap, 0, sizeof(s_snap));
    xSemaphoreTake(s_mux, portMAX_DELAY);
    fill_identity_locked();
    set_status_locked(KOLEOS_OTA_IDLE, "IDLE", "Wi-Fi off");
    xSemaphoreGive(s_mux);
    atomic_store(&s_active, false);
    atomic_store(&s_flashing, false);
    atomic_store(&s_abort, false);
    atomic_store(&s_stop_pending, false);
    atomic_store(&s_sta_connecting, false);
    atomic_store(&s_src_dirty, false);
    atomic_store(&s_req, KOLEOS_OTA_REQ_NONE);
    atomic_store(&s_state, (int)KOLEOS_OTA_IDLE);
    if (s_reboot_timer == NULL) {
        const esp_timer_create_args_t args = {
            .callback = reboot_cb,
            .name = "ota_reboot",
        };
        (void)esp_timer_create(&args, &s_reboot_timer);
    }
    (void)nvs_init_once();
    load_config();

    if (s_worker == NULL) {
        if (xTaskCreatePinnedToCore(worker_task, "koleos_ota", KOLEOS_OTA_WORKER_STACK, NULL, 5,
                                    &s_worker, 0) != pdPASS) {
            ESP_LOGE(TAG, "OTA worker create failed");
            s_worker = NULL;
            return false;
        }
    }
    atomic_store(&s_inited, true);
    ESP_LOGI(TAG, "OTA ready, Wi-Fi remains off until P5 start");
    return true;
}

void koleos_ota_snapshot(koleos_ota_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (s_mux == NULL) {
        copy_trunc(out->status, sizeof(out->status), "IDLE");
        copy_trunc(out->info, sizeof(out->info), "Wi-Fi off");
        resolve_running_identity(out->version, sizeof(out->version),
                                 out->slot, sizeof(out->slot));
        return;
    }
    xSemaphoreTake(s_mux, portMAX_DELAY);
    *out = s_snap;
    xSemaphoreGive(s_mux);
}

bool koleos_ota_is_active(void)
{
    return atomic_load(&s_active);
}

koleos_ota_source_t koleos_ota_get_source(void)
{
    int src = atomic_load(&s_ota_source);
    return koleos_ota_source_valid(src) ? (koleos_ota_source_t)src : KOLEOS_OTA_SRC_AUTO;
}

void koleos_ota_set_source(koleos_ota_source_t src)
{
    if (!koleos_ota_source_valid((int)src)) {
        src = KOLEOS_OTA_SRC_AUTO;
    }
    apply_source_local(src);
    if (atomic_load(&s_inited)) {
        /* Never write NVS from the LVGL task whose stack resides in PSRAM;
         * flush on the internal-DRAM OTA worker task instead. */
        atomic_store(&s_src_dirty, true);
        if (s_worker != NULL) {
            xTaskNotifyGive(s_worker);
        }
    }
}

void koleos_ota_cycle_source(void)
{
    if (atomic_load(&s_active)) {
        return;
    }
    koleos_ota_set_source(koleos_ota_source_next(koleos_ota_get_source()));
}

static void post_req(int req)
{
    if (!atomic_load(&s_inited) || s_worker == NULL) {
        return;
    }
    if (req == KOLEOS_OTA_REQ_STOP) {
        atomic_store(&s_req, req);
    } else if (req == KOLEOS_OTA_REQ_TIME) {
        int expected = KOLEOS_OTA_REQ_NONE;
        if (!atomic_compare_exchange_strong(&s_req, &expected, req)) {
            return;
        }
    } else {
        int cur = atomic_load(&s_req);
        while (cur != KOLEOS_OTA_REQ_STOP) {
            if (atomic_compare_exchange_weak(&s_req, &cur, req)) {
                break;
            }
        }
        if (cur == KOLEOS_OTA_REQ_STOP) {
            return;
        }
    }
    xTaskNotifyGive(s_worker);
}

void koleos_ota_request_start_ap(void)
{
    if (atomic_load(&s_active)) {
        return;
    }
    post_req(KOLEOS_OTA_REQ_AP);
}

void koleos_ota_request_start_url(void)
{
    if (atomic_load(&s_active)) {
        return;
    }
    post_req(KOLEOS_OTA_REQ_URL);
}

void koleos_ota_request_time_sync(void)
{
    char ssid[KOLEOS_OTA_SSID_MAX + 1];
    if (!atomic_load(&s_inited) || atomic_load(&s_active)) {
        return;
    }
    snapshot_config(ssid, sizeof(ssid), NULL, 0, NULL, 0);
    if (!koleos_ota_ssid_valid(ssid)) {
        return;
    }
    post_req(KOLEOS_OTA_REQ_TIME);
}

void koleos_ota_request_stop(void)
{
    if (!atomic_load(&s_inited)) {
        return;
    }
    if (atomic_load(&s_state) == (int)KOLEOS_OTA_REBOOTING) {
        return;
    }
    atomic_store(&s_abort, true);
    atomic_store(&s_sta_connecting, false);
    if (s_wifi_evt != NULL) {
        xEventGroupSetBits(s_wifi_evt, WIFI_FAIL_BIT);
    }
    if (atomic_load(&s_active) && s_mux != NULL &&
        xSemaphoreTake(s_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_snap.active && s_snap.state != KOLEOS_OTA_REBOOTING) {
            copy_trunc(s_snap.info, sizeof(s_snap.info), "Stopping...");
        }
        xSemaphoreGive(s_mux);
    }
    post_req(KOLEOS_OTA_REQ_STOP);
}

void koleos_ota_stop(void)
{
    koleos_ota_request_stop();
}
