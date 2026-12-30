// A paired Gateway client owns the connection,
// secrets, grants and reconnects. Rebuild these actions after each hello-ok.
import { isDeepStrictEqual } from "node:util";
import { setTimeout as delay } from "node:timers/promises";
import { sessionTag } from "../openclaw/identity.js";

// Resolve an observed lead against fresh sessions visible to the paired user.
// An old hook, a worker or an ambiguous match cannot become a send target.
export function matchLead(gatewayId, avatar, sessions) {
  if (avatar.provider !== "openclaw" || avatar.agent_id || !avatar.session_id) return;
  const matches = sessions.filter(row =>
    sessionTag(gatewayId, row.agentId, row.key, row.sessionId) === avatar.session_id);
  if (matches.length !== 1) return;
  const { agentId, key, sessionId } = matches[0];
  return { agentId, sessionKey: key, sessionId };
}

// An island may still be displaying a session older than the first page.
// Look it up without loading the full Gateway history into the game window.
export async function findLead(gatewayId, id, readPage) {
  const avatar = {provider:"openclaw", session_id:id};
  let offset = 0;
  for (;;) {
    const page = await readPage(offset);
    const match = matchLead(gatewayId, avatar, page.sessions);
    if (match) return page.sessions.find(r => r.key === match.sessionKey &&
      r.sessionId === match.sessionId && r.agentId === match.agentId);
    if (!page.hasMore || !Number.isSafeInteger(page.nextOffset) || page.nextOffset <= offset) return;
    offset = page.nextOffset;
  }
}

function required(value) {
  if (typeof value !== "string" || !value.trim()) throw new Error("Missing target or input");
  return value;
}

function route(session) {
  return { agentId: required(session.agentId), sessionKey: required(session.sessionKey) };
}

function activeRun(session) {
  return { ...route(session), sessionId: required(session.sessionId), runId: required(session.runId) };
}

function gatewayCall(connection, scopes) {
  const { hello } = connection;
  if (hello?.auth?.role !== "operator" ||
      !scopes.every(scope => hello.auth.scopes?.includes(scope))) {
    throw new Error("OpenClaw did not grant the selected access");
  }
  const methods = new Set(hello.features.methods);
  return (method, params) => {
    if (!methods.has(method)) throw new Error("Unsupported OpenClaw action: " + method);
    return connection.request(method, params);
  };
}

// Do not use the administrator connection for ordinary work. No raw RPC method
// selector is exposed to views, chat content, or the activity hook.
export function playerActions(connection, { chat = false, approvals = false } = {}) {
  if (!chat && !approvals) return Object.freeze({});
  if (connection.hello?.auth?.scopes?.includes("operator.admin"))
    throw new Error("Use a separate non-admin connection for play");
  const call = gatewayCall(connection, [
    ...(chat ? ["operator.read", "operator.write"] : []),
    ...(approvals ? ["operator.approvals"] : []),
  ]);
  const actions = {};
  if (chat) Object.assign(actions, {
    agents: () => call("agents.list", {}),
    sessions: () => call("sessions.subscribe", { limit: 60, includeMessageBodies: false }),
    page: offset => call("sessions.list", { offset, limit:60, excludeSystem:true }),
    newChat: (agentId, key) => call("sessions.create", {
      agentId: required(agentId), idempotencyKey: required(key),
    }),
    watch: (session) => call("sessions.messages.subscribe", {
      key: required(session.sessionKey), agentId: required(session.agentId),
      ...(approvals ? { includeApprovals: true } : {}),
    }),
    unwatch: (session) => call("sessions.messages.unsubscribe", {
      key: required(session.sessionKey), agentId: required(session.agentId),
    }),
    async history(session, cursor) {
      const params = {...route(session), limit:60, ...(cursor ? {cursor} : {})};
      try {
        return await call("chat.history", params);
      } catch (error) {
        // A run can finish during a read just after a successful action.
        // Retry only that read, on the same connection and page.
        if (error.code !== "UNAVAILABLE") throw error;
        await delay(150);
        try {
          return await call("chat.history", params);
        } catch (retry) {
          if (retry.code === "UNAVAILABLE")
            throw Object.assign(Error("Chat history is unavailable. Refresh to see the latest run."), {code:retry.code});
          throw retry;
        }
      }
    },
    target: session => call("sessions.steerTarget", route(session)),
    send(session, message, key) {
      // Keep the composer for ordinary prompts. Never send a slash command
      // or implicitly interrupt the run. Reuse the same key for an uncertain retry.
      if (required(message).trimStart().startsWith("/")) throw new Error("Use OpenClaw for commands");
      if (!connection.hello.features.capabilities?.includes("chat-input-custody-v1"))
        throw new Error("Gateway cannot verify queued input");
      return call("chat.send", {
        ...route(session), expectedSessionId: required(session.sessionId), message,
        idempotencyKey: required(key), queueMode: "followup", deliver: false,
      });
    },
    async steer(session, message, key) {
      const target = activeRun(session);
      const request = { ...target, message: required(message), idempotencyKey: required(key) };
      const current = await call("sessions.steerTarget", route(target));
      if (current.target?.sessionId !== target.sessionId || current.target.runId !== target.runId)
        throw new Error("The selected run changed");
      return call("sessions.steerActive", request);
    },
    stop: (session) => call("chat.abort", activeRun(session)),
  });
  if (approvals) {
    const review = async id => {
      const {approval, reviewEvidence} = await call("approval.get", {
        id: required(id), includeReviewEvidence: true,
      });
      if (!approval || approval.id !== id) throw Error("Refresh the approval before deciding");
      return reviewEvidence == null ? approval : {...approval, reviewEvidence};
    };
    Object.assign(actions, {
      pendingExec: () => call("exec.approval.list", {}),
      pendingPlugin: () => call("plugin.approval.list", {}),
      review,
      async decide(shown, decision) {
        const { id, presentation } = shown;
        const { kind } = presentation;
        if (!["allow-once", "deny"].includes(decision) || !["exec", "plugin"].includes(kind))
          throw new Error("Use OpenClaw for this decision");
        const fresh = await review(id);
        if (fresh?.status !== "pending" || fresh.canDecide === false ||
            !Number.isFinite(fresh.expiresAtMs) || fresh.expiresAtMs <= Date.now() ||
            !isDeepStrictEqual(fresh, shown) || !fresh.presentation.allowedDecisions.includes(decision))
          throw new Error("Refresh the approval before deciding");
        // Another reviewer may win the race. Show the returned decision and applied flag.
        return call("approval.resolve", { id, kind, decision });
      },
    });
  }
  return Object.freeze(actions);
}

// Keep this narrow interface in a separately authorized helper. The admin
// credential itself can also change settings and must stay outside the game.
export function agentActions(adminConnection) {
  const call = gatewayCall(adminConnection, ["operator.admin"]);
  return Object.freeze({
    create: name => call("agents.create", { name: required(name) }),
    rename: (agentId, name) => call("agents.update", { agentId: required(agentId), name: required(name) }),
    remove(agentId, confirmedId) {
      if (required(agentId) !== confirmedId) throw new Error("Confirm the selected agent");
      return call("agents.delete", { agentId, deleteFiles: false });
    },
  });
}
