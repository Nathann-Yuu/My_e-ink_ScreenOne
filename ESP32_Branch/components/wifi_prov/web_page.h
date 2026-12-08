/* 配网页面：由 wifi_prov.c 直接发送。 */
#ifndef WEB_PAGE_H
#define WEB_PAGE_H

static const char s_setup_page[] =
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>ScreenOne Setup</title>"
    "<style>body{font-family:sans-serif;max-width:420px;margin:24px auto;"
    "padding:0 12px}select,input,button{width:100%;padding:10px;margin:6px 0;"
    "box-sizing:border-box}button{background:#222;color:#fff;border:0}"
    "pre{background:#f2f2f2;padding:8px;white-space:pre-wrap}</style></head><body>"
    "<h2>ScreenOne Wi-Fi Setup</h2>"
    "<label>Network</label><select id=\"ssid\"></select>"
    "<input id=\"pass\" type=\"password\" placeholder=\"Password\">"
    "<button onclick=\"doScan()\">Scan</button>"
    "<button onclick=\"doConnect()\">Connect</button>"
    "<pre id=\"log\">Ready.</pre><p id=\"stat\"></p>"
    "<script>"
    "const log=m=>document.getElementById('log').textContent=m;"
    "async function doScan(){log('Scanning...');"
    "try{const r=await fetch('/scan');const a=await r.json();"
    "const s=document.getElementById('ssid');s.innerHTML='';"
    "a.forEach(x=>{const o=document.createElement('option');o.value=x.ssid;"
    "o.textContent=x.ssid+' ('+x.rssi+' dBm)';s.appendChild(o)});"
    "log('Found '+a.length+' networks.')}catch(e){log('Scan failed: '+e)}}"
    "async function doConnect(){const s=document.getElementById('ssid').value;"
    "const p=document.getElementById('pass').value;"
    "if(!s){log('Select a network.');return}"
    "log('Connecting to '+s+'...');"
    "try{const r=await fetch('/connect',{method:'POST',"
    "headers:{'Content-Type':'application/x-www-form-urlencoded'},"
    "body:'ssid='+encodeURIComponent(s)+'&pass='+encodeURIComponent(p)});"
    "log(await r.text())}catch(e){log('Request failed: '+e)}}"
    "setInterval(async()=>{try{const r=await fetch('/status');"
    "document.getElementById('stat').textContent=await r.text()}catch(e){}},3000);"
    "doScan();"
    "</script></body></html>";

#endif /* WEB_PAGE_H */