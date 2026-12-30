// Built-in Node APIs only. All credentials, challenges and requests are fixtures.
import { test } from "node:test";
import assert from "node:assert/strict";
import { createPublicKey, verify } from "node:crypto";
import { mkdtempSync, readFileSync, readdirSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { Gateway, device, endpoint } from "../integrations/openclaw-client/gateway.mjs";
import { headline, reviewView, verdict } from "../integrations/openclaw-client/reviews.mjs";
import { findLead, playerActions } from "../integrations/openclaw-client/actions.mjs";
import { sessionTag } from "../integrations/openclaw/identity.js";

test("clicking an older lead finds only its exact conversation across pages", async () => {
  const row={agentId:"atlas", key:"agent:atlas:main", sessionId:"original"};
  const target=sessionTag("west", row.agentId, row.key, row.sessionId);
  const page=async offset=>offset===0
    ? {sessions:[{...row,sessionId:"new"}],hasMore:true,nextOffset:60}
    : {sessions:[row],hasMore:true,nextOffset:60};
  assert.equal(await findLead("west",target,page),row);
  assert.equal(await findLead("east",target,page),undefined);
  assert.equal(await findLead("west",target.slice(0,8),page),undefined);
});

const url = endpoint("ws://127.0.0.1:18789");
const scopes = ["operator.read","operator.write"];

test("a run change during history refresh never replays the accepted instruction", async () => {
  const session = {agentId:"atlas", sessionKey:"agent:atlas:main", sessionId:"original", runId:"active"};
  const methods = ["sessions.steerTarget", "sessions.steerActive", "chat.history"];
  const calls = [];
  let errors = ["UNAVAILABLE"];
  const play = playerActions({
    hello:{auth:{role:"operator", scopes}, features:{methods}},
    async request(method, params) {
      calls.push({method, params});
      if (method === "sessions.steerTarget") return {target:session};
      if (method === "sessions.steerActive") return {status:"accepted"};
      if (errors.length) throw Object.assign(Error("read failed"), {code:errors.shift()});
      return {sessionId:session.sessionId};
    },
  }, {chat:true});
  assert.equal((await play.steer(session, "Check the reading", "one")).status, "accepted");
  assert.equal((await play.history(session)).sessionId, session.sessionId);
  assert.deepEqual(calls.map(c=>c.method), [...methods, "chat.history"]);
  assert.deepEqual(calls[2], calls[3]);

  for (const code of ["UNAVAILABLE", "FORBIDDEN"]) {
    calls.length = 0;
    errors = [code, code];
    await assert.rejects(play.history(session, "older"), {code});
    assert.equal(calls.length, code === "UNAVAILABLE" ? 2 : 1);
    assert.ok(calls.every(c=>c.method==="chat.history" && c.params.cursor==="older"));
  }
});

const challenge = {nonce:"local-test-only",ts:1000};
const client = {id:"gateway-client",mode:"ui",platform:"darwin"};
const temp = t => {
  const root = mkdtempSync(join(tmpdir(),"aw-gateway-"));
  t.after(()=>rmSync(root,{recursive:true,force:true}));
  return root;
};

test("cleartext is local only and URLs cannot smuggle a credential", () => {
  assert.equal(endpoint("ws://[::1]:9000"), "ws://[::1]:9000/");
  assert.equal(endpoint("wss://gateway.example/agent"), "wss://gateway.example/agent");
  for (const input of ["ws://gateway.example","ws://localhost.example","wss://user@host",
                       "ws://127.0.0.1?token=test","https://127.0.0.1","wss://host/#key"])
    assert.throws(()=>endpoint(input));
});

test("the proof signs the server timestamp, nonce and exact UI grant", t => {
  const root=temp(t), d=device(root,url,scopes);
  const proof=d.proof(client,challenge,"bootstrap");
  const key=createPublicKey({format:"jwk",key:{kty:"OKP",crv:"Ed25519",x:proof.publicKey}});
  const bytes=Buffer.from(["v3",proof.id,client.id,client.mode,"operator",scopes.join(","),
                           1000,"bootstrap",challenge.nonce,"darwin",""].join("|"));
  assert.ok(verify(null,bytes,key,Buffer.from(proof.signature,"base64url")));
  for (const ts of [null,undefined,NaN,-1,0.5,"0"])
    assert.throws(()=>d.proof(client,{nonce:"x",ts},""));
  assert.deepEqual(readdirSync(root),[]);
});

test("encrypted devices are bound to the endpoint and exact grant, and can be forgotten", t=>{
  const root=temp(t), pass="only a fixture passphrase";
  const d=device(root,url,scopes,pass);
  d.remember("sensitive-test-device-token");
  const dir=join(root,"gateway-devices");
  const text=readFileSync(join(dir,readdirSync(dir)[0]),"utf8");
  assert.doesNotMatch(text,/PRIVATE KEY|sensitive-test|passphrase/);
  assert.throws(()=>device(root,url,scopes,"another passphrase"),/unlock/);
  const loaded=device(root,url,scopes,pass);
  assert.equal(loaded.token,d.token);
  assert.equal(loaded.proof(client,challenge,"").id,d.proof(client,challenge,"").id);
  assert.equal(device(root,url,["operator.admin"],pass).token,"");
  assert.equal(device(root,"wss://other.example",scopes,pass).token,"");
  loaded.forget();
  assert.equal(device(root,url,scopes,pass).token,"");
});

test("pairing requests retain their review ID and rejected grants never become live", async t => {
  const root=temp(t), previous=globalThis.WebSocket;
  t.after(()=>{globalThis.WebSocket=previous;});
  let response, socket;
  globalThis.WebSocket=class extends EventTarget {
    constructor() {
      super();
      socket=this;
      queueMicrotask(()=>this.emit({type:"event",event:"connect.challenge",payload:challenge}));
    }
    emit(data) { this.dispatchEvent(new MessageEvent("message",{data:JSON.stringify(data)})); }
    send(line) {
      const {id,method,params}=JSON.parse(line);
      if (method!=="connect") return;
      assert.deepEqual(params.scopes,scopes);
      assert.equal(params.client.mode,"ui");
      assert.equal(params.device.signedAt,challenge.ts);
      this.emit({type:"res",id,...response});
    }
    close() {}
  };
  const d=device(root,url,scopes);
  response={ok:false,error:{details:{code:"PAIRING_REQUIRED",requestId:"test-request"}}};
  await assert.rejects(new Gateway(url,scopes,d).connect(),{requestId:"test-request"});
  const hello=auth=>({ok:true,payload:{type:"hello-ok",protocol:4,features:{methods:[]},
    auth:{role:"operator",scopes:auth,deviceToken:"test-only"}}});
  for(const grant of [["operator.read"], [...scopes,"operator.admin"]]) {
    response=hello(grant);
    await assert.rejects(new Gateway(url,scopes,d).connect(),/permissions/);
    assert.equal(d.token,"");
  }
  response=hello(scopes);
  const events=[];
  const c=await new Gateway(url,scopes,d,{event:k=>events.push(k)}).connect();
  assert.equal(d.token,"test-only");
  assert.equal(c.hello.auth.deviceToken,undefined);
  for (const seq of [1,3]) socket.emit({type:"event",event:"tick",seq});
  assert.deepEqual(events,["tick","gap","tick"]);
  const waiting=c.request("agents.list",{});
  c.close();
  await assert.rejects(waiting,/disconnect/);
});

function review(p,extra={}) {
  return reviewView({id:"review-123",status:"pending",createdAtMs:10000,expiresAtMs:50000,
    presentation:{kind:"plugin",allowedDecisions:["allow-once","deny"],...p},...extra},"Atlas");
}
test("human-readable evidence is distinct from technical details and empty fields",()=>{
  const view=review({title:"Compare readings",description:"Read three local files.",agentId:"atlas",
    detail:null,toolName:"compare",pluginId:"lab"},{reviewEvidence:'{"instrument":"West","files":3}'});
  assert.ok(view.allow && view.deny);
  assert.equal(view.title,"Atlas");
  assert.equal(view.rows[0].text,"Compare readings");
  assert.ok(view.rows.some(r=>r.title==="Evidence / Instrument" && r.text==="West"));
  assert.ok(view.details.some(r=>r.text==="review-123"));
  assert.doesNotMatch(JSON.stringify(view.rows),/review-123|null|allowedDecisions/);
  assert.equal(verdict({applied:false,approval:{decision:"deny"}}),"Already resolved. Denied.");
});
test("requests explain their effect and do not turn standing grants into a single-use button",()=>{
  const action=scope=>review({scope});
  assert.match(action({kind:"message-send",audience:"external",recipientCount:2,target:"Inbox"}).rows[0].text,
    /2 external recipients/);
  assert.match(action({kind:"payment",target:"Studio",amount:"24.90",currency:"USD"}).rows[0].text,
    /24.90 USD to Studio/);
  assert.match(action({kind:"external-post",visibility:"public",target:"News"}).rows[0].text,/public post/);
  const grant=action({kind:"standing-grant",automation:"nightly",command:"check",expiresInDays:10});
  assert.ok(grant.deny && !grant.allow);
  assert.equal(review({externalResolution:{label:"Review in app",decisions:["allow-once"]}}).allow,false);
  assert.equal(review({title:"Test"},{canDecide:false}).allow,false);
});
test("nested tool input reads as labeled evidence and keeps requester IDs in Details",()=>{
  const view=review({title:"Check the readings",description:'{"dataSource":"Observatory"}'},
    {turnActor:{id:"internal-contact",label:"Rae"},
     reviewEvidence:JSON.stringify({input:JSON.stringify({file_count:3,overwrite:false})})});
  assert.ok(view.rows.some(r=>r.title==="Requested by" && r.text==="Rae"));
  assert.ok(view.rows.some(r=>r.title==="Data source" && r.text==="Observatory"));
  assert.ok(view.rows.some(r=>r.title==="Evidence / Input / File count" && r.text==="3"));
  assert.ok(view.rows.some(r=>r.title==="Evidence / Input / Overwrite" && r.text==="No"));
  assert.ok(view.details.some(r=>r.text==="internal-contact"));
  assert.ok(view.rows.every(r=>!r.text.includes("{") && !r.text.includes("internal-contact")));
});
test("shell reviews retain the full command, warnings and readable control characters",()=>{
  assert.equal(headline({commandText:"git status --short"}),"Check the working tree");
  const command="git status && printf hello";
  const view=review({kind:"exec",commandText:command,warningText:"Check destination",host:"gateway"});
  assert.equal(view.rows[0].text,"Run a shell command");
  assert.ok(view.rows.some(r=>r.id==="command" && r.text===command));
  assert.ok(view.rows.some(r=>r.id==="warning"));
  assert.match(review({kind:"exec",commandText:"echo \u202e"}).rows[1].text,/\\u202e/);
});
