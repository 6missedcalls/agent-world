import { spawn } from "node:child_process";
import { isAbsolute } from "node:path";
import { buildJsonPluginConfigSchema, definePluginEntry } from "openclaw/plugin-sdk/plugin-entry";
import {
  isAgentLifecycleYieldedWaiting, resolveAgentRunLifecycleTerminalFacts,
} from "openclaw/plugin-sdk/agent-lifecycle";
import {
  isAcpSessionKey, isIncognitoSessionKey, isSubagentSessionKey, parseAgentSessionKey,
} from "openclaw/plugin-sdk/routing";
import manifest from "./openclaw.plugin.json" with { type: "json" };
import { digest, sessionTag } from "./identity.js";

const valid = (value) => typeof value === "string" && value.trim() && value.length <= 4096;
const absolute = (value) => valid(value) && isAbsolute(value);

// A gateway can outlive thousands of sessions. Keep only the recent associations.
function remember(map, key, value) {
  map.delete(key);
  if (map.size >= 1024) map.delete(map.keys().next().value);
  map.set(key, value);
}

function modelName(value) {
  const name = valid(value) && value.split("/").at(-1);
  return name && /^[a-zA-Z0-9_.-]{1,128}$/.test(name) ? name : undefined;
}

// A single writer preserves launch order, including back-to-back child start/stop.
// Never wait for SQLite in an agent callback or pass a command through the shell.
function writer(relay, stateDir) {
  let tail = Promise.resolve();
  let pending = 0;
  return {
    send(event) {
      if (pending >= 128) return;
      ++pending;
      tail = tail.then(() => new Promise((done) => {
        const child = spawn(relay, ["hook", "openclaw", "--state-dir", stateDir], {
          stdio: ["pipe", "ignore", "ignore"], windowsHide: true, timeout: 1500,
        });
        child.once("error", done);
        child.once("close", done);
        child.stdin.on("error", () => {});
        child.stdin.end(JSON.stringify(event));
      })).catch(() => {}).finally(() => { --pending; });
    },
    drain: () => tail,
  };
}

export default definePluginEntry({
  id: manifest.id,
  name: manifest.name,
  description: manifest.description,
  configSchema: buildJsonPluginConfigSchema(manifest.configSchema),
  register(api) {
    const { relay, stateDir, gatewayId, projects } = api.pluginConfig ?? {};
    if (!absolute(relay) || !absolute(stateDir) || !valid(gatewayId) || !projects) return;
    const output = writer(relay, stateDir);
    const parents = new Map();
    const children = new Map();
    const send = (parent, hook_event_name, agent_id, model) => {
      output.send({ hook_event_name, session_id: parent.id, cwd: parent.cwd, agent_id, model });
    };

    function parentFor(event, ctx = {}, create = false) {
      const sessionKey = event.sessionKey ?? ctx.sessionKey;
      const sessionId = event.sessionId ?? ctx.sessionId;
      if (!valid(sessionKey) || isIncognitoSessionKey(sessionKey) ||
          isSubagentSessionKey(sessionKey) || isAcpSessionKey(sessionKey)) return;
      const key = digest(sessionKey);
      const existing = parents.get(key);
      const parsedAgent = parseAgentSessionKey(sessionKey)?.agentId;
      const agent = event.agentId ?? ctx.agentId ?? parsedAgent ?? existing?.agent;
      if (!valid(agent) || (parsedAgent && agent !== parsedAgent) ||
          !Object.hasOwn(projects, agent) || !absolute(projects[agent])) return;
      if (existing && existing.agent === agent && sessionId == null) return existing;
      const id = sessionTag(gatewayId, agent, sessionKey, sessionId);
      if (!id) return;
      if (existing?.id === id) return existing;
      if (!create) return;
      if (existing) close(existing);
      const parent = { id, agent, cwd: projects[agent] };
      remember(parents, key, parent);
      return parent;
    }

    function close(parent) {
      for (const [key, worker] of children) {
        if (worker.parent === parent) children.delete(key);
      }
      send(parent, "session_end");
    }

    api.on("session_start", (event, ctx) => {
      const parent = parentFor(event, ctx, true);
      if (parent) send(parent, "session_start");
    });
    api.on("session_end", (event, ctx) => {
      const parent = parentFor(event, ctx);
      if (!parent) return;
      close(parent);
      parents.delete(digest(event.sessionKey ?? ctx.sessionKey));
    });

    api.agent.events.registerAgentEventSubscription({
      id: "island-activity", streams: ["lifecycle"], phases: ["start", "end", "error"],
      payload: "metadata",
      handle(event) {
        const { data, runId } = event;
        if (!valid(runId)) return;
        const parent = parentFor(event, {}, data.phase === "start");
        if (!parent) return;
        if (data.phase === "start") {
          if (parent.run === runId) return;
          parent.run = runId;
          parent.model = modelName(data.model);
          send(parent, "turn_start", undefined, parent.model);
          return;
        }
        // An attempt can fail before a fallback succeeds. A yielded parent is still waiting.
        if (parent.run !== runId || data.executionSettled !== true ||
            isAgentLifecycleYieldedWaiting(data)) return;
        const { reason } = resolveAgentRunLifecycleTerminalFacts({ phase: data.phase, data });
        parent.run = undefined;
        send(parent, reason === "completed" ? "turn_stop" :
          ["aborted", "cancelled", "superseded"].includes(reason) ? "turn_interrupted" : "turn_failed");
      },
    });

    api.on("model_call_started", (event, ctx) => {
      const parent = parentFor(event, ctx);
      const model = modelName(event.model);
      if (model && parent?.run && parent.run === event.runId && model !== parent.model) {
        parent.model = model;
        send(parent, "turn_start", undefined, model);
      }
    });
    api.on("run_stopped", (event) => {
      for (const { sessionKey } of event.sessions) {
        const parent = parents.get(digest(sessionKey));
        if (!parent?.run || !event.runIds.includes(parent.run)) continue;
        parent.run = undefined;
        send(parent, "turn_interrupted");
      }
    });
    api.on("subagent_spawned", (event, ctx) => {
      if (!valid(ctx.requesterSessionKey) || !valid(event.childSessionKey) || !valid(event.runId)) return;
      const parent = parents.get(digest(ctx.requesterSessionKey));
      if (!parent) return;
      const key = digest(event.childSessionKey);
      const id = digest(key, event.runId);
      const previous = children.get(key);
      if (previous?.id === id) return;
      if (previous) send(previous.parent, "subagent_stop", previous.id);
      remember(children, key, { id, parent });
      send(parent, "subagent_start", id, modelName(event.resolvedModel));
    });
    api.on("subagent_ended", (event) => {
      if (!valid(event.targetSessionKey)) return;
      const key = digest(event.targetSessionKey);
      const worker = children.get(key);
      if (!worker || (event.runId && worker.id !== digest(key, event.runId))) return;
      children.delete(key);
      send(worker.parent, "subagent_stop", worker.id);
    });
    api.on("gateway_stop", output.drain);
    api.lifecycle.registerRuntimeLifecycle({ id: "island-writer", dispose: output.drain });
  },
});
