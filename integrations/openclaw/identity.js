import { createHash } from "node:crypto";

export function digest(...parts) {
  return createHash("sha256").update(JSON.stringify(parts)).digest("hex");
}

// Both the observer and a paired client can compute this value independently.
// Never use the short ID painted in the game to address a conversation.
export function sessionTag(gatewayId, agentId, sessionKey, sessionId) {
  const parts = [gatewayId, agentId, sessionKey, sessionId];
  if (parts.every(part => typeof part === "string" && part.trim() && part.length <= 4096))
    return digest(...parts);
}
