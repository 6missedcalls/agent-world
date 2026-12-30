// Node 22.15+ has a native WebSocket. Keep the device proof and token in this
// process. The window communicates on private stdin/stdout pipes only.
import { createCipheriv, createDecipheriv, createHash, createPrivateKey, createPublicKey,
  generateKeyPairSync, randomBytes, randomUUID, scryptSync, sign } from "node:crypto";
import { mkdirSync, readFileSync, renameSync, writeFileSync, rmSync } from "node:fs";
import { join } from "node:path";

export function endpoint(value) {
  let url;
  try { url = new URL(value); } catch { throw Error("Enter a WebSocket URL."); }
  const local = ["127.0.0.1", "localhost", "[::1]"].includes(url.hostname);
  if ((url.protocol !== "wss:" && !(local && url.protocol === "ws:")) ||
      url.username || url.password || url.search || url.hash)
    throw Error("Use wss:// or a loopback ws:// address without credentials.");
  return url.href;
}

const sha = value => createHash("sha256").update(value).digest("hex");
const unpack = v => Buffer.from(v, "base64url");
const pack = b => b.toString("base64url");

// An empty passphrase means memory only. Each set of requested grants has
// its own identity, including a separate key for the management helper.
export function device(state, url, scopes, password = "") {
  const binding = Buffer.from(JSON.stringify(["aw-1", url, [...scopes].sort()]));
  const dir = join(state, "gateway-devices");
  const file = join(dir, sha(binding) + ".json");
  let saved, salt, key;
  if (password) {
    if (password.length < 12) throw Error("Use at least 12 characters for the local passphrase.");
    let box;
    try { box = JSON.parse(readFileSync(file, "utf8")); }
    catch (e) { if (e.code !== "ENOENT") throw Error("Cannot read the saved pairing."); }
    try {
      salt = box ? unpack(box.salt) : randomBytes(16);
      key = scryptSync(password, salt, 32, {N:131072, maxmem:192 * 1024 * 1024});
      if (box) {
        const cipher = createDecipheriv("aes-256-gcm", key, unpack(box.iv));
        cipher.setAAD(binding);
        cipher.setAuthTag(unpack(box.tag));
        saved = JSON.parse(Buffer.concat([cipher.update(unpack(box.data)), cipher.final()]));
      }
    } catch { throw Error("Cannot unlock the saved pairing. Check the local passphrase."); }
  }
  const secret = saved ? createPrivateKey(saved.pem) : generateKeyPairSync("ed25519").privateKey;
  const bytes = unpack(createPublicKey(secret).export({format:"jwk"}).x);
  const id = sha(bytes);
  function persist(token) {
    if (!key) return;
    const iv = randomBytes(12);
    const cipher = createCipheriv("aes-256-gcm", key, iv);
    cipher.setAAD(binding);
    const pem = secret.export({format:"pem", type:"pkcs8"});
    const data = Buffer.concat([cipher.update(JSON.stringify({pem, token})), cipher.final()]);
    const temp = file + "." + randomUUID();
    try {
      mkdirSync(dir, {recursive:true, mode:0o700});
      writeFileSync(temp, JSON.stringify({salt:pack(salt), iv:pack(iv), tag:pack(cipher.getAuthTag()), data:pack(data)}),
        {mode:0o600, flag:"wx"});
      renameSync(temp, file);
    } catch { throw Error("Could not save the encrypted pairing."); }
    finally { rmSync(temp, {force:true}); }
  }
  if (!saved) persist("");
  return {
    token: saved?.token ?? "",
    remember(token) {
      if (token && token !== this.token) {
        persist(token);
        this.token = token;
      }
    },
    forget() { if (key) rmSync(file, {force:true}); this.token = ""; },
    proof(client, {nonce, ts}, token) {
      if (!Number.isSafeInteger(ts) || ts < 0 || typeof nonce !== "string" || !nonce)
        throw Error("Invalid Gateway challenge.");
      const data = ["v3", id, client.id, client.mode, "operator", scopes.join(","), ts,
        token, nonce, client.platform, ""].join("|");
      return {id, publicKey:pack(bytes), signature:pack(sign(null, Buffer.from(data), secret)), signedAt:ts, nonce};
    },
  };
}

function rpcFailure(error) {
  const details = error?.details ?? {};
  const code = String(details.code || error?.code || "REJECTED").replace(/[^A-Z_0-9]/g, "").slice(0,64);
  const requestId = details.requestId;
  if (typeof requestId === "string" && /^[a-z0-9-]{1,128}$/i.test(requestId)) {
    return Object.assign(Error("Approve in OpenClaw, then retry pairing."), {requestId, code});
  }
  // Do not forward arbitrary server error text to the window.
  return Object.assign(Error("OpenClaw declined the request (" + code + ")."), {code});
}

export class Gateway {
  #pending = new Map();
  #socket;
  #last = 0;
  #timer;
  #closed = false;
  #ready = false;
  constructor(url, scopes, identity, {event = () => {}, lost = () => {}} = {}) {
    this.url = endpoint(url);
    this.scopes = scopes;
    this.identity = identity;
    this.event = event;
    this.lost = lost;
  }

  async connect(bootstrap = "") {
    if (this.#socket || this.#closed) throw Error("Start a new connection.");
    const admin = this.scopes.includes("operator.admin");
    const socket = this.#socket = new WebSocket(this.url);
    const client = {id:"gateway-client", displayName:admin ? "Agent World management" : "Agent World",
      mode:"ui", version:"1.0.0", platform:process.platform};
    const token = bootstrap || this.identity.token;
    const auth = !token ? {} : bootstrap ? {token} : {token, deviceToken:token};
    const caps = ["session-scoped-events", "roster-message-bodies-optional"];
    if (this.scopes.includes("operator.approvals")) caps.push("approvals", "exec-approvals", "plugin-approvals");
    const failure = () => this.close();
    try {
      const challenge = await new Promise((resolve, reject) => {
        this.rejectChallenge = reject;
        this.#timer = setTimeout(failure, 12000);
        socket.addEventListener("error", failure);
        socket.addEventListener("close", failure);
        socket.addEventListener("message", ({data}) => {
          if (this.#closed) return;
          try {
            if (typeof data !== "string" || data.length > 16 * 1024 * 1024) return failure();
            this.#last = Date.now();
            const frame = JSON.parse(data);
            if (frame.type === "res") {
              const p = this.#pending.get(frame.id);
              if (!p) return;
              this.#pending.delete(frame.id);
              clearTimeout(p.timer);
              if (frame.ok) p.resolve(frame.payload);
              else p.reject(rpcFailure(frame.error));
            } else if (frame.type === "event" && frame.event === "connect.challenge") {
              resolve(frame.payload);
            } else if (this.#ready && frame.type === "event") {
              if (frame.event === "shutdown") return failure();
              if (Number.isInteger(frame.seq)) {
                if (this.seq != null && frame.seq > this.seq + 1) this.event("gap");
                this.seq = frame.seq;
              }
              this.event(frame.event, frame.payload);
            }
          } catch { failure(); }
        });
      });
      clearTimeout(this.#timer);
      this.rejectChallenge = null;
      const hello = await this.request("connect", {client, minProtocol:4, maxProtocol:4,
        role:"operator", scopes:this.scopes, caps, auth, device:this.identity.proof(client, challenge, token)}, 35000);
      if (this.#closed || hello?.type !== "hello-ok" || hello.protocol !== 4 ||
          hello.auth?.role !== "operator" || !Array.isArray(hello.features?.methods) ||
          !this.scopes.every(s => hello.auth.scopes?.includes(s)) ||
          (!admin && hello.auth.scopes.includes("operator.admin")))
        throw Error("Gateway did not grant the requested role and permissions.");
      this.identity.remember(hello.auth.deviceToken);
      this.hello = {auth:{role:hello.auth.role, scopes:hello.auth.scopes}, features:hello.features};
      this.#ready = true;
      const tick = Math.max(10000, Number(hello.policy?.tickIntervalMs) || 30000);
      this.#timer = setInterval(() => { if (Date.now() - this.#last > 3*tick) failure(); }, tick);
      return this;
    } catch (e) { this.close(); throw e; }
  }

  request(method, params, timeout = 20000) {
    if (this.#closed || (!this.#ready && method !== "connect")) return Promise.reject(Error("Disconnected."));
    const id = randomUUID();
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.#pending.delete(id);
        reject(Error("No receipt. Refresh before retrying."));
      }, timeout);
      this.#pending.set(id, {resolve, reject, timer});
      this.#socket.send(JSON.stringify({type:"req", id, method, params}));
    });
  }

  close() {
    if (this.#closed) return;
    this.#closed = true;
    clearTimeout(this.#timer);
    const error = Error("Gateway disconnected. Check the URL and connection.");
    this.rejectChallenge?.(error);
    for (const p of this.#pending.values()) { clearTimeout(p.timer); p.reject(error); }
    this.#pending.clear();
    this.#socket?.close();
    if (this.#ready) this.lost();
  }
}
