# No_Gas_Labs™ — Greenfield Foundation

A clean foundation for a native Android institution with hosted AI and Founder-controlled GitHub integration.

## Current status

The repository now contains a hosted-buildable C++17 NativeActivity shell and a first app-private ICRH SQLite persistence slice on open, unmerged pull requests:

- [PR #2 — native Android shell and APK CI](https://github.com/ngl-damien/Greenfield-Foundation-/pull/2).
- [PR #3 — durable Python ICRH reference ledger and canonical golden vector](https://github.com/ngl-damien/Greenfield-Foundation-/pull/3).
- [PR #5 — native Android SQLite bridge, package import/export, and emulator tests](https://github.com/ngl-damien/Greenfield-Foundation-/pull/5), stacked on PR #2.

The native app is still a prototype, not a completed Founder workspace. The Android bridge currently records workspace-card navigation notes; it does not yet implement Founder claims, decisions, approvals, hosted inference, GitHub repository access, credential custody, or a user-facing Evidence Archive.

## Product target

A phone-first native Android application providing:
- a persistent Founder workspace and evidence archive;
- hosted LLM conversations, initially through OpenRouter-compatible inference;
- scoped GitHub repository browsing and file reading;
- AI-generated change proposals with exact diffs;
- explicit Founder approval before repository writes;
- durable operation evidence and continuity records.

## Non-negotiable constraints

- $0 operating-cost target; free inference tiers only where currently available. Free capacity is not guaranteed.
- No model weights or large model caches on the phone.
- Native C++17 custom-rendered Android direction. No WebView, PWA, or Kotlin/Compose without a new Founder decision.
- Provider credentials and GitHub credentials remain separate and protected.
- Model output is untrusted; it cannot approve or execute its own proposals.
- No automatic merge, PR approval, release, workflow edit, destructive action, or default-branch write.
- Evidence labels: Founder-provided, verified by artifact, unknown.

## Documents

- [Architecture](ARCHITECTURE.md)
- [Implementation plan](IMPLEMENTATION-PLAN.md)
- [Native Android persistence scope and limits](app/README.md)

## Verification standard

A model's assertion is never sufficient evidence that the state it describes is correct. Build, test, device, provider, and GitHub-write claims require artifacts such as CI output, test output, checksums, resolving URLs, returned commit SHAs, read-back results, or Founder confirmation.
