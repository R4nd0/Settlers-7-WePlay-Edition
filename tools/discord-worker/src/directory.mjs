// Original WePlay implementation. Public discovery never carries an EasyTier secret.
const encode=new TextEncoder();
const MAX_REQUESTS=64,JOIN_TTL=45,HOST_TTL=35;
// Hosts at the same time, and rows of one answer (launchers refuse a list of more than 128).
export const MAX_ACTIVE=64;
const MAX_ROWS=128;
const hex=bytes=>Array.from(new Uint8Array(bytes),x=>x.toString(16).padStart(2,"0")).join("");
const sha=async text=>hex(await crypto.subtle.digest("SHA-256",encode.encode(text)));
const isHex=(value,n)=>typeof value==="string"&&new RegExp(`^[0-9a-f]{${n}}$`).test(value);
const exact=(value,keys)=>value&&typeof value==="object"&&!Array.isArray(value)&&
  Object.keys(value).length===keys.length&&keys.every(key=>Object.hasOwn(value,key));
const b64=(value,min,max)=>typeof value==="string"&&value.length>=min&&value.length<=max&&/^[A-Za-z0-9_-]+$/.test(value);
export class DirectoryRefusal extends Error{constructor(status=400,code="request_refused"){super("directory_refused");this.status=status;this.code=code;}}
const fail=status=>{throw new DirectoryRefusal(status);};
const reply=(value,status=200)=>new Response(JSON.stringify(value),{status,headers:{"Content-Type":"application/json; charset=utf-8","Cache-Control":"no-store"}});

async function input(request,limit=8192){
  if(Number(request.headers.get("Content-Length"))>limit)fail(413);
  if(!request.body)fail(400);
  const reader=request.body.getReader();let size=0;const chunks=[];
  try{while(true){const value=await reader.read();if(value.done)break;size+=value.value.length;
    if(size>limit){await reader.cancel();fail(413);}chunks.push(value.value);}}
  finally{reader.releaseLock();}
  const raw=new Uint8Array(size);let offset=0;for(const chunk of chunks){raw.set(chunk,offset);offset+=chunk.length;}
  try{return JSON.parse(new TextDecoder("utf-8",{fatal:true}).decode(raw));}catch{fail(400);}
}

export async function directoryGames(env,now,validateGames){
  const result=await env.DB.prepare(`SELECT h.*,r.payload,r.expires_at AS report_expires_at,
    p.owner IS NOT NULL AS anonymous FROM weplay_directory_hosts h
    JOIN weplay_reports r ON r.owner=h.owner AND r.run_id=h.run_id
    LEFT JOIN weplay_public_publishers p ON p.owner=h.owner
    WHERE h.expires_at>? AND r.expires_at>? AND r.closed=0 ORDER BY h.owner LIMIT ?`).bind(now,now,MAX_ACTIVE).all();
  const rows=[];
  for(const host of result.results){
    let reported;try{reported=validateGames(JSON.parse(host.payload));}catch{continue;} // one stored report never hides the others
    for(const [place,game] of reported.entries()){
      const id=(await sha(host.owner+":"+host.run_id+":"+game.id)).slice(0,32);
      rows.push({...game,id,network_revision:host.network_revision,content_id:host.content_id,
        version:releaseLabel(host.version)??host.version,expires_at:Math.min(host.expires_at,host.report_expires_at,now+HOST_TTL),
        _host:host,_session:game.id,_place:place});
    }
  }
  // Every host's first game comes before any host's second one: nobody fills the list alone.
  rows.sort((a,b)=>a._place-b._place);rows.splice(MAX_ROWS);
  rows.sort((a,b)=>a.title.localeCompare(b.title)||a.id.localeCompare(b.id));
  return rows;
}
export function publicGame(row){const { _host,_session,_place,...value}=row;return value;}
// Release labels are the exact tag (rc4.17, rc4.17-dev.2). Hosts up to rc4.17-dev.1
// still send "2.0.0-<tag>". Readers up to rc4.17-dev.1 reject the whole listing
// unless every row is exactly 2.0.0-rcX(.Y), so their endpoint keeps that form.
const RELEASE_LABEL=/^rc[0-9]+(?:\.[0-9]+)?(?:-dev\.[0-9]+)?$/;
export function releaseLabel(value){
  if(typeof value!=="string"||value.length>40)return null;
  const label=value.startsWith("2.0.0-")?value.slice(6):value;
  return RELEASE_LABEL.test(label)?label:null;
}
export function legacyVersion(label){return "2.0.0-"+label.replace(/-dev\.[0-9]+$/,"");}
export function legacyGame(row){const value=publicGame(row);return {...value,version:legacyVersion(value.version)};}
export async function expireDirectory(env,now){
  await env.DB.batch([
    env.DB.prepare(`DELETE FROM weplay_join_requests WHERE expires_at<=? OR NOT EXISTS
      (SELECT 1 FROM weplay_directory_hosts h WHERE h.owner=weplay_join_requests.owner
       AND h.run_id=weplay_join_requests.run_id AND h.expires_at>?)`).bind(now,now),
    env.DB.prepare("DELETE FROM weplay_directory_hosts WHERE expires_at<=?").bind(now),
    env.DB.prepare("DELETE FROM weplay_join_rates WHERE expires_at<=?").bind(now)
  ]);
}
function envelope(value){
  if(!exact(value,["scheme","key","nonce","ciphertext","tag"])||value.scheme!=="rsa3072-oaep256-a256gcm-v1"||
     !b64(value.key,512,512)||!b64(value.nonce,16,16)||!b64(value.ciphertext,1,5462)||!b64(value.tag,22,22))fail(400);
  return JSON.stringify(value);
}
async function liveHost(env,owner,run,now){
  const host=await env.DB.prepare(`SELECT h.* FROM weplay_directory_hosts h JOIN weplay_reports r
    ON r.owner=h.owner AND r.run_id=h.run_id WHERE h.owner=? AND h.run_id=? AND h.expires_at>?
    AND r.closed=0 AND r.expires_at>?`).bind(owner,run,now,now).first();
  if(!host)fail(409);return host;
}
async function guest(env,request,id,now){
  const auth=request.headers.get("Authorization")||"";
  if(!/^Join [A-Za-z0-9_-]{43}$/.test(auth))fail(401);
  const row=await env.DB.prepare("SELECT * FROM weplay_join_requests WHERE id=? AND token_hash=?")
    .bind(id,await sha(auth.slice(5))).first();
  if(!row)fail(404);
  if(row.expires_at<=now)fail(410);
  return row;
}
// One household: an IPv4 address, or the /64 network of an IPv6 address (each PC there can pick any address in it).
export function sourceNetwork(source){
  if(!source.includes(":"))return source;
  const [head,tail]=source.toLowerCase().split("::"),left=head?head.split(":"):[],right=tail?tail.split(":"):[];
  const groups=tail===undefined?left:[...left,...Array(Math.max(0,8-left.length-right.length)).fill("0"),...right];
  return groups.slice(0,4).map(group=>group.replace(/^0+(?=.)/,"")).join(":")+"::";
}
export async function sourceDigest(env,request,scope){
  // Only a short-lived keyed source bucket is retained, never the source address.
  const source=request.headers.get("CF-Connecting-IP")||"local";
  if(source.length>64||/[\s\x00-\x1f]/.test(source))fail(400);
  if(!/^[A-Za-z0-9_-]{43}$/.test(env.PUBLISHER_MASTER_KEY||""))fail(503);
  const key=await crypto.subtle.importKey("raw",encode.encode(env.PUBLISHER_MASTER_KEY),{name:"HMAC",hash:"SHA-256"},false,["sign"]);
  return hex(await crypto.subtle.sign("HMAC",key,encode.encode(scope+":"+sourceNetwork(source))));
}
export async function directoryRate(env,request,now,scope="join",window=60,limit=12){
  const bucket=await sourceDigest(env,request,scope+":"+Math.floor(now/window));
  await env.DB.prepare("DELETE FROM weplay_join_rates WHERE expires_at<=?").bind(now).run();
  const value=await env.DB.prepare(`INSERT INTO weplay_join_rates VALUES(?,1,?)
    ON CONFLICT(bucket) DO UPDATE SET count=count+1 RETURNING count`).bind(bucket,now+window*2).first();
  if(value.count>limit)fail(429);
}

export async function directoryRequest(request,env,now,{publisher,games}){
  const path=new URL(request.url).pathname;
  if(!path.startsWith("/v1/directory/"))return null;
  if(path==="/v1/directory/games"&&request.method==="GET")
    return reply({format:"weplay-games-directory-v1",games:(await directoryGames(env,now,games)).map(legacyGame)});
  if(path==="/v1/directory/lobbies"&&request.method==="GET")
    return reply({format:"weplay-games-directory-v2",games:(await directoryGames(env,now,games)).map(publicGame)});
  if(path==="/v1/directory/host"){
    const {owner}=await publisher(request,env);const value=await input(request);
    if(request.method==="DELETE"){
      if(!exact(value,["run_id"])||!isHex(value.run_id,32))fail(400);
      await env.DB.batch([
        env.DB.prepare("DELETE FROM weplay_join_requests WHERE owner=? AND run_id=?").bind(owner,value.run_id),
        env.DB.prepare("DELETE FROM weplay_directory_hosts WHERE owner=? AND run_id=?").bind(owner,value.run_id)
      ]);return reply({ok:true});
    }
    if(request.method!=="PUT")fail(405);
    if(!exact(value,["format","run_id","room_id","content_id","network_revision","version"])||
       value.format!=="weplay-directory-host-v1"||!isHex(value.run_id,32)||!isHex(value.room_id,32)||
       !isHex(value.content_id,64)||value.network_revision!==7||releaseLabel(value.version)===null)fail(400);
    value.version=releaseLabel(value.version);
    await env.DB.prepare(`INSERT INTO weplay_directory_hosts(owner,run_id,room_id,content_id,network_revision,version,expires_at)
      SELECT ?,?,?,?,?,?,? WHERE EXISTS(SELECT 1 FROM weplay_reports WHERE owner=? AND run_id=? AND closed=0 AND expires_at>?)
      ON CONFLICT(owner) DO UPDATE SET run_id=excluded.run_id,room_id=excluded.room_id,content_id=excluded.content_id,
      network_revision=excluded.network_revision,version=excluded.version,expires_at=excluded.expires_at
      WHERE weplay_directory_hosts.run_id<>excluded.run_id OR
        (weplay_directory_hosts.room_id=excluded.room_id AND weplay_directory_hosts.content_id=excluded.content_id)`).bind(
        owner,value.run_id,value.room_id,value.content_id,7,value.version,now+HOST_TTL,owner,value.run_id,now).run();
    const host=await liveHost(env,owner,value.run_id,now);
    if(host.room_id!==value.room_id||host.content_id!==value.content_id)fail(409);
    await env.DB.prepare("DELETE FROM weplay_join_requests WHERE expires_at<=?").bind(now).run();
    const pending=await env.DB.prepare(`SELECT id,session_id,game_id,public_key,challenge,expires_at FROM weplay_join_requests
      WHERE owner=? AND run_id=? AND envelope IS NULL AND consumed=0 AND expires_at>? ORDER BY created_at LIMIT 8`)
      .bind(owner,value.run_id,now).all();
    return reply({ok:true,requests:pending.results});
  }
  const hostReply=path.match(/^\/v1\/directory\/host\/([0-9a-f]{32})\/requests\/([0-9a-f]{32})$/);
  if(hostReply&&request.method==="PUT"){
    const {owner}=await publisher(request,env);await liveHost(env,owner,hostReply[1],now);
    const value=await input(request);
    if(!exact(value,["format","envelope"])||value.format!=="weplay-join-response-v1")fail(400);
    if(value.envelope===null){
      await env.DB.prepare("UPDATE weplay_join_requests SET consumed=1,envelope=NULL WHERE id=? AND owner=? AND run_id=? AND expires_at>?")
        .bind(hostReply[2],owner,hostReply[1],now).run();return reply({ok:true});
    }
    const encoded=envelope(value.envelope);
    await env.DB.prepare(`UPDATE weplay_join_requests SET envelope=? WHERE id=? AND owner=? AND run_id=?
      AND consumed=0 AND expires_at>? AND (envelope IS NULL OR envelope=?)`)
      .bind(encoded,hostReply[2],owner,hostReply[1],now,encoded).run();
    const current=await env.DB.prepare("SELECT envelope FROM weplay_join_requests WHERE id=? AND owner=? AND run_id=? AND consumed=0 AND expires_at>?")
      .bind(hostReply[2],owner,hostReply[1],now).first();
    if(!current||current.envelope!==encoded)fail(409);
    return reply({ok:true});
  }
  if(path==="/v1/directory/join"&&request.method==="POST"){
    await directoryRate(env,request,now);const value=await input(request,4096);
    if(!exact(value,["format","game_id","content_id","network_revision","public_key","challenge","token"])||
       value.format!=="weplay-join-request-v1"||!isHex(value.game_id,32)||!isHex(value.content_id,64)||
       value.network_revision!==7||!b64(value.public_key,500,700)||!isHex(value.challenge,32)||!b64(value.token,43,43))fail(400);
    // Require an actual RSA3072 public key; malformed inputs never enter host mailboxes.
    try{const binary=Uint8Array.from(atob(value.public_key.replaceAll("-","+").replaceAll("_","/")+"=".repeat((4-value.public_key.length%4)%4)),c=>c.charCodeAt(0));
      const key=await crypto.subtle.importKey("spki",binary,{name:"RSA-OAEP",hash:"SHA-256"},false,["encrypt"]);
      if(key.algorithm.modulusLength!==3072||hex(key.algorithm.publicExponent)!=="010001")fail(400);
    }catch{fail(400);}
    const row=(await directoryGames(env,now,games)).find(game=>game.id===value.game_id);
    if(!row)fail(404);
    if(row.state!=="open"||row.free_slots<1||row.content_id!==value.content_id||row.network_revision!==value.network_revision)fail(409);
    const id=hex(crypto.getRandomValues(new Uint8Array(16))),host=row._host,until=now+JOIN_TTL;
    await env.DB.prepare(`INSERT INTO weplay_join_requests
      (id,owner,run_id,session_id,game_id,token_hash,public_key,challenge,created_at,expires_at)
      SELECT ?,?,?,?,?,?,?,?,?,? WHERE
        (SELECT COUNT(*) FROM weplay_join_requests WHERE owner=? AND run_id=? AND session_id=? AND consumed=0 AND expires_at>?)<?
        AND (SELECT COUNT(*) FROM weplay_join_requests WHERE consumed=0 AND expires_at>?)<?`)
      .bind(id,host.owner,host.run_id,row._session,row.id,await sha(value.token),value.public_key,value.challenge,now,until,
            host.owner,host.run_id,row._session,now,row.free_slots,now,MAX_REQUESTS).run();
    if(!await env.DB.prepare("SELECT id FROM weplay_join_requests WHERE id=?").bind(id).first())fail(429);
    return reply({format:"weplay-join-ticket-v1",id,game_id:row.id,challenge:value.challenge,expires_at:until});
  }
  const poll=path.match(/^\/v1\/directory\/join\/([0-9a-f]{32})$/);
  if(poll){
    const row=await guest(env,request,poll[1],now);
    if(request.method==="DELETE"){
      await env.DB.prepare("UPDATE weplay_join_requests SET consumed=1,envelope=NULL WHERE id=? AND token_hash=?")
        .bind(row.id,row.token_hash).run();return reply({ok:true});
    }
    if(request.method!=="GET")fail(405);
    await liveHost(env,row.owner,row.run_id,now);
    if(row.consumed)fail(410);
    return reply({format:"weplay-join-delivery-v1",id:row.id,game_id:row.game_id,challenge:row.challenge,
      expires_at:row.expires_at,envelope:row.envelope?JSON.parse(row.envelope):null});
  }
  fail(404);
}
