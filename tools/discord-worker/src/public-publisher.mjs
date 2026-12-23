import {directoryRate,DirectoryRefusal,MAX_ACTIVE,sourceDigest} from "./directory.mjs";

const digest=async value=>Array.from(new Uint8Array(await crypto.subtle.digest("SHA-256",new TextEncoder().encode(value))),x=>x.toString(16).padStart(2,"0")).join("");
export const PUBLIC_TTL=300;
// Grants one source may hold at a time: a household or a LAN party, not the whole list.
const SOURCE_GRANTS=6;
// A grant renewed this short a time ago needs no further write.
const RENEW_SECONDS=20;

export async function registerPublicPublisher(request,env,now,readBody){
  if(request.method!=="POST")throw new DirectoryRefusal(405);
  const raw=await readBody(request,512);let value;
  try{value=JSON.parse(raw);}catch{throw new DirectoryRefusal(400);}
  if(!value||Array.isArray(value)||Object.keys(value).sort().join(",")!=="format,token"||
     value.format!=="weplay-public-host-v1"||typeof value.token!=="string"||!/^[A-Za-z0-9_-]{43}$/.test(value.token))
    throw new DirectoryRefusal(400);
  const tokenHash=await digest(value.token),owner=await digest("public-host:"+value.token);
  // Retries with the same in-memory secret do not create another identity.
  // Renewal is an atomic write, not just a successful credential lookup.
  // Otherwise scheduled expiry can delete an actively reporting host.
  const current=await env.DB.prepare(`SELECT a.expires_at FROM weplay_public_publishers a JOIN weplay_publishers p
    ON p.owner=a.owner WHERE a.owner=? AND p.token_hash=? AND p.last_interaction='public'`).bind(owner,tokenHash).first();
  if(current&&current.expires_at>now+PUBLIC_TTL-RENEW_SECONDS)return {ok:true};
  const renewed=await env.DB.prepare(`UPDATE weplay_public_publishers SET expires_at=?
    WHERE owner=? AND expires_at>? AND EXISTS(SELECT 1 FROM weplay_publishers p
      WHERE p.owner=? AND p.token_hash=? AND p.last_interaction='public') RETURNING owner`)
    .bind(now+PUBLIC_TTL,owner,now,owner,tokenHash).first();
  if(renewed)return {ok:true};
  await directoryRate(env,request,now,"public-host",60,6);
  const source=await sourceDigest(env,request,"public-source");
  const held=await env.DB.prepare(`SELECT COUNT(*) AS total,COUNT(CASE WHEN source=? THEN 1 END) AS own
    FROM weplay_public_publishers WHERE expires_at>? AND owner<>?`).bind(source,now,owner).first();
  if(held.own>=SOURCE_GRANTS)throw new DirectoryRefusal(429);
  if(held.total>=MAX_ACTIVE)throw new DirectoryRefusal(503,"directory_full");
  await env.DB.batch([
    env.DB.prepare(`INSERT INTO weplay_publishers(owner,token_hash,last_interaction,issued_at)
      SELECT ?,?,'public',? WHERE (SELECT COUNT(*) FROM weplay_public_publishers WHERE expires_at>?)<?
        AND (SELECT COUNT(*) FROM weplay_public_publishers WHERE expires_at>? AND source=?)<?
      ON CONFLICT(owner) DO NOTHING`).bind(owner,tokenHash,now,now,MAX_ACTIVE,now,source,SOURCE_GRANTS),
    env.DB.prepare(`INSERT INTO weplay_public_publishers(owner,expires_at,source)
      SELECT ?,?,? WHERE EXISTS(SELECT 1 FROM weplay_publishers WHERE owner=? AND token_hash=? AND last_interaction='public')
      ON CONFLICT(owner) DO UPDATE SET expires_at=excluded.expires_at`).bind(owner,now+PUBLIC_TTL,source,owner,tokenHash)
  ]);
  const created=await env.DB.prepare("SELECT expires_at FROM weplay_public_publishers WHERE owner=?").bind(owner).first();
  if(!created||created.expires_at<=now)throw new DirectoryRefusal(429);
  return {ok:true};
}

export async function expirePublicPublishers(env,now){
  await env.DB.prepare(`DELETE FROM weplay_publishers WHERE owner IN
    (SELECT owner FROM weplay_public_publishers WHERE expires_at<=?)`).bind(now).run();
}
