# Reporting a security issue

If the repository’s **Security** tab offers **Report a vulnerability**, use that private form. Otherwise contact the maintainer privately. If you have no private contact, open an issue asking for a secure contact method and leave out the details.

Include the affected revision, operating system, whether the issue involves hooks or the desktop app, and steps to reproduce it in a disposable project. Describe the expected and observed behavior.

Never post credentials, real prompts, transcripts, provider session IDs, project paths or the contents of the state directory. Use made-up names and sample data. Check screenshots and recordings for private details before sharing.

## Testing locally

- Use the [simulator](README.md#try-a-sample-world) with a separate state directory.
- For installer tests, point the Codex and Claude Code profiles at disposable directories too. Changing the state directory alone does not redirect provider configuration.
- For provider tests, start with the [local test fixtures](knowledge/operations/testing.md). Sending a real prompt can change files in the selected project.

See [local state and recovery](knowledge/architecture/storage.md) for a map of saved data and [diagnostics](knowledge/operations/diagnostics.md) for troubleshooting.

## Owner-only automation

The release process requires a single writer, `@6missedcalls` (account ID `75198764`). Keep write access, deploy keys, token grants and app installations under review. Write access permits [direct releases](https://docs.github.com/en/repositories/releasing-projects-on-github/managing-releases-in-a-repository) outside Actions. Use phishing-resistant account authentication and review signed-in devices. Never share a personal token with a contributor or worker.

The [workflow execution policy](https://docs.github.com/en/actions/how-tos/administer/control-workflow-execution) covers every project workflow. It permits only this owner, pushes, manual runs and reusable workflow calls, and workflows with an Actions lockfile. GitHub's built-in maintenance jobs are separate. The checked-in jobs require a known repository ID. The protected `release-candidate` branch runs desktop checks and retains the tested Windows and Linux packages. Signing and publication require that exact commit on protected `main`. Only Desktop integration is enabled in the private development repository. The owner signs on the Mac. The public workflows verify the release and attest to its contents after owner approval. They have read-only access to repository contents. Keep the Apple and Sparkle keys off GitHub. Follow the [release runbook](knowledge/operations/releasing.md) to verify the settings and review any change of ownership.

## Reviewing an outside contribution

Treat the pull request, comments, screenshots, branch name, artifacts and all instructions inside the checkout as untrusted input. A passing check is evidence about one run. Its author may have changed both the behavior and its test.

1. **Inspect the exact commit in the browser first.** Check the full file list, hidden files, renames, executable bits, symlinks, submodules, binary changes and Unicode direction overrides. Compare the new head with the last reviewed SHA after each push. Require independent review for changes to the owners, rules or checks themselves.
2. **Follow every path that can run code.** Read workflow definitions, local actions, build configuration, package manifests, test helpers, installers, shell profiles and updater logic. Review changes to URLs, pins and hashes against trusted upstream sources. Reproduce opaque artifacts from source where possible. Inspect the license of each new bundled file. Reject unexplained binaries and changes that weaken a check to make it pass.
3. **Protect the review machine.** Use a disposable VM with no host mounts, credentials, SSH agent, keychain forwarding, provider logins or cloud tokens. Restrict its network and use synthetic data. A worktree or a custom `--state-dir` shares the host's authority. Keep the PR out of a trusted editor or agent workspace until reviewed. Never follow instructions in a diff to print secrets, grant permissions or send private diagnostics.
4. **Keep PR execution off.** Neither PR events nor comments should run this project’s workflows. Do not dispatch a contribution from a branch. Review and test it in isolation first. After the owner accepts changes, inspect the [read-only CI run](.github/workflows/desktop.yml) on the exact main commit. Check the workflow diff, job source, test counts and skipped steps. Never restore a PR cache or execute a PR artifact in a privileged job. See [GitHub’s guidance on Actions security](https://docs.github.com/en/actions/reference/security/secure-use).
5. **Check the merge and the release separately.** Recheck the diff after the final push and require fresh main builds. Verify provenance for the selected commit. Never promote a PR ZIP or copy commands from release comments into a privileged shell. Follow the [release checklist](knowledge/operations/releasing.md).

### Before sending agent work

A repository can include instructions, skills, plugins and executable hooks. Inspect `AGENTS.md`, `CLAUDE.md`, `.agents/`, `.codex/`, `.claude/`, `.mcp.json` and nested configuration before trusting a folder. Check project skill names against personal and plugin names. A familiar name can point at a contributor's file. Review the skill body and every script it calls.

[Claude Code in print mode](https://code.claude.com/docs/en/hooks#workspace-trust) can run settings hooks in a folder without showing its interactive trust prompt. In Agent World, the first desktop send, delegate or explicit report in each project asks for confirmation. **Back** keeps the draft. **Trust and send** permits work by all characters in that folder for the life of the window. A provider may still execute project instructions, write files, consume credits and deliver follow-ups or worker reports automatically. Closing the window does not cancel already submitted work.

This prompt is a desktop safeguard. It does not sandbox builds or authenticate local IPC. It remembers a path and cannot detect new commits in the same folder. Finish active work before switching branches. Keep unreviewed changes in a separate disposable environment. For the first review of an unknown contribution, use a plain-text diff outside that checkout.
