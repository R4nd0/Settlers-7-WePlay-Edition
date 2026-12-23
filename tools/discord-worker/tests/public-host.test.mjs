import test from "node:test";
import assert from "node:assert/strict";
import {DatabaseSync} from "node:sqlite";
import {readFileSync} from "node:fs";
import worker,{board} from "../src/worker.mjs";
import {expirePublicPublishers} from "../src/public-publisher.mjs";
import {expireDirectory,sourceNetwork} from "../src/directory.mjs";

const ORIGIN="https://weplay-multiplayer.testing.workers.dev",NOW=1793780000;
const token=n=>Buffer.alloc(32,n).toString("base64url");
class D1 {
  constructor(){this.db=new DatabaseSync(":memory:");this.db.exec("PRAGMA foreign_keys=ON");
    for(const name of ["0001_directory.sql","0002_join_directory.sql","0003_public_hosts.sql","0004_public_source.sql"])
      this.db.exec(readFileSync(new URL("../migrations/"+name,import.meta.url),"utf8"));}
  prepare(sql){const db=this.db;const wrap=args=>({bind:(...values)=>wrap(values),
    first:async()=>db.prepare(sql).get(...args)||null,all:async()=>({results:db.prepare(sql).all(...args)}),
    run:async()=>({meta:{changes:Number(db.prepare(sql).run(...args).changes)}}),_run:()=>db.prepare(sql).run(...args)});return wrap([]);}
  async batch(statements){this.db.exec("BEGIN");try{const out=statements.map(s=>s._run());this.db.exec("COMMIT");return out;}
    catch(error){this.db.exec("ROLLBACK");throw error;}}
}
function setup(t){
  let now=NOW,outbound=0;t.mock.method(Date,"now",()=>now*1000);
  t.mock.method(globalThis,"fetch",async()=>{outbound++;throw new Error("No Discord call is authorized");});
  const env={DB:new D1(),PUBLIC_ORIGIN:ORIGIN,PUBLISHER_MASTER_KEY:token(12)};t.after(()=>env.DB.db.close());
  async function api(path,method="GET",value,secret,source="192.0.2.10"){
    const pending=[];const response=await worker.fetch(new Request(ORIGIN+path,{method,
      headers:{"CF-Connecting-IP":source,...(secret?{Authorization:"Bearer "+secret}:{})},
      ...(value?{body:JSON.stringify(value)}:{})}),env,{waitUntil:p=>pending.push(p)});
    await Promise.all(pending);return response;
  }
  const register=(key,source)=>api("/v1/directory/register","POST",{format:"weplay-public-host-v1",token:key},undefined,source);
  const report=(key,method,sequence,games=[],run="a".repeat(32))=>api("/v1/directory/report",method,{format:"weplay-game-report-v1",run_id:run,sequence,games},key);
  const host=(key,run="a".repeat(32),version="2.0.0-rc3.13")=>api("/v1/directory/host","PUT",{format:"weplay-directory-host-v1",run_id:run,
    room_id:"d".repeat(32),content_id:"b".repeat(64),network_revision:7,version},key);
  const game={id:"00000001",title:"Public native match",state:"open",players:1,capacity:4,free_slots:3};
  return {env,api,register,report,host,game,setTime:n=>{now=n;},outbound:()=>outbound};
}

test("Public hosting works without Discord, and its credential cannot publish Discord messages",async t=>{
  const f=setup(t),key=token(1);
  assert.equal((await f.register(key)).status,200);
  assert.equal((await f.report(key,"POST",0)).status,200);
  assert.equal((await f.report(key,"PUT",1,[f.game])).status,200);
  assert.equal((await f.host(key)).status,200);
  const list=await (await f.api("/v1/directory/games")).json();assert.equal(list.games.length,1);
  assert.equal(list.games[0].title,f.game.title);
  for(const privateField of [key,"owner","room_id","token_hash","anonymous","weplay1."])
    assert.ok(!JSON.stringify(list).includes(privateField));
  assert.equal((await f.api("/v1/publisher","GET",null,key)).status,401);
  assert.equal((await f.api("/v1/report","POST",{format:"weplay-game-report-v1",run_id:"e".repeat(32),sequence:0,games:[]},key)).status,401);
  assert.equal((await board(f.env,NOW)).fields.length,0,"public-only games must not silently appear on Discord");
  assert.equal(f.outbound(),0);
});

test("Development builds are listed; release labels are exact on /lobbies and legacy-safe on /games",async t=>{
  // Field report 2026-12-05: rc4.16-dev.5 lobbies were invisible because the host PUT returned 400.
  // Readers up to rc4.17-dev.1 reject the whole /games listing unless every version is 2.0.0-rcX(.Y).
  const LEGACY=/^2\.0\.0-rc[0-9]+(?:\.[0-9]+)?$/;
  for(const [sent,label,legacy] of [["rc4.17-dev.2","rc4.17-dev.2","2.0.0-rc4.17"],["rc4.18","rc4.18","2.0.0-rc4.18"],
      ["2.0.0-rc4.17-dev.1","rc4.17-dev.1","2.0.0-rc4.17"],["2.0.0-rc4.16","rc4.16","2.0.0-rc4.16"]]){
    const f=setup(t),key=token(1);
    await f.register(key);await f.report(key,"POST",0);await f.report(key,"PUT",1,[f.game]);
    assert.equal((await f.host(key,"a".repeat(32),sent)).status,200,sent);
    const exact=await (await f.api("/v1/directory/lobbies")).json();
    assert.equal(exact.format,"weplay-games-directory-v2");assert.equal(exact.games[0].version,label,sent);
    const old=(await (await f.api("/v1/directory/games")).json()).games;
    assert.equal(old[0].version,legacy,sent);assert.match(old[0].version,LEGACY);
    assert.deepEqual(Object.keys(old[0]).sort(),Object.keys(exact.games[0]).sort());
  }
  const f=setup(t),key=token(1);
  await f.register(key);await f.report(key,"POST",0);await f.report(key,"PUT",1,[f.game]);
  for(const bad of ["2.0.0-rc4.17-dev","2.0.0-rc4.17-beta.1","rc4.17-dev.1x","4.17.0","2.0.0-2.0.0-rc4.17","rc4.17 "])
    assert.equal((await f.host(key,"a".repeat(32),bad)).status,400,bad);
});

test("Hosts stored before the label change (2.0.0-rcX.Y) are listed in both forms",async t=>{
  const f=setup(t),key=token(1);
  await f.register(key);await f.report(key,"POST",0);await f.report(key,"PUT",1,[f.game]);await f.host(key);
  f.env.DB.db.prepare("UPDATE weplay_directory_hosts SET version=?").run("2.0.0-rc4.14");
  assert.equal((await (await f.api("/v1/directory/lobbies")).json()).games[0].version,"rc4.14");
  assert.equal((await (await f.api("/v1/directory/games")).json()).games[0].version,"2.0.0-rc4.14");
});

test("Registration is idempotent, source-limited, secret-free in storage and strictly typed",async t=>{
  const f=setup(t),key=token(1);
  for(let i=0;i<10;i++)assert.equal((await f.register(key)).status,200);
  assert.equal(f.env.DB.db.prepare("SELECT COUNT(*) AS n FROM weplay_public_publishers").get().n,1);
  for(let i=2;i<=6;i++)assert.equal((await f.register(token(i))).status,200);
  assert.equal((await f.register(token(7))).status,429);
  const stored=JSON.stringify(f.env.DB.db.prepare("SELECT * FROM weplay_publishers").all())+JSON.stringify(f.env.DB.db.prepare("SELECT * FROM weplay_join_rates").all());
  assert.ok(!stored.includes(key));assert.ok(!stored.includes("192.0.2.10"));
  for(const bad of [{format:"weplay-public-host-v1",token:true},{format:"weplay-public-host-v1",token:key,discord:true},{token:key}])
    assert.equal((await f.api("/v1/directory/register","POST",bad)).status,400);
});

test("One source holds a few places only, and a full list says so",async t=>{
  const f=setup(t);
  // Over several minutes, so that only the number of grants counts, not the registrations per minute.
  for(let i=1;i<=6;i++){f.setTime(NOW+i*30);assert.equal((await f.register(token(i),"2001:db8:1:2::"+i)).status,200);}
  f.setTime(NOW+240);assert.equal((await f.register(token(7),"2001:DB8:1:2:ffff::7")).status,429,"the same IPv6 network");
  assert.equal((await f.register(token(3),"2001:db8:1:2::3")).status,200,"an own grant is renewed");
  assert.equal((await f.register(token(8),"2001:db8:1:3::7")).status,200,"another household");
  assert.equal(sourceNetwork("192.0.2.1"),"192.0.2.1");assert.equal(sourceNetwork("::1"),"0:0:0:0::");
  assert.equal(sourceNetwork("2001:0db8:0:1:2:3:4:5"),sourceNetwork("2001:db8:0:1::9"));
  for(let i=0;i<57;i++){
    f.env.DB.db.prepare("INSERT INTO weplay_publishers VALUES(?,?,'public',?)").run("o"+i,"h"+i,NOW);
    f.env.DB.db.prepare("INSERT INTO weplay_public_publishers(owner,expires_at,source) VALUES(?,?,?)").run("o"+i,NOW+999,"s"+i);
  }
  const full=await f.register(token(9),"192.0.2.77");
  assert.equal(full.status,503);assert.equal((await full.json()).error,"directory_full");
});

test("The list stays within what launchers accept and shows every host's first game",async t=>{
  const f=setup(t),games=n=>Array.from({length:n},(_,i)=>({...f.game,id:(i+1).toString(16).padStart(8,"0"),title:"Game "+i}));
  for(let i=0;i<40;i++){
    const owner="o"+String(i).padStart(2,"0"),run="a".repeat(32);
    f.env.DB.db.prepare("INSERT INTO weplay_publishers VALUES(?,?,'public',?)").run(owner,"h"+i,NOW);
    f.env.DB.db.prepare("INSERT INTO weplay_reports VALUES(?,?,1,?,?,0)").run(owner,run,JSON.stringify(games(i===39?1:8)),NOW+99);
    f.env.DB.db.prepare("INSERT INTO weplay_directory_hosts VALUES(?,?,?,?,7,'rc4.20',?)").run(owner,run,"d".repeat(32),(i===39?"c":"b").repeat(64),NOW+30);
  }
  const rows=(await (await f.api("/v1/directory/lobbies")).json()).games;
  assert.equal(rows.length,128);assert.equal(rows.filter(row=>row.content_id==="c".repeat(64)).length,1);
  assert.ok(rows.every(row=>!Object.hasOwn(row,"_place")));
});

test("Public hosting grants expire, refresh with possession, and clean up without deleting paired Discord owners",async t=>{
  const f=setup(t),key=token(1);await f.register(key);await f.report(key,"POST",0);await f.report(key,"PUT",1,[f.game]);await f.host(key);
  f.setTime(NOW+301);assert.equal((await f.host(key)).status,401);
  assert.equal((await f.register(key)).status,200);assert.equal((await f.report(key,"POST",0)).status,200);
  assert.equal((await f.report(key,"PUT",2,[f.game])).status,200);assert.equal((await f.host(key)).status,200);
  await f.env.DB.prepare("INSERT INTO weplay_publishers VALUES(?,?,?,?)").bind("legacy",token(90),"signed-interaction",NOW).run();
  await expirePublicPublishers(f.env,NOW+602);await expireDirectory(f.env,NOW+602);
  assert.equal(f.env.DB.db.prepare("SELECT COUNT(*) AS n FROM weplay_public_publishers").get().n,0);
  assert.equal(f.env.DB.db.prepare("SELECT COUNT(*) AS n FROM weplay_reports").get().n,0);
  assert.equal(f.env.DB.db.prepare("SELECT COUNT(*) AS n FROM weplay_directory_hosts").get().n,0);
  assert.equal(f.env.DB.db.prepare("SELECT owner FROM weplay_publishers").get().owner,"legacy");
});

test("Public credentials cannot answer another host's encrypted join mailbox",async t=>{
  const f=setup(t),a=token(1),b=token(2);await f.register(a);await f.register(b);
  await f.report(a,"POST",0);await f.report(a,"PUT",1,[f.game]);await f.host(a);
  await f.report(b,"POST",0,[],"c".repeat(32));await f.report(b,"PUT",1,[f.game],"c".repeat(32));await f.host(b,"c".repeat(32));
  const rows=(await (await f.api("/v1/directory/games")).json()).games;assert.equal(rows.length,2);assert.notEqual(rows[0].id,rows[1].id);
  const key=await crypto.subtle.generateKey({name:"RSA-OAEP",modulusLength:3072,publicExponent:new Uint8Array([1,0,1]),hash:"SHA-256"},true,["encrypt","decrypt"]);
  const request={format:"weplay-join-request-v1",game_id:rows[0].id,content_id:"b".repeat(64),network_revision:7,
    public_key:Buffer.from(await crypto.subtle.exportKey("spki",key.publicKey)).toString("base64url"),challenge:"f".repeat(32),token:token(3)};
  const ticket=await (await f.api("/v1/directory/join","POST",request)).json();
  const aRequests=(await (await f.host(a)).json()).requests,bRequests=(await (await f.host(b,"c".repeat(32))).json()).requests;
  assert.equal(aRequests.length+bRequests.length,1);
  const wrong=aRequests.length?b:a,run=aRequests.length?"a".repeat(32):"c".repeat(32);
  assert.equal((await f.api(`/v1/directory/host/${run}/requests/${ticket.id}`,"PUT",{format:"weplay-join-response-v1",envelope:null},wrong)).status,409);
});

test("Renewing a public host keeps the same visible game through repeated five-minute expiry boundaries",async t=>{
  const f=setup(t),key=token(1);
  assert.equal((await f.register(key)).status,200);
  assert.equal((await f.report(key,"POST",0)).status,200);
  assert.equal((await f.report(key,"PUT",1,[f.game])).status,200);
  assert.equal((await f.host(key)).status,200);
  const identifier=(await (await f.api("/v1/directory/games")).json()).games[0].id;
  for(let minute=1;minute<=12;minute++){
    const now=NOW+minute*60;f.setTime(now);
    // Maintenance can run just before a host heartbeat in real deployment.
    await expirePublicPublishers(f.env,now);
    assert.equal((await f.register(key)).status,200);
    const expires=f.env.DB.db.prepare("SELECT expires_at FROM weplay_public_publishers").get().expires_at;
    assert.equal(expires,now+300,"acknowledged renewal must really extend the credential");
    assert.equal((await f.report(key,"PUT",minute+1,[f.game])).status,200);
    assert.equal((await f.host(key)).status,200);
    const rows=(await (await f.api("/v1/directory/games")).json()).games;
    assert.equal(rows.length,1);assert.equal(rows[0].id,identifier);
  }
  assert.equal(f.outbound(),0);
  await expirePublicPublishers(f.env,NOW+12*60+301);await expireDirectory(f.env,NOW+12*60+301);
  assert.equal((await (await f.api("/v1/directory/games")).json()).games.length,0);
});
