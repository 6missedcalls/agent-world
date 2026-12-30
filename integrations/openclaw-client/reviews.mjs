// Format the Gateway's reviewed projection, never the chat text. Keep literal
// commands intact and show where an instruction or evidence changes lines.
function safe(value) {
  return String(value ?? "").replace(/[\x00-\x08\x0b-\x1f\x7f-\x9f\u200b-\u200f\u202a-\u202e\u2066-\u2069]/g,
    c => "\\u" + c.charCodeAt(0).toString(16).padStart(4,"0"));
}

function label(name) {
  return safe(name).replace(/[_-]/g," ").replace(/([a-z])([A-Z])/g,(_,a,b)=>a+" "+b.toLowerCase())
    .replace(/^./,c=>c.toUpperCase()).replace(/\bid\b/g,"ID").replace(/\burl\b/g,"URL");
}

// Never explain a compound shell command as though only its first part runs.
function commandTitle(command) {
  const simple = /^(git status|git diff|git log|ls|pwd|npm test|pytest|ctest)(?: [a-zA-Z0-9_.\/=-]+)*$/;
  const name = simple.exec(command)?.[1];
  return ({"git status":"Check the working tree", "git diff":"Inspect code changes",
    "git log":"Read the commit history", ls:"List files", pwd:"Show the current folder",
    "npm test":"Run the test suite", pytest:"Run Python tests", ctest:"Run CTest"})[name] ||
    "Run a shell command";
}

function intent(scope) {
  switch (scope?.kind) {
    case "message-send": return "Send a message to " + scope.recipientCount +
      (scope.audience ? " " + scope.audience : "") + (scope.recipientCount === 1 ? " recipient" : " recipients");
    case "payment": return "Pay " + scope.amount + " " + scope.currency + " to " + scope.target;
    case "external-post": return scope.visibility === "public" ? "Publish a public post" : "Publish a restricted post";
    case "standing-grant": return "Give an automation ongoing permission";
    default: return "";
  }
}

export function headline(request) {
  return safe(intent(request.scope) || request.title || commandTitle(request.commandText || request.command))
    .replace(/\s+/g," ");
}

export function reviewView(row, agentName = "") {
  const p = row.presentation;
  const action = headline(p);
  const rows = [], details = [];
  let length = 0;
  const add = (title, value, style = "body", target = rows) => {
    if (value == null || value === "") return;
    const text = safe(value);
    length += title.length + text.length;
    if (length > 96000 || rows.length+details.length >= 256)
      throw Error("This request is large. Review its full contents in OpenClaw.");
    target.push({title, text, id:style});
  };
  function fields(name, value, target=rows, depth=0) {
    if (value == null || value==="") return;
    if (depth > 6) throw Error("Review this nested request in OpenClaw.");
    // Tools may serialize their own inputs inside a larger evidence envelope.
    if (typeof value==="string" && value.length < 100000 && /^\s*[\[{]/.test(value)) {
      try { value = JSON.parse(value); } catch { /* Plain text can start with a bracket. */ }
    }
    if (Array.isArray(value)) {
      value.forEach((item,i)=>fields(name+" "+(i+1),item,target,depth+1));
    } else if (typeof value==="object") {
      for (const [key,v] of Object.entries(value))
        fields(name ? name+" / "+label(key) : label(key),v,target,depth+1);
    } else add(name, typeof value==="boolean" ? (value ? "Yes":"No") : value, "body",target);
  }
  const scope = p.scope;
  const grant = scope?.kind==="standing-grant";
  const external = p.externalResolution?.decisions?.includes("allow-once");
  const exec = p.kind==="exec";
  const who = agentName || p.agentId || row.source?.agentId || "OpenClaw";
  add("",action,"title");
  if (p.title && p.title !== action) add("",p.title);
  if (p.description && p.description !== p.title) fields("",p.description);
  if (row.turnActor?.label && row.turnActor.label!==who) add("Requested by",row.turnActor.label);
  if (p.warningText) add("Warning",p.warningText,"warning");
  if (grant) {
    add("Ongoing access","This can authorize future runs. Review the grant in OpenClaw.","warning");
    add("Automation",scope.automation);
    add("Command",scope.command,"command");
    if (scope.expiresInDays!=null) add("Duration",scope.expiresInDays+" days");
  } else if (scope?.kind==="message-send") {
    add("Destination",scope.target);
    if (scope.recipients?.length) {
      const extra = scope.recipientCount - scope.recipients.length;
      add("Recipients",scope.recipients.join(", ") + (extra>0 ? " and "+extra+" more" : ""));
    }
  } else if (scope?.kind==="external-post") {
    add("Destination",scope.target);
    if (scope.visibility==="public") add("Audience","Anyone can see this post.","warning");
  } else if (scope && scope.kind!=="payment") fields("Scope",scope);
  if (exec) {
    add("Command",p.commandText,"command");
    add("Run on",p.host==="gateway" ? "OpenClaw Gateway" : p.host);
    add("Device",p.nodeId);
    if (p.streamProposal) add("Automation", (p.streamProposal.operation==="add" ? "Add " : "Update ") + p.streamProposal.name);
  } else {
    add("Tool",[p.pluginId,p.toolName].filter(Boolean).join(" / "));
    if (p.detail!==p.description) fields("Details",p.detail);
  }
  if (row.reviewEvidence!==p.detail && row.reviewEvidence!==p.description) fields("Evidence",row.reviewEvidence);
  if (external) add("Approval required elsewhere",p.externalResolution.label,"warning");
  const info=(name,value)=>add(name,value,"body",details);
  info("Request ID",row.id);
  info("Agent ID",p.agentId);
  info("Requester ID",row.turnActor?.id);
  info("Requested",new Date(row.createdAtMs).toLocaleString());
  info("Expires",new Date(row.expiresAtMs).toLocaleString());
  info("Job ID",p.streamProposal?.jobId);
  fields("Source",row.source,details);
  const permits = d=>row.canDecide!==false && p.allowedDecisions?.includes(d)===true;
  return {id:row.id,title:safe(who),agentId:p.agentId || "",text:exec ? "Shell command":"Plugin request",
    severity:p.severity || (p.warningText?"warning":""),expires:String(row.expiresAtMs),rows,details,
    allow:permits("allow-once") && !grant && !external && (exec ? !!p.commandText : p.kind==="plugin"),
    deny:permits("deny")};
}

export function verdict({applied, approval}) {
  const answer = approval?.decision;
  const result = answer==="deny" ? "Denied" : answer==="allow-once" ? "Allowed once" :
    answer==="allow-always" ? "Always allowed" : "Request closed";
  return applied ? result+"." : "Already resolved. "+result+".";
}
