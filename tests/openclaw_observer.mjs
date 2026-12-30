// Run with the released OpenClaw SDK available to the plugin. No Gateway or model.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdirSync, mkdtempSync, realpathSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { test } from "node:test";
import plugin from "../integrations/openclaw/index.js";
import { matchLead } from "../integrations/openclaw-client/actions.mjs";

const relay = resolve(process.argv[2]);
const root = realpathSync(mkdtempSync(join(tmpdir(), "agent-world-")));
const stateDir = join(root, "private state");
const cwd = join(root, "Observatory");
const sessionKey = "agent:main:telegram:private-user";
const sessionId = "private:session";
const runId = "private-run";
const route = { sessionKey, sessionId, agentId: "main" };
const childSessionKey = "agent:main:subagent:private-worker";
const cli = (command) => execFileSync(relay, [command, "--state-dir", stateDir], {encoding:"utf8"});

test("OpenClaw lifecycle metadata reaches the right island", async (t) => {
  t.after(() => rmSync(root, { recursive: true, force: true }));
  // Keep the fixture independent of a TMPDIR inside another checkout.
  mkdirSync(join(cwd, ".git"), {recursive:true});
  cli("init");
  let subscription, lifecycle;
  const hooks = new Map();
  const pluginConfig = { relay, stateDir, gatewayId:"local", projects:{ main:cwd } };
  assert.ok(plugin.configSchema.safeParse(pluginConfig).success);
  plugin.register({
    pluginConfig,
    on: (name, handler) => hooks.set(name, handler),
    agent: { events: { registerAgentEventSubscription: (sub) => { subscription = sub; } } },
    lifecycle: { registerRuntimeLifecycle: (events) => { lifecycle = events; } },
  });
  assert.deepEqual(subscription.streams, ["lifecycle"]);
  assert.equal(subscription.payload, "metadata");
  assert.deepEqual([...hooks.keys()].sort(), ["gateway_stop", "model_call_started", "run_stopped",
    "session_end", "session_start", "subagent_ended", "subagent_spawned"].sort());
  const emit = (name, event, ctx = {}) => hooks.get(name)(event, ctx);
  const tick = (phase, data = {}, overrides = {}) => subscription.handle({
    ...route, runId, stream:"lifecycle", data:{ phase, ...data }, ...overrides,
  });
  async function rows() {
    await lifecycle.dispose();
    const snapshot = cli("snapshot");
    assert.doesNotMatch(snapshot, /private-|private:|telegram|secret/);
    return JSON.parse(snapshot).agents;
  }

  emit("session_start", { sessionId, sessionKey }, {agentId:"main"});
  tick("start", { prompt:"secret" });
  tick("start", {}, {sessionKey:childSessionKey});
  tick("start", {}, {sessionKey:"agent:main:dashboard:incognito-secret"});
  tick("start", {}, {sessionKey:"agent:other:main",agentId:"other"});
  emit("model_call_started", {runId, model:"vendor/sample-model"}, route);
  const child = {childSessionKey, runId:"child", resolvedModel:"worker-model", label:"secret"};
  emit("subagent_spawned", child, {requesterSessionKey:sessionKey});
  emit("subagent_spawned", child, {requesterSessionKey:sessionKey});
  tick("error", {error:"secret", executionSettled:false});
  tick("end", {executionSettled:true}, {runId:"other-run"});
  tick("end", {executionSettled:true, yielded:true, livenessState:"paused", stopReason:"end_turn"});
  const agents = await rows();
  assert.equal(agents.length, 2);
  const [parent, worker] = agents;
  assert.equal(parent.provider, "openclaw");
  assert.equal(parent.status, "working");
  assert.equal(parent.model, "sample-model");
  assert.equal(parent.project, cwd);
  assert.equal(parent.session_id, worker.session_id);
  assert.equal(worker.status, "working");
  assert.equal(worker.model, "worker-model");
  assert.ok(worker.agent_id);
  const row = {agentId:"main", key:sessionKey, sessionId};
  assert.deepEqual(matchLead("local", parent, [row]), route);
  assert.equal(matchLead("local", worker, [row]), undefined);
  assert.equal(matchLead("different", parent, [row]), undefined);
  assert.equal(matchLead("local", parent, [row, row]), undefined);
  assert.equal(matchLead("local", parent, [{...row, sessionId:"replacement"}]), undefined);
  assert.equal(matchLead("local", parent, [{...row, agentId:"other"}]), undefined);

  emit("subagent_ended", {targetSessionKey:childSessionKey, runId:"old"});
  assert.equal((await rows())[1].status, "working");
  emit("subagent_ended", {targetSessionKey:childSessionKey, runId:"child"});
  tick("end", {executionSettled:true});
  assert.deepEqual((await rows()).map(a => a.status), ["idle", "ended"]);
  tick("start");
  emit("run_stopped", {sessions:[route], runIds:[runId]});
  tick("error", {executionSettled:true});
  assert.equal((await rows())[0].last_event, "turn_interrupted");
  tick("start");
  tick("error", {executionSettled:true});
  assert.equal((await rows())[0].last_event, "turn_failed");
  emit("session_end", route);
  tick("start", {}, {sessionId:"replacement"});
  emit("session_end", route);
  await emit("gateway_stop", {});
  assert.deepEqual((await rows()).map(a => a.status).sort(), ["ended", "ended", "working"]);
});
