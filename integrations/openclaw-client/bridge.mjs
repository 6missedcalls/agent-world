// One helper per privilege level. No listener, project code, provider profile,
// shell command parser, or arbitrary Gateway RPC is exposed by the pipe.
import { headline, reviewView, verdict } from "./reviews.mjs";
import { randomUUID } from "node:crypto";
import { createInterface } from "node:readline";
import { agentActions, findLead, playerActions } from "./actions.mjs";
import { device, endpoint, Gateway } from "./gateway.mjs";
import { sessionTag } from "../openclaw/identity.js";

const [, , mode, state] = process.argv;
if (!state || !["manage", "play"].includes(mode)) process.exit(2);
const management = mode === "manage";
const send = (type, props = {}) => process.stdout.write(JSON.stringify({type, ...props}) + "\n");
const report = err => send("error", {text:String(err.message).slice(0,240)});
const need = (ok, message = "Selection changed. Refresh and try again.") => { if (!ok) throw Error(message); };
const display = (value, n=160) => String(value ?? "").replace(/[\x00-\x1f\x7f\u202a-\u202e\u2066-\u2069]/g," ").slice(0,n);

let profile, connection, actions, retry, refresh, attempts = 0, pending, sequence = Promise.resolve();
let liveText = "", liveSequence = -1, forbiddenSteer = false;
let agents = [], sessions = new Map(), selected, reviewed, lastRun, older, browsing, pendingRows = [], pages = 1;
const current = c => need(c && connection === c, "Connection changed. Check the latest state.");
function enqueue(task) {
  sequence = sequence.then(task).catch(report);
}
function reset() {
  clearTimeout(refresh);
  refresh = undefined;
  liveText = "";
  liveSequence = -1;
  forbiddenSteer = false;
  clearTimeout(retry);
  const c = connection;
  connection = actions = selected = reviewed = lastRun = older = browsing = undefined;
  sessions.clear();
  agents = [];
  pages = 1;
  pendingRows = [];
  c?.close();
}

function invalidate() {
  if (refresh || !actions) return;
  refresh = setTimeout(() => {
    enqueue(async () => {
      try { if (actions) await sync(); }
      finally { refresh = undefined; }
    });
  }, 300);
}

async function open() {
  reset();
  send("state",{status:"connecting"});
  const p = profile;
  const c = connection = new Gateway(p.url, p.scopes, p.identity, {
    event(name, data) {
      if (c !== connection) return;
      if (name === "chat" && data?.state === "delta" && selected && lastRun && !browsing &&
          data.runId === lastRun && data.sessionKey === selected.sessionKey &&
          data.agentId === selected.agentId && data.seq > liveSequence) {
        liveSequence = data.seq;
        liveText = (textOf(data.message ?? {}) || liveText + (data.deltaText ?? "")).slice(0,48000);
        if (liveText) send("partial", {id:selected.id,run:lastRun,text:liveText});
      }
      if (name === "gap" || name.includes("approval.") || name === "sessions.changed" ||
          name === "session.message" || name === "agents.changed" ||
          (name === "chat" && data?.state !== "delta") ||
          (name === "agent" && data?.stream === "lifecycle")) invalidate();
    },
    lost() {
      if (connection !== c) return;
      reset();
      send("state", {status:"lost", text:"Connection interrupted. Select the chat again after reconnecting."});
      if (p.identity.token && attempts++ < 4)
        retry = setTimeout(() => { if (profile === p && !connection) enqueue(open); }, 1700 * attempts);
    },
  });
  try {
    await c.connect(p.token);
    current(c);
    actions = management ? agentActions(c) : playerActions(c, p);
    p.token = "";
    attempts = 0;
  } catch (error) {
    if (connection !== c) return;
    reset();
    const request = error.requestId;
    if (!request) p.token = "";
    send("state", {status:request ? "pairing" : "failed", text:error.message, request});
    return;
  }
  send("state", {status:"connected", chat:p.chat, approvals:p.approvals, saved:p.saved && !!p.identity.token});
  if (p.chat) await actions.sessions();
  await sync();
}

function rowFor(row) {
  const {agentId, key, sessionId} = row;
  const id = sessionTag(profile.gatewayId, agentId, key, sessionId);
  if (!id || !agents.some(a => a.id === agentId)) return;
  const title = row.label || row.title || row.displayName || ("Chat " + id.slice(0,8));
  return {id, title:display(title), sessionKey:key, sessionId, agentId};
}

async function roster() {
  const c = connection;
  const data = management ? await c.request("agents.list", {}) : await actions.agents();
  current(c);
  const items = data.agents.filter(a => a.id && !a.system && a.kind !== "system" && a.id !== "system");
  agents = items.map(a => ({id:a.id, title:display(a.name || a.identity?.name || a.id)}));
  const next = new Map();
  let more = false;
  if (!management) {
    let offset = 0;
    for (let i=0; i<pages; ++i) {
      const page = await actions.page(offset);
      current(c);
      for (const row of page.sessions) {
        const item = rowFor(row);
        if (item) next.set(item.id, item);
      }
      more = page.hasMore === true && Number.isSafeInteger(page.nextOffset) && page.nextOffset > offset;
      if (!more) break;
      offset = page.nextOffset;
    }
    sessions = next;
  }
  send("roster", {agents, more, sessions:[...next.values()].map(({id, title, agentId}) => ({id,title,agentId}))});
}

function textOf(message) {
  if (typeof message.content === "string") return message.content;
  if (!Array.isArray(message.content)) return "";
  return message.content.filter(c=>c?.type === "text").map(c=>c.text).join("\n");
}
async function history(opened = false, cursor = "") {
  const c = connection, s = selected;
  const result = await actions.history(s, cursor);
  current(c);
  if (result.sessionId !== s.sessionId || result.sessionKey !== s.sessionKey) {
    selected = lastRun = undefined;
    send("closed", {text:"The chat was replaced. Select it again."});
    return;
  }
  older = result.olderCursor;
  browsing = !!cursor;
  const runs = browsing ? [] : result.sessionInfo?.activeRunIds ?? [];
  const previous = lastRun;
  lastRun = runs.length === 1 ? runs[0] : "";
  if (lastRun !== previous) { liveText = ""; liveSequence = -1; }
  let steer = false;
  if (lastRun && !forbiddenSteer) {
    try {
      const {target} = await actions.target(s);
      steer = target?.sessionId === s.sessionId && target.runId === lastRun;
    } catch (e) {
      // Shared owners can stop their run but may lack personal steering rights.
      forbiddenSteer = e.code === "FORBIDDEN";
    }
    current(c);
  }
  const messages = result.messages.filter(m=>["user","assistant"].includes(m.role))
    .map(m => ({title:m.role, text:textOf(m)})).filter(m => m.text);
  let total = 0;
  for (let i=messages.length-1; i>=0; --i) {
    if (messages[i].text.length > 48000) messages[i].text = messages[i].text.slice(0,48000) + "\n[Clipped]";
    total += messages[i].text.length;
    if (total > 160000) { messages.splice(0,i+1); break; }
  }
  send("history", {id:s.id, text:liveText, opened, browsing, model:display(result.sessionInfo?.model ?? result.defaults?.model,120), agentId:s.agentId, title:s.title, run:lastRun, steer, messages,
    multiple:runs.length > 1, queued:!!result.pendingInputs?.length, older:!!older, clipped:total>160000});
}

async function approvals() {
  const c = connection;
  const rows = (await Promise.all([actions.pendingExec(), actions.pendingPlugin()])).flat();
  current(c);
  pendingRows = rows.filter(r=>r.expiresAtMs>Date.now());
  if (reviewed && !pendingRows.some(r=>r.id===reviewed.id)) reviewed = undefined;
  send("pending", {rows:pendingRows.map(({id,request:r})=>({
    id, title:display(headline(r)), agentId:display(agents.find(a=>a.id===r.agentId)?.title || r.agentId || r.host || r.pluginId),
  }))});
}

async function sync() {
  if (profile.approvals) await approvals();
  if (profile.chat || management) await roster();
  if (selected && !browsing) await history();
}

async function select(row, wantedId) {
  const c = connection;
  const previous = selected;
  lastRun = selected = undefined;
  if (previous) await actions.unwatch(previous);
  current(c);
  if (!row && wantedId) {
    const found = await findLead(profile.gatewayId, wantedId, offset => actions.page(offset));
    current(c);
    if (found) row = rowFor(found);
  }
  need(row, "Chat unavailable. Check your Gateway ID and session access.");
  await actions.watch(row);
  current(c);
  selected = row;
  await history(true);
}

function receipt(text, op, extras = {}) {
  send("receipt", {text, op, ...extras});
}

async function perform(q) {
  const {op, id, text} = q;
  if (op === "connect") {
    need(!connection, "Disconnect first.");
    const url = endpoint(q.url);
    const chat = !management && q.chat === true;
    const approvals = !management && q.approvals === true;
    const scopes = management ? ["operator.admin"] : [
      ...(chat ? ["operator.read","operator.write"] : []), ...(approvals ? ["operator.approvals"] : []),
    ];
    need(scopes.length, "Select access first.");
    profile = {url, chat, approvals, scopes, gatewayId:q.gatewayId || "local", token:q.token,
      saved:!!q.pass, identity:device(state, url, scopes, q.pass)};
    attempts = 0;
    return open();
  }
  if (op === "close" || op === "forget") {
    reset();
    if (op === "forget") profile?.identity.forget();
    profile = pending = undefined;
    send("state",{status:"offline"});
    return;
  }
  if (op === "retry") {
    need(profile && !connection);
    return open();
  }
  const c = connection, a = actions;
  need(a, "Connect to OpenClaw first.");
  if (op === "refresh") return sync();
  if (management) {
    const target = agents.find(x=>x.id===id);
    if (op === "create") await a.create(text);
    else if (op === "rename" && target) await a.rename(id,text);
    else if (op === "remove" && target && target.title === q.title) await a.remove(id,text);
    else throw Error("Review the selected agent first.");
    current(c);
    receipt(op==="create" ? "Agent created." : op==="rename" ? "Agent renamed." : "Agent removed. Files kept.", op);
    return roster();
  }
  if (op === "review" && profile.approvals) {
    need(pendingRows.some(r=>r.id===id));
    const row = await a.review(id);
    current(c);
    need(row?.status === "pending" && row.expiresAtMs>Date.now());
    const view = reviewView(row, agents.find(a=>a.id===row.presentation.agentId)?.title);
    reviewed = row;
    send("review", view);
    return;
  }
  if (op === "decide" && profile.approvals) {
    need(reviewed?.id === id && reviewed);
    const view = reviewView(reviewed);
    need((text==="allow-once" && view.allow) || (text==="deny" && view.deny), "Review in OpenClaw.");
    const result = await a.decide(reviewed, text);
    current(c);
    reviewed = undefined;
    receipt(verdict(result),op);
    return approvals();
  }
  need(profile.chat, "Enable chats to use this action.");
  if (op === "more") { pages++; return roster(); }
  if (op === "select") {
    // An island can outlive the first roster page. Only a complete tag may
    // select it. Re-read the authoritative history before revealing a draft.
    return select(sessions.get(id), id);
  }
  if (op === "leave") {
    const s = selected;
    selected = lastRun = undefined;
    if (s) await a.unwatch(s);
    return;
  }
  if (op === "new") {
    need(agents.some(agent=>agent.id===id));
    const signature = JSON.stringify(["new",id]);
    if (pending?.signature !== signature) pending = {signature,key:randomUUID()};
    const result = await a.newChat(id,pending.key);
    pending = undefined;
    current(c);
    await roster();
    const row = rowFor({...result, agentId:id});
    need(row,"Open the new chat from the list.");
    return select(row);
  }
  need(selected && id===selected.id);
  if (op === "older") { need(older); return history(false, older); }
  if (op === "latest") return history();
  need(!browsing, "Return to the latest messages before sending.");
  if (op === "stop" || op === "steer") need(lastRun && lastRun===q.run,"The active run changed.");
  const session = {...selected, runId:lastRun};
  if (op === "stop") {
    const result = await a.stop(session);
    current(c);
    receipt(result.aborted ? "Stopped the selected run." : "Run no longer active.",op);
  } else if (op === "send" || op === "steer") {
    need(typeof text === "string" && text.length <= 24000);
    const signature = JSON.stringify([op,id,q.run,text]);
    if (pending?.signature !== signature) pending = {signature,key:randomUUID()};
    const result = await a[op](session, text, pending.key);
    current(c);
    const accepted = op==="steer" ? result.status==="accepted" :
      ["started","queued","accepted","ok","in_progress","delivered"].includes(result.status);
    if (accepted) pending = undefined;
    const outcome = result.status==="indeterminate" ? "No confirmation. Check this chat before retrying." :
      (op==="steer" ? "Steer " : "Prompt ") + display(result.status || "unconfirmed").replaceAll("_"," ");
    receipt(outcome,op,{accepted,id});
  } else throw Error("Unsupported action.");
  await history();
}

const input = createInterface({input:process.stdin});
input.on("line", line => {
  enqueue(async () => {
    try { await perform(JSON.parse(line)); }
    catch (error) { report(error); }
    finally { send("done"); }
  });
});
input.on("close", () => {reset(); process.exit(0);});
setInterval(() => { if (actions) invalidate(); }, 15000).unref();
send("state",{status:"ready"});
