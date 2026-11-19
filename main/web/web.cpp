#include "web/web.hpp"

#include "core/server.hpp"
#include "esp_http_server.h"

namespace web {

namespace {

const char INDEX_HTML[] = R"html(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>ESP32 WebSocket PoC</title>
<style>
body{font:16px system-ui,sans-serif;max-width:640px;margin:24px auto;padding:0 16px}
input,button{font:inherit;padding:8px;margin:4px 4px 4px 0;box-sizing:border-box}
input{max-width:100%}
#log{background:#f2f2f2;color:#111;padding:12px;height:300px;overflow:auto;white-space:pre-wrap;word-break:break-word;font:13px monospace}
</style></head><body>
<h1>ESP32 WebSocket PoC</h1>
<form id="login"><input id="user" placeholder="username" autocomplete="username" required>
<input id="pass" type="password" placeholder="password" autocomplete="current-password" required><button>Log in</button>
<button type="button" id="logout" disabled>Log out</button></form>
<form id="send"><input id="text" placeholder="message" maxlength="200" required disabled>
<button name="echo" disabled>Echo</button><button name="broadcast" disabled>Broadcast</button></form>
<div id="log" role="log"></div>
<script>
const $=id=>document.getElementById(id),sendForm=$('send');let token=null,ws=null;
const log=t=>{$('log').textContent+=t+'\n';$('log').scrollTop=1e9};
const ready=on=>{$('text').disabled=sendForm.echo.disabled=sendForm.broadcast.disabled=!on;$('logout').disabled=!token};
$('login').onsubmit=async e=>{e.preventDefault();
 const r=await fetch('/api/login',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({username:$('user').value,password:$('pass').value})});
 const b=await r.json();$('pass').value='';if(!r.ok){log('login failed: '+b.error);return}
 token=b.token;log('logged in, session lasts '+b.expires_in+' s');
 ws=new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws');
 ws.onopen=()=>ws.send(JSON.stringify({type:'auth',token}));
 ws.onmessage=m=>{log('< '+m.data);if(JSON.parse(m.data).type==='auth_ok')ready(true)};
 ws.onclose=()=>{log('websocket closed');token=null;ready(false)}};
$('logout').onclick=()=>fetch('/api/logout',{method:'POST',headers:{Authorization:'Bearer '+token}});
sendForm.onsubmit=e=>{e.preventDefault();ws.send(JSON.stringify({type:e.submitter.name,data:$('text').value}));$('text').value=''};
</script></body></html>)html";

esp_err_t index_handler(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, sizeof INDEX_HTML - 1);
}

}  // namespace

void start() { core::register_uri("/", HTTP_GET, index_handler); }

}  // namespace web
