// Exercise the command boundary offline against OpenClaw's published parameter schemas.
import assert from "node:assert/strict";
import { test } from "node:test";
import * as schema from "@openclaw/gateway-protocol/schema";
import { Check } from "typebox/value";
import { agentActions, playerActions } from "../integrations/openclaw-client/actions.mjs";

const methods = [
  "agents.list", "agents.create", "agents.update", "agents.delete", "sessions.subscribe", "sessions.list",
  "sessions.create", "sessions.messages.subscribe", "sessions.messages.unsubscribe",
  "chat.history", "chat.send", "sessions.steerTarget", "sessions.steerActive", "chat.abort",
  "exec.approval.list", "plugin.approval.list", "approval.get", "approval.resolve",
];
const chat = ["operator.read", "operator.write"];
const approvals = ["operator.approvals"];
const admin = ["operator.admin"];
const selection = {agentId:"writer", sessionKey:"agent:writer:main", sessionId:"session-A", runId:"run-A"};

function mock(scopes) {
  return {
    hello:{auth:{role:"operator", scopes}, features:{methods, capabilities:["chat-input-custody-v1"]}},
    calls:[], responses:{},
    request(method, params) {
      const name = method.split(".").map(word => word[0].toUpperCase() + word.slice(1)).join("");
      if (method.endsWith(".approval.list")) assert.deepEqual(params, {});
      else assert.ok(Check(schema[name + "ParamsSchema"], params), method + " failed schema check");
      this.calls.push({method, params});
      return this.responses[method];
    },
  };
}

test("watch-only never opens a client, ordinary actions exclude admin and settings", () => {
  assert.deepEqual(playerActions(null), {});
  assert.throws(() => playerActions(mock(chat), {approvals:true}));
  assert.throws(() => playerActions(mock([...chat, ...admin]), {chat:true}));
  assert.throws(() => agentActions(mock(chat)));
  const play = playerActions(mock(chat), {chat:true});
  assert.equal(play.remove, undefined);
  assert.equal(play.decide, undefined);
  assert.equal(play.request, undefined);
  assert.throws(() => play.send(selection, " /config set ...", "key"));
  const connection = mock(admin);
  const roster = agentActions(connection);
  assert.deepEqual(Object.keys(roster), ["create", "rename", "remove"]);
  roster.create("Writer");
  roster.rename("writer", "Editor");
  assert.throws(() => roster.remove("writer", "another"));
  roster.remove("writer", "writer");
  assert.deepEqual(connection.calls.map(c => c.method), ["agents.create", "agents.update", "agents.delete"]);
  assert.deepEqual(connection.calls.at(-1).params, {agentId:"writer", deleteFiles:false});
});

test("steering must address the displayed run, even after reconnect or reset", async () => {
  const connection = mock([...chat, ...approvals]);
  const play = playerActions(connection, {chat:true, approvals:true});
  play.agents();
  play.sessions();
  play.page(60);
  play.newChat("writer", "chat-1");
  play.watch(selection);
  play.history(selection);
  play.send(selection, "Review the draft", "input-1");
  assert.deepEqual(connection.calls.at(-1).params, {
    agentId:"writer", sessionKey:selection.sessionKey, message:"Review the draft",
    expectedSessionId:selection.sessionId, queueMode:"followup", deliver:false, idempotencyKey:"input-1",
  });
  for (const target of [null, {...selection, sessionId:"new"}, {...selection, runId:"new"}]) {
    connection.responses["sessions.steerTarget"] = {target};
    await assert.rejects(play.steer(selection, "Check section two", "steer-1"), /changed/);
    assert.equal(connection.calls.at(-1).method, "sessions.steerTarget");
  }
  connection.responses["sessions.steerTarget"] = {target:selection};
  connection.responses["sessions.steerActive"] = {status:"indeterminate"};
  assert.equal((await play.steer(selection, "Check section two", "steer-1")).status, "indeterminate");
  assert.deepEqual(connection.calls.at(-1).params, {...selection, message:"Check section two", idempotencyKey:"steer-1"});
  assert.throws(() => play.stop({...selection, runId:""}));
  play.stop(selection);
  assert.deepEqual(connection.calls.at(-1), {method:"chat.abort", params:selection});
  play.unwatch(selection);
  const older = mock(chat);
  older.hello.features = {methods:["chat.send"]};
  const limited = playerActions(older, {chat:true});
  await assert.rejects(limited.steer(selection, "update", "key"));
  assert.throws(() => limited.send(selection, "message", "key"));
  assert.equal(older.calls.length, 0);
});

test("approvals are explicit, single-use and checked against the fresh request", async () => {
  const connection = mock(approvals);
  const play = playerActions(connection, {approvals:true});
  play.pendingExec();
  play.pendingPlugin();
  for (const kind of ["exec", "plugin"]) {
    const pending = {id:"approval-1", status:"pending", expiresAtMs:Date.now()+60000,
      presentation:{kind, allowedDecisions:["allow-once", "deny"]}};
    connection.responses["approval.get"] = {approval:pending};
    const shown = await play.review("approval-1");
    await assert.rejects(play.decide(shown, "allow-always"));
    for (const change of [{status:"resolved"}, {expiresAtMs:0}, {canDecide:false}, {id:"different"}]) {
      connection.responses["approval.get"] = {approval:{...pending, ...change}};
      await assert.rejects(play.decide(shown, "allow-once"));
      assert.equal(connection.calls.at(-1).method, "approval.get");
    }
    connection.responses["approval.get"] = {approval:pending};
    connection.responses["approval.get"].reviewEvidence = "First version";
    const first = await play.review(pending.id);
    connection.responses["approval.get"].reviewEvidence = "Revised version";
    await assert.rejects(play.decide(first, "allow-once"), /Refresh/);
    connection.responses["approval.get"] = {approval:pending};
    connection.responses["approval.resolve"] = {applied:false, approval:{decision:"deny"}};
    const result = await play.decide(shown, "allow-once");
    assert.deepEqual(connection.calls.at(-1), {
      method:"approval.resolve", params:{id:"approval-1", kind, decision:"allow-once"},
    });
    assert.equal(result.applied, false);
    assert.equal(result.approval.decision, "deny");
  }
});
